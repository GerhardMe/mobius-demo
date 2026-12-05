#include "view.hpp"
#include "look.hpp"
#include "mobius/gpu/webgpu_device.hpp"
#include <algorithm>
#include <cmath>
#include <glm/vec4.hpp>
#include <cstdio>
#include <cstring>
#include <string>

using namespace mobius;
using namespace look;

namespace
{
// The surface's corners: lit as GlMap's SURFACE_VS (each against the way to
// the eye, its side's colour), their place in the triangle for the laid
// pieces and the mesh's edges (WIRE_FS: within wireHalf samples of a side,
// smooth over one), their triangle's laid pieces' first and end (so a
// sample on a triangle with none, most, looks nothing up); position
// invariant, so the edges' pass lands on the surface's depths. The surface
// pass (GlMap's SURFACE_FS): a sample a laid piece covers is its shape's
// number in r and g and its light in b, alpha 0.5, any other its lit
// colour, alpha 1; the resolve pass (RESOLVE_FS) makes the first a fill or
// an outline. The frame's triangles (level edge, bodies): points and
// colours. The window's pass: each block of samples averaged.
const char *SHADERS = R"(
struct Uniforms
{
    mvp: mat4x4f,
    eye: vec4f,
    outside: vec4f,
    inside: vec4f,
    wire: vec4f,
    params: vec4f, // ambient, the edges' half width (samples), the laid fill's and outline's shades
    band: vec4i,   // the laid outline's width (samples)
}
@group(0) @binding(0) var<uniform> u: Uniforms;

struct Corner
{
    @builtin(position) @invariant position: vec4f,
    @location(0) colour: vec3f,
    @location(1) weights: vec2f,
    @location(2) light: f32,
    @location(3) @interpolate(flat) laid: vec2u,
}
@vertex fn surfaceVertex(@location(0) pos: vec3f, @location(1) normal: vec3f, @location(2) laid: vec2f,
                         @builtin(vertex_index) index: u32) -> Corner
{
    var out: Corner;
    out.position = u.mvp * vec4f(pos, 1.0);
    let toEye = u.eye.xyz - pos;
    let len = length(toEye);
    var facing = 0.0;
    if (len > 0.0) { facing = dot(normal, toEye / len); }
    out.light = u.params.x + (1.0 - u.params.x) * abs(facing);
    out.colour = min(select(u.inside.rgb, u.outside.rgb, facing >= 0.0) * out.light, vec3f(1.0));
    let k = index % 3u;
    out.weights = select(select(vec2f(0.0), vec2f(0.0, 1.0), k == 2u), vec2f(1.0, 0.0), k == 1u);
    out.laid = vec2u(laid + 0.5);
    return out;
}

// The laid pieces, two each: corners a, b (as their triangle's weights of
// corners 1 and 2); c and the shape's number.
@group(1) @binding(0) var<storage, read> pieces: array<vec4f>;
fn side(a: vec2f, b: vec2f, q: vec2f) -> f32 { return (b.x - a.x) * (q.y - a.y) - (b.y - a.y) * (q.x - a.x); }
// Which laid piece covers the sample (as MapView's inPiece, either way
// round, a hair of slack; the point pulled onto the triangle first, as
// ontoTriangle, since the rasterizer gives a triangle samples a hair
// outside it).
@fragment fn surfaceFragment(c: Corner) -> @location(0) vec4f
{
    var shape = 0;
    if (c.laid.y > c.laid.x)
    {
        var w = max(c.weights, vec2f(0.0));
        if (w.x + w.y > 1.0) { w /= w.x + w.y; }
        const SLACK = 1e-7;
        for (var p = c.laid.x; p < c.laid.y; p++)
        {
            let ab = pieces[2u * p];
            let cs = pieces[2u * p + 1u];
            let d1 = side(ab.xy, ab.zw, w);
            let d2 = side(ab.zw, cs.xy, w);
            let d3 = side(cs.xy, ab.xy, w);
            if ((d1 >= -SLACK && d2 >= -SLACK && d3 >= -SLACK) || (d1 <= SLACK && d2 <= SLACK && d3 <= SLACK))
            {
                shape = i32(cs.z + 0.5);
            }
        }
    }
    if (shape > 0)
    {
        return vec4f(f32(shape & 255) / 255.0, f32(shape >> 8u) / 255.0, clamp(c.light, 0.0, 1.0), 0.5);
    }
    return vec4f(c.colour, 1.0);
}
@fragment fn wireFragment(c: Corner) -> @location(0) vec4f
{
    let b = vec3f(1.0 - c.weights.x - c.weights.y, c.weights);
    let d = b / max(fwidth(b), vec3f(1e-6));
    let cover = clamp(u.params.y + 0.5 - min(d.x, min(d.y, d.z)), 0.0, 1.0);
    if (cover <= 0.0) { discard; }
    return vec4f(u.wire.rgb, u.wire.a * cover);
}

struct Flat
{
    @builtin(position) position: vec4f,
    @location(0) colour: vec4f,
}
@vertex fn flatVertex(@location(0) pos: vec3f, @location(1) colour: vec4f) -> Flat
{
    var out: Flat;
    out.position = u.mvp * vec4f(pos, 1.0);
    out.colour = colour;
    return out;
}
@fragment fn flatFragment(f: Flat) -> @location(0) vec4f { return f.colour; }

// The resolve pass (GlMap's RESOLVE_FS, MapView::paintLaid): nothing drawn
// left alone (the background), the plain surface as it is, a laid shape's
// sample its fill, or its outline where a sample within the band shows no
// shape, or within half of it another (whose side draws the other half, so
// the line between two is as wide as any); lit as the surface there.
@group(1) @binding(0) var samples: texture_2d<f32>;
@group(1) @binding(1) var<storage, read> palette: array<vec4f>;
fn shapeOf(t: vec4f) -> i32
{
    if (t.a > 0.25 && t.a < 0.75) { return i32(t.r * 255.0 + 0.5) + 256 * i32(t.g * 255.0 + 0.5); }
    return 0;
}
@fragment fn resolveFragment(@builtin(position) at: vec4f) -> @location(0) vec4f
{
    let p = vec2i(at.xy);
    let size = vec2i(textureDimensions(samples));
    let t = textureLoad(samples, p, 0);
    if (t.a < 0.25) { discard; }
    if (t.a > 0.75) { return vec4f(t.rgb, 1.0); }
    let shape = shapeOf(t);
    let band = u.band.x;
    var edge = false;
    for (var dy = -band; dy <= band && !edge; dy++)
    {
        for (var dx = -band; dx <= band && !edge; dx++)
        {
            let d2 = dx * dx + dy * dy;
            let q = p + vec2i(dx, dy);
            if (d2 == 0 || d2 > band * band || q.x < 0 || q.y < 0 || q.x >= size.x || q.y >= size.y) { continue; }
            let other = shapeOf(textureLoad(samples, q, 0));
            edge = other == 0 || (other != shape && 4 * d2 <= band * band);
        }
    }
    let c = palette[shape].rgb;
    return vec4f(min(c * select(u.params.z, u.params.w, edge) * t.b, vec3f(1.0)), 1.0);
}

@group(0) @binding(0) var picture: texture_2d<f32>;
@vertex fn screenVertex(@builtin(vertex_index) index: u32) -> @builtin(position) vec4f
{
    return vec4f(select(-1.0, 3.0, index == 1u), select(-1.0, 3.0, index == 2u), 0.0, 1.0);
}
@fragment fn presentFragment(@builtin(position) at: vec4f) -> @location(0) vec4f
{
    let p = vec2i(at.xy) * SAMPLES;
    var sum = vec3f(0.0);
    for (var sy = 0; sy < SAMPLES; sy++)
    {
        for (var sx = 0; sx < SAMPLES; sx++) { sum += textureLoad(picture, p + vec2i(sx, sy), 0).rgb; }
    }
    return vec4f(sum / f32(SAMPLES * SAMPLES), 1.0);
}
)";

WGPUStringView view(const char *text) { return WGPUStringView{text, WGPU_STRLEN}; }
glm::vec3 normalizedOrZero(glm::vec3 v)
{
    const float l = glm::length(v);
    return l > 0.0f ? v / l : glm::vec3(0.0f);
}
glm::vec4 colour4(Rgba c) { return glm::vec4(c.r, c.g, c.b, c.a) / 255.0f; }

// The camera as a matrix (by column), as GlMap's cameraMatrix but with
// WebGPU's depth (0 at nearZ, 1 at farZ).
void cameraMatrix(const Camera3D &cam, float farZ, int w, int h, float out[16])
{
    const float sx = cam.focal / (0.5f * w), sy = cam.focal / (0.5f * h);
    const float n = cam.nearZ, f = std::max(farZ, 2.0f * n);
    const float a = f / (f - n), b = -f * n / (f - n);
    const glm::vec3 z = -cam.back;
    const float rows[4][4] = {
        {sx * cam.right.x, sx * cam.right.y, sx * cam.right.z, -sx * glm::dot(cam.right, cam.eye)},
        {sy * cam.up.x, sy * cam.up.y, sy * cam.up.z, -sy * glm::dot(cam.up, cam.eye)},
        {a * z.x, a * z.y, a * z.z, -a * glm::dot(z, cam.eye) + b},
        {z.x, z.y, z.z, -glm::dot(z, cam.eye)},
    };
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++)
            out[c * 4 + r] = rows[r][c];
}

struct UniformData
{
    float mvp[16];
    float eye[4], outside[4], inside[4], wire[4], params[4];
    int32_t band[4];
};

// A storage buffer holding data (at least 16 bytes: a binding cannot be empty).
WGPUBuffer storageBuffer(WGPUDevice device, WGPUQueue queue, const std::vector<float> &data)
{
    WGPUBufferDescriptor info = WGPU_BUFFER_DESCRIPTOR_INIT;
    info.usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst;
    info.size = std::max<size_t>(data.size() * sizeof(float), 16);
    WGPUBuffer buffer = wgpuDeviceCreateBuffer(device, &info);
    if (!data.empty())
        wgpuQueueWriteBuffer(queue, buffer, 0, data.data(), data.size() * sizeof(float));
    return buffer;
}
} // namespace

// ---------------------------------------------------------------------------
// init — see the header.
// ---------------------------------------------------------------------------
bool View::init(WGPUDevice dev, WGPUTextureFormat format)
{
    onGl = false;
    device = dev;
    queue = wgpuDeviceGetQueue(device);
    std::string code = SHADERS;
    code = "const SAMPLES: i32 = " + std::to_string(SUPERSAMPLE) + ";\n" + code;
    WGPUShaderSourceWGSL wgsl = WGPU_SHADER_SOURCE_WGSL_INIT;
    wgsl.code = WGPUStringView{code.data(), code.size()};
    WGPUShaderModuleDescriptor moduleInfo = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    moduleInfo.nextInChain = &wgsl.chain;
    moduleInfo.label = view("the map");
    WGPUShaderModule module = wgpuDeviceCreateShaderModule(device, &moduleInfo);

    WGPUBufferDescriptor bufferInfo = WGPU_BUFFER_DESCRIPTOR_INIT;
    bufferInfo.usage = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
    bufferInfo.size = sizeof(UniformData);
    uniforms = wgpuDeviceCreateBuffer(device, &bufferInfo);
    WGPUBindGroupLayoutEntry uniformEntry = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
    uniformEntry.binding = 0;
    uniformEntry.visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
    uniformEntry.buffer.type = WGPUBufferBindingType_Uniform;
    WGPUBindGroupLayoutDescriptor layoutInfo = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    layoutInfo.entryCount = 1;
    layoutInfo.entries = &uniformEntry;
    WGPUBindGroupLayout uniformLayout = wgpuDeviceCreateBindGroupLayout(device, &layoutInfo);
    WGPUBindGroupEntry groupEntry = WGPU_BIND_GROUP_ENTRY_INIT;
    groupEntry.binding = 0;
    groupEntry.buffer = uniforms;
    groupEntry.size = sizeof(UniformData);
    WGPUBindGroupDescriptor groupInfo = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    groupInfo.layout = uniformLayout;
    groupInfo.entryCount = 1;
    groupInfo.entries = &groupEntry;
    uniformGroup = wgpuDeviceCreateBindGroup(device, &groupInfo);
    WGPUPipelineLayoutDescriptor pipelineLayoutInfo = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
    pipelineLayoutInfo.bindGroupLayoutCount = 1;
    pipelineLayoutInfo.bindGroupLayouts = &uniformLayout;
    WGPUPipelineLayout mapLayout = wgpuDeviceCreatePipelineLayout(device, &pipelineLayoutInfo);

    WGPUBindGroupLayoutEntry textureEntry = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
    textureEntry.binding = 0;
    textureEntry.visibility = WGPUShaderStage_Fragment;
    textureEntry.texture.sampleType = WGPUTextureSampleType_UnfilterableFloat;
    textureEntry.texture.viewDimension = WGPUTextureViewDimension_2D;
    layoutInfo.entries = &textureEntry;
    presentLayout = wgpuDeviceCreateBindGroupLayout(device, &layoutInfo);
    pipelineLayoutInfo.bindGroupLayouts = &presentLayout;
    WGPUPipelineLayout screenLayout = wgpuDeviceCreatePipelineLayout(device, &pipelineLayoutInfo);

    // The laid pieces (the surface pass's group 1), and the surface pass's
    // samples with the shapes' colours (the resolve pass's).
    WGPUBindGroupLayoutEntry storageEntry = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
    storageEntry.binding = 0;
    storageEntry.visibility = WGPUShaderStage_Fragment;
    storageEntry.buffer.type = WGPUBufferBindingType_ReadOnlyStorage;
    layoutInfo.entries = &storageEntry;
    piecesLayout = wgpuDeviceCreateBindGroupLayout(device, &layoutInfo);
    storageEntry.binding = 1;
    const WGPUBindGroupLayoutEntry resolveEntries[2] = {textureEntry, storageEntry};
    layoutInfo.entryCount = 2;
    layoutInfo.entries = resolveEntries;
    resolveLayout = wgpuDeviceCreateBindGroupLayout(device, &layoutInfo);
    WGPUBindGroupLayout surfaceGroups[2] = {uniformLayout, piecesLayout}, resolveGroups[2] = {uniformLayout, resolveLayout};
    pipelineLayoutInfo.bindGroupLayoutCount = 2;
    pipelineLayoutInfo.bindGroupLayouts = surfaceGroups;
    WGPUPipelineLayout surfaceLayout = wgpuDeviceCreatePipelineLayout(device, &pipelineLayoutInfo);
    pipelineLayoutInfo.bindGroupLayouts = resolveGroups;
    WGPUPipelineLayout laidLayout = wgpuDeviceCreatePipelineLayout(device, &pipelineLayoutInfo);

    // The pipelines: the surface (depth written), the resolve pass (over
    // the background, the depth left alone), the mesh's edges (blended over,
    // on the surface's depths), the frame's triangles (blended, depth
    // tested, not written: drawn in order), the window's pass.
    WGPUVertexAttribute surfaceAttributes[3] = {WGPU_VERTEX_ATTRIBUTE_INIT, WGPU_VERTEX_ATTRIBUTE_INIT,
                                                WGPU_VERTEX_ATTRIBUTE_INIT};
    surfaceAttributes[0].format = WGPUVertexFormat_Float32x3;
    surfaceAttributes[0].offset = 0;
    surfaceAttributes[0].shaderLocation = 0;
    surfaceAttributes[1].format = WGPUVertexFormat_Float32x3;
    surfaceAttributes[1].offset = 12;
    surfaceAttributes[1].shaderLocation = 1;
    surfaceAttributes[2].format = WGPUVertexFormat_Float32x2;
    surfaceAttributes[2].offset = 24;
    surfaceAttributes[2].shaderLocation = 2;
    WGPUVertexBufferLayout surfaceVertex = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
    surfaceVertex.stepMode = WGPUVertexStepMode_Vertex;
    surfaceVertex.arrayStride = 32;
    surfaceVertex.attributeCount = 3;
    surfaceVertex.attributes = surfaceAttributes;
    WGPUVertexAttribute flatAttributes[2] = {WGPU_VERTEX_ATTRIBUTE_INIT, WGPU_VERTEX_ATTRIBUTE_INIT};
    flatAttributes[0].format = WGPUVertexFormat_Float32x3;
    flatAttributes[0].offset = 0;
    flatAttributes[0].shaderLocation = 0;
    flatAttributes[1].format = WGPUVertexFormat_Unorm8x4;
    flatAttributes[1].offset = 12;
    flatAttributes[1].shaderLocation = 1;
    WGPUVertexBufferLayout flatVertex = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
    flatVertex.stepMode = WGPUVertexStepMode_Vertex;
    flatVertex.arrayStride = 16;
    flatVertex.attributeCount = 2;
    flatVertex.attributes = flatAttributes;

    WGPUBlendState blend = WGPU_BLEND_STATE_INIT;
    blend.color = {WGPUBlendOperation_Add, WGPUBlendFactor_SrcAlpha, WGPUBlendFactor_OneMinusSrcAlpha};
    blend.alpha = {WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_OneMinusSrcAlpha};
    auto make = [&](const char *name, WGPUPipelineLayout layout, const char *vertexEntry, const WGPUVertexBufferLayout *buffer,
                    const char *fragmentEntry, WGPUTextureFormat target, bool blended, int depthMode) {
        WGPUColorTargetState colourTarget = WGPU_COLOR_TARGET_STATE_INIT;
        colourTarget.format = target;
        colourTarget.blend = blended ? &blend : nullptr;
        WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
        fragment.module = module;
        fragment.entryPoint = view(fragmentEntry);
        fragment.targetCount = 1;
        fragment.targets = &colourTarget;
        WGPUDepthStencilState depthState = WGPU_DEPTH_STENCIL_STATE_INIT;
        depthState.format = WGPUTextureFormat_Depth24Plus;
        depthState.depthWriteEnabled = depthMode == 1 ? WGPUOptionalBool_True : WGPUOptionalBool_False;
        depthState.depthCompare = depthMode == 1   ? WGPUCompareFunction_Less
                                  : depthMode == 3 ? WGPUCompareFunction_Always
                                                   : WGPUCompareFunction_LessEqual;
        WGPURenderPipelineDescriptor info = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
        info.label = view(name);
        info.layout = layout;
        info.vertex.module = module;
        info.vertex.entryPoint = view(vertexEntry);
        info.vertex.bufferCount = buffer ? 1 : 0;
        info.vertex.buffers = buffer;
        info.primitive.topology = WGPUPrimitiveTopology_TriangleList;
        info.primitive.cullMode = WGPUCullMode_None;
        info.depthStencil = depthMode == 0 ? nullptr : &depthState;
        info.fragment = &fragment;
        return wgpuDeviceCreateRenderPipeline(device, &info);
    };
    surfacePipeline = make("the surface", surfaceLayout, "surfaceVertex", &surfaceVertex, "surfaceFragment",
                           WGPUTextureFormat_RGBA8Unorm, false, 1);
    resolvePipeline = make("the laid shapes", laidLayout, "screenVertex", nullptr, "resolveFragment",
                           WGPUTextureFormat_RGBA8Unorm, false, 3);
    wirePipeline = make("the mesh's edges", mapLayout, "surfaceVertex", &surfaceVertex, "wireFragment",
                        WGPUTextureFormat_RGBA8Unorm, true, 2);
    flatPipeline = make("the frame's triangles", mapLayout, "flatVertex", &flatVertex, "flatFragment",
                        WGPUTextureFormat_RGBA8Unorm, true, 2);
    shapesPipeline = make("the bodies drawn solid", mapLayout, "flatVertex", &flatVertex, "flatFragment",
                          WGPUTextureFormat_RGBA8Unorm, false, 1);
    presentPipeline = make("the window", screenLayout, "screenVertex", nullptr, "presentFragment", format, false, 0);
    wgpuShaderModuleRelease(module);
    wgpuPipelineLayoutRelease(mapLayout);
    wgpuPipelineLayoutRelease(screenLayout);
    wgpuPipelineLayoutRelease(surfaceLayout);
    wgpuPipelineLayoutRelease(laidLayout);
    wgpuBindGroupLayoutRelease(uniformLayout);
    return surfacePipeline && resolvePipeline && wirePipeline && flatPipeline && presentPipeline && shapesPipeline;
}

// ---------------------------------------------------------------------------
// setSurface — as Saddle's MapView::prepareSurface: each corner's normal the
// sum of its vertex's triangles' (larger ones counting more) that bend
// less than 60° from its own, so a smooth surface is lit smoothly and a
// sharp edge stays sharp; the triangles unindexed (position, normal, the
// triangle's laid pieces' first and end) on the GPU, with the pieces (two
// vec4s each: corners a, b; c and its shape) and the shapes' colours (as
// GlMap::setSurface); the open edges; the sphere round it.
// ---------------------------------------------------------------------------
void View::setSurface(const Surface &surface, const LaidShapes &laid)
{
    const float CREASE = std::cos(static_cast<float>(M_PI) / 3.0f);
    positions = surface.positions;
    const size_t count = surface.triangles.size();
    std::vector<glm::vec3> faceNormals(count);
    std::vector<std::vector<int>> around(positions.size());
    openEdges.clear();
    for (size_t n = 0; n < count; n++)
    {
        const std::array<int, 3> &t = surface.triangles[n];
        faceNormals[n] = glm::cross(positions[t[1]] - positions[t[0]], positions[t[2]] - positions[t[0]]);
        for (int k = 0; k < 3; k++)
        {
            around[t[k]].push_back(static_cast<int>(n));
            if (surface.neighbours[n][k] < 0)
                openEdges.push_back({t[k], t[(k + 1) % 3]});
        }
    }
    const bool hasLaid = !laid.pieces.empty() && laid.pieceStart.size() == count + 1;
    std::vector<float> vertices;
    vertices.reserve(count * 3 * 8);
    for (size_t n = 0; n < count; n++)
    {
        const glm::vec3 own = normalizedOrZero(faceNormals[n]);
        const float first = hasLaid ? static_cast<float>(laid.pieceStart[n]) : 0.0f;
        const float end = hasLaid ? static_cast<float>(laid.pieceStart[n + 1]) : 0.0f;
        for (int k = 0; k < 3; k++)
        {
            glm::vec3 sum(0.0f);
            for (int m : around[surface.triangles[n][k]])
                if (glm::dot(own, normalizedOrZero(faceNormals[m])) >= CREASE)
                    sum += faceNormals[m];
            const glm::vec3 normal = normalizedOrZero(sum), p = positions[surface.triangles[n][k]];
            vertices.insert(vertices.end(), {p.x, p.y, p.z, normal.x, normal.y, normal.z, first, end});
        }
    }
    surfaceVertices = static_cast<uint32_t>(count * 3);
    surfaceData = std::move(vertices);
    pieceData.clear();
    paletteData.clear();
    if (hasLaid)
    {
        for (const LaidShapes::Piece &piece : laid.pieces)
            pieceData.insert(pieceData.end(), {piece.a.x, piece.a.y, piece.b.x, piece.b.y, piece.c.x, piece.c.y,
                                               static_cast<float>(piece.shape), 0.0f});
        for (const SvgShape::Colour &c : laid.colours)
            paletteData.insert(paletteData.end(), {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f});
    }
    // (Shape 0 none: the bodies' from 1 at least.)
    if (paletteData.empty())
        paletteData.assign(4, 1.0f);
    laidPalette = paletteData;
    laidShapes = static_cast<int>(laidPalette.size() / 4);
    skinKey.clear(); // the bodies' colours added again (makeSkins)
    uploadSurface();

    glm::vec3 low = positions.empty() ? glm::vec3(0.0f) : positions[0], high = low;
    for (const glm::vec3 &p : positions)
    {
        low = glm::min(low, p);
        high = glm::max(high, p);
    }
    centre = 0.5f * (low + high);
    radius = 1e-3f;
    for (const glm::vec3 &p : positions)
        radius = std::max(radius, glm::length(p - centre));
    // The camera framed the first time only: a restart, or another scene,
    // keeps it where the user put it.
    if (!framed)
        reset();
    framed = true;
}

// The surface's corners, the laid pieces and their colours to the GPU
// (WebGPU's buffers; WebGL2's: view_gl.cpp); the resolve pass's group made
// again at the next frame (it holds the colours).
void View::uploadSurface()
{
    if (onGl)
    {
        uploadSurfaceGl();
        return;
    }
    if (surfaceBuffer)
        wgpuBufferRelease(surfaceBuffer);
    WGPUBufferDescriptor info = WGPU_BUFFER_DESCRIPTOR_INIT;
    info.usage = WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst;
    info.size = std::max<size_t>(surfaceData.size() * sizeof(float), 4);
    surfaceBuffer = wgpuDeviceCreateBuffer(device, &info);
    wgpuQueueWriteBuffer(queue, surfaceBuffer, 0, surfaceData.data(), surfaceData.size() * sizeof(float));

    for (WGPUBuffer buffer : {piecesBuffer, paletteBuffer})
        if (buffer)
            wgpuBufferRelease(buffer);
    piecesBuffer = storageBuffer(device, queue, pieceData);
    paletteBuffer = storageBuffer(device, queue, paletteData);
    if (piecesGroup)
        wgpuBindGroupRelease(piecesGroup);
    WGPUBindGroupEntry entry = WGPU_BIND_GROUP_ENTRY_INIT;
    entry.binding = 0;
    entry.buffer = piecesBuffer;
    entry.size = WGPU_WHOLE_SIZE;
    WGPUBindGroupDescriptor group = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    group.layout = piecesLayout;
    group.entryCount = 1;
    group.entries = &entry;
    piecesGroup = wgpuDeviceCreateBindGroup(device, &group);
    if (resolveGroup)
        wgpuBindGroupRelease(resolveGroup);
    resolveGroup = nullptr;
}

// The shapes' colours alone (the bodies' added: makeSkins).
void View::uploadPalette()
{
    if (onGl)
    {
        uploadPaletteGl();
        return;
    }
    if (paletteBuffer)
        wgpuBufferRelease(paletteBuffer);
    paletteBuffer = storageBuffer(device, queue, paletteData);
    if (resolveGroup)
        wgpuBindGroupRelease(resolveGroup);
    resolveGroup = nullptr;
}

// ---------------------------------------------------------------------------
// makeSkins — see the header: a drawn body's skin its drawing's outlines,
// any other's its own triangles' outline (a lattice's), its triangles'
// sides at most its spacing.
// ---------------------------------------------------------------------------
void View::makeSkins(const Scene::Made &made)
{
    std::vector<int> key;
    for (const ParticleBody &body : made.bodies)
        key.push_back(body.particles.empty() ? -1 : body.particles.front());
    key.push_back(debug); // (in debug each piece outlined: made again when it changes)
    if (key == skinKey && skins.size() == made.bodies.size())
        return;
    skinKey = key;
    skins.clear();
    pieceShapes.clear();
    paletteData = laidPalette;
    int next = laidShapes;
    for (size_t k = 0; k < made.bodies.size(); k++)
    {
        const Scene::BodySpec &spec = *made.specs[k];
        const bool drawn = !spec.file.empty() || spec.outlined();
        std::vector<int> pieces; // a drawing's: each outline's element
        if (!spec.file.empty())
            for (const SvgShape::Outline &o : spec.svg.outlines)
                pieces.push_back(o.element);
        if (k < made.jointed.size() && made.jointed[k])
            skins.push_back(made.jointed[k]->skin); // its limbs' too
        else
            skins.push_back(makeSkin(drawn ? spec.outlines() : std::vector<std::vector<Vec2>>{}, made.bodies[k],
                                     made.rest[k], spec.spacing, pieces));
        // Its pieces' shapes, numbered on from the bodies' before it: a
        // shape a colour (pieces of one colour one shape, no edge between
        // them; a head's eyes another); in debug a shape a piece, so every
        // outline of the drawing shows.
        const std::vector<Rgba> colours = pieceColours(made, k);
        std::vector<Rgba> used;
        std::vector<int> shapes;
        for (int p = 0; p < skins.back().pieces; p++)
        {
            const Rgba c = colours[std::min<size_t>(p, colours.size() - 1)];
            size_t u = 0;
            while (u < used.size() && (debug || !(used[u].r == c.r && used[u].g == c.g && used[u].b == c.b)))
                u++;
            if (u == used.size())
            {
                used.push_back(c);
                paletteData.insert(paletteData.end(), {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f});
            }
            shapes.push_back(next + static_cast<int>(u));
        }
        pieceShapes.push_back(shapes);
        next += static_cast<int>(used.size());
    }
    uploadPalette();
}

// An outline's colour: its texture's, where look.hpp knows it (a game's
// skins: Displaced's creature's), else its own.
Rgba outlineColour(const SvgShape::Outline &o)
{
    for (const auto &[name, colour] : TEXTURE_COLOURS)
        if (o.texture == name)
            return colour;
    return {o.colour.r, o.colour.g, o.colour.b, 255};
}

Rgba View::bodyColour(const Scene::Made &made, size_t k)
{
    return pieceColours(made, k).front();
}

std::vector<Rgba> View::pieceColours(const Scene::Made &made, size_t k)
{
    const Scene::BodySpec &spec = *made.specs[k];
    if (spec.file.empty() || spec.svg.outlines.empty())
        return {BODY_PALETTE[k % (sizeof BODY_PALETTE / sizeof BODY_PALETTE[0])]};
    // Each element's colour, the elements in order (as Skin numbers its
    // pieces); the body's colour its first closed one's.
    std::vector<int> elements;
    for (const SvgShape::Outline &o : spec.svg.outlines)
        elements.push_back(o.element);
    std::sort(elements.begin(), elements.end());
    elements.erase(std::unique(elements.begin(), elements.end()), elements.end());
    std::vector<Rgba> out;
    for (int e : elements)
        for (const SvgShape::Outline &o : spec.svg.outlines)
            if (o.element == e)
            {
                out.push_back(outlineColour(o));
                break;
            }
    return out;
}

// The resolve pass's group: the surface pass's samples and the shapes'
// colours (made again when either changes).
void View::makeResolveGroup()
{
    if (resolveGroup)
        return;
    WGPUTextureView sceneView = wgpuTextureCreateView(scene, nullptr);
    WGPUBindGroupEntry entries[2] = {WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT};
    entries[0].binding = 0;
    entries[0].textureView = sceneView;
    entries[1].binding = 1;
    entries[1].buffer = paletteBuffer;
    entries[1].size = WGPU_WHOLE_SIZE;
    WGPUBindGroupDescriptor group = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    group.layout = resolveLayout;
    group.entryCount = 2;
    group.entries = entries;
    resolveGroup = wgpuDeviceCreateBindGroup(device, &group);
    wgpuTextureViewRelease(sceneView);
}

// ---------------------------------------------------------------------------
// The camera (MapView::makeCamera) and how it moves (orbit, pan, zoomBy).
// ---------------------------------------------------------------------------
Camera3D View::makeCamera(int w, int h) const
{
    Camera3D c;
    c.focal = 0.5f * static_cast<float>(h) / std::tan(0.5f * FIELD_OF_VIEW);
    c.centreX = 0.5f * static_cast<float>(w);
    c.centreY = 0.5f * static_cast<float>(h);
    const glm::vec3 up = {0.0f, 1.0f, 0.0f}, ahead = {0.0f, 0.0f, -1.0f};
    const float distance = ORBIT_ROOM * radius / std::sin(0.5f * FIELD_OF_VIEW) / zoom;
    const glm::vec3 facing = ahead * std::cos(turn) + glm::cross(up, ahead) * std::sin(turn);
    const float cs = std::cos(tilt), sn = std::sin(tilt);
    c.back = facing * -cs + up * sn;
    c.up = facing * sn + up * cs;
    c.right = glm::cross(c.up, c.back);
    c.eye = centre + shift + c.back * distance;
    c.nearZ = 0.01f * distance;
    return c;
}

void View::orbit(float dx, float dy)
{
    turn -= dx * DRAG_TURN;
    tilt = std::clamp(tilt + dy * DRAG_TURN, -1.55f, 1.55f);
}

void View::pan(float dx, float dy)
{
    const float distance = ORBIT_ROOM * radius / std::sin(0.5f * FIELD_OF_VIEW) / zoom;
    const float unitsPerPixel = sampling * distance / std::max(cam.focal, 1.0f);
    shift -= cam.right * (dx * unitsPerPixel) - cam.up * (dy * unitsPerPixel);
}

void View::zoomBy(float steps) { zoom = std::clamp(zoom * std::pow(ZOOM_STEP, steps), ZOOM_MIN, ZOOM_MAX); }

void View::focus(glm::vec3 point, float zoomTo)
{
    shift = point - centre;
    zoom = std::clamp(zoomTo, ZOOM_MIN, ZOOM_MAX);
}

void View::reset()
{
    zoom = 1.0f;
    turn = DEFAULT_TURN;
    tilt = DEFAULT_TILT;
    shift = glm::vec3(0.0f);
}

// A line a..b as a ribbon facing the camera, `pixels` wide on the window
// (MapView::drawRibbon), a hair nearer than the surface.
void View::ribbon(std::vector<Vertex> &out, glm::vec3 a, glm::vec3 b, Rgba colour, float pixels) const
{
    const float da = cam.toView(a).z, db = cam.toView(b).z;
    if (da <= cam.nearZ || db <= cam.nearZ)
        return;
    a += (cam.eye - a) * (0.5f * LIFT);
    b += (cam.eye - b) * (0.5f * LIFT);
    const glm::vec3 across = normalizedOrZero(glm::cross(b - a, cam.eye - 0.5f * (a + b)));
    const float half = 0.5f * pixels * sampling / cam.focal;
    const glm::vec3 wa = across * (half * da), wb = across * (half * db);
    for (const glm::vec3 &p : {a + wa, a - wa, b - wb, a + wa, b - wb, b + wb})
        out.push_back({p.x, p.y, p.z, colour});
}

// ---------------------------------------------------------------------------
// makeLook — the bodies' look as Saddle's MapView gives it: its numbers, and
// each body's colour (its drawing's, or BODY_PALETTE by its place among the
// bodies made; the pieces it broke into keep it). A body whose particles lie
// nearer than SOLID_PIXELS on the window (its spacing, at its first
// particle's distance) is drawn solid, with the pieces it broke into: its
// skin in the sheet, its network's colours of alpha 0 (the node colour's
// red and green its shape's number, for the discs where it broke).
// ---------------------------------------------------------------------------
BodyDrawer::Look View::makeLook(const ParticleWorld &world, const ParticleSpace &space, const Scene::Made &made)
{
    makeSkins(made);
    sheet.clear();
    std::vector<char> solid(made.bodies.size(), 0);
    const std::vector<ParticleWorld::Particle> &now = world.particles();
    for (size_t k = 0; k < made.bodies.size(); k++)
    {
        if (skins[k].binds.empty() || made.bodies[k].particles.empty() || this->solid == 0)
            continue;
        const glm::vec3 at = space.position(now[made.bodies[k].particles.front()].at);
        const float distance = std::max(cam.toView(at).z, cam.nearZ);
        const float pixels = made.specs[k]->spacing * cam.focal / (distance * static_cast<float>(sampling));
        if (pixels >= SOLID_PIXELS && this->solid != 1)
            continue;
        solid[k] = 1;
        sheet.add(skins[k], pieceShapes[k]);
    }

    std::vector<int> madeIndex; // a body's made body (a jointed one's limbs: its)
    for (size_t k = 0; k < made.bodies.size(); k++)
    {
        std::vector<int> ids{made.bodies[k].body};
        if (k < made.jointed.size() && made.jointed[k])
            ids = made.jointed[k]->bodies();
        for (int id : ids)
        {
            if (id >= static_cast<int>(madeIndex.size()))
                madeIndex.resize(id + 1, -1);
            madeIndex[id] = static_cast<int>(k);
        }
    }
    BodyDrawer::Look look;
    look.cam = cam;
    look.sampling = sampling;
    look.lift = LIFT;
    look.bodyLift = BODY_LIFT;
    look.layerStep = LAYER_STEP;
    look.linePixels = LINE_THIN;
    look.dotPixels = DOT_PIXELS;
    look.blood = BLOOD;
    look.calm = CALM;
    look.dotCorners = DOT_CORNERS;
    look.coreCorners = CORE_CORNERS;
    look.haloShade = HALO_SHADE;
    look.coreShare = CORE_SHARE;
    look.joinShare = JOIN_SHARE;
    look.outlineShare = OUTLINE_SHARE;
    look.outlinePixels = OUTLINE_PIXELS;
    look.ambient = SURFACE_AMBIENT;
    look.skins = sheet.shapes.empty() ? nullptr : &sheet;
    solidVertices = BodyDrawer::solidVertices(look, now.size());
    for (int body = 0; body < world.bodyCount(); body++)
    {
        const int root = world.rootOf(body);
        const int k = root >= 0 && root < static_cast<int>(madeIndex.size()) ? madeIndex[root] : -1;
        Rgba c = k >= 0 ? bodyColour(made, static_cast<size_t>(k)) : BODY_PALETTE[0];
        Rgba node = c;
        if (k >= 0 && solid[k]) // no network: its shape's number instead (its pieces' too)
        {
            const int shape = pieceShapes[k].front(); // (its discs: its first piece's)
            c.a = 0;
            node = {static_cast<uint8_t>(shape & 255), static_cast<uint8_t>(shape >> 8), 0, 0};
        }
        look.lineColour.push_back(c);
        look.nodeColour.push_back(node);
        look.outlineColour.push_back({0, 0, 0, 0});
    }
    // The selected: outlined, and their triangles (whole: their three
    // joins there) filled over the outline, so it shows round their edge.
    if (selected.empty())
        return look;
    std::vector<char> chosen(look.outlineColour.size(), 0);
    for (int b : selected)
        if (b >= 0 && b < static_cast<int>(chosen.size()))
        {
            chosen[b] = 1;
            look.outlineColour[b] = SELECTED_COLOUR;
        }
    const std::vector<ParticleWorld::Particle> &points = world.particles();
    for (const ParticleBody &body : made.bodies)
        for (const std::array<int, 3> &t : body.triangles)
        {
            const ParticleWorld::Particle &p0 = points[t[0]];
            if (p0.body < 0 || p0.body >= static_cast<int>(chosen.size()) || !chosen[p0.body] || p0.gone ||
                p0.body != points[t[1]].body || p0.body != points[t[2]].body || !world.linked(t[0], t[1]) ||
                !world.linked(t[1], t[2]) || !world.linked(t[2], t[0]))
                continue;
            look.filled.insert(look.filled.end(), t.begin(), t.end());
        }
    return look;
}

// ---------------------------------------------------------------------------
// pick, particleAt, toScreen — see the header (MapView's): the camera's ray
// through the pixel's centre in its samples (`sampling` to a pixel), one
// unit ahead per unit of depth.
// ---------------------------------------------------------------------------
bool View::pick(const Surface &surface, float x, float y, Surface::Place &at, float &depth) const
{
    const float sx = (x + 0.5f) * sampling, sy = (y + 0.5f) * sampling;
    const glm::vec3 dir = -cam.back + cam.right * ((sx - cam.centreX) / cam.focal) +
                          cam.up * ((cam.centreY - sy) / cam.focal);
    return surface.pick(cam.eye, dir, at, depth, cam.nearZ);
}

int View::particleAt(const ParticleWorld &world, const ParticleSpace &space, float x, float y, float reachPixels,
                     bool hit, float depth) const
{
    const float sx = (x + 0.5f) * sampling, sy = (y + 0.5f) * sampling;
    int found = -1;
    float nearest = 1e30f;
    const std::vector<ParticleWorld::Particle> &points = world.particles();
    for (size_t i = 0; i < points.size(); i++)
    {
        if (points[i].gone)
            continue;
        const glm::vec3 v = cam.toView(space.position(points[i].at));
        if (v.z <= cam.nearZ || (hit && v.z > depth * 1.01f + points[i].radius))
            continue;
        const float px = cam.centreX + cam.focal * v.x / v.z, py = cam.centreY - cam.focal * v.y / v.z;
        const float d2 = (px - sx) * (px - sx) + (py - sy) * (py - sy);
        const float reach = std::max(reachPixels * sampling, 0.5f * points[i].radius * cam.focal / v.z);
        if (d2 <= reach * reach && d2 < nearest)
        {
            nearest = d2;
            found = static_cast<int>(i);
        }
    }
    return found;
}

bool View::toScreen(glm::vec3 p, float &x, float &y) const
{
    const glm::vec3 v = cam.toView(p);
    if (v.z <= cam.nearZ)
        return false;
    x = (cam.centreX + cam.focal * v.x / v.z) / sampling - 0.5f;
    y = (cam.centreY - cam.focal * v.y / v.z) / sampling - 0.5f;
    return true;
}

// The level's edge, LINE_THICK ribbons, for the camera now.
void View::edgeTriangles(std::vector<Vertex> &out) const
{
    for (const std::array<int, 2> &e : openEdges)
        ribbon(out, positions[e[0]], positions[e[1]], LEVEL_EDGE, LINE_THICK);
}

// The grab's pull (drawn over the bodies): a line, and a dot at the point
// pulled to (MapView's, a few pixels across).
void View::grabTriangles(std::vector<Vertex> &out) const
{
    if (grabbing)
    {
        ribbon(out, grabFrom, grabTo, GRAB_COLOUR, LINE_NORMAL);
        const float z = cam.toView(grabTo).z;
        if (z > cam.nearZ)
        {
            const float half = 0.5f * DOT_PIXELS * 2.0f * sampling * z / cam.focal;
            ribbon(out, grabTo - cam.right * half, grabTo + cam.right * half, GRAB_COLOUR, 2.0f * DOT_PIXELS);
        }
    }
}

// The pictures `sampling` times the window's size: the surface pass's
// samples, the colour and depth (the surface's, kept for the passes after).
void View::makeTargets(int w, int h)
{
    if (w == targetW && h == targetH && colour)
        return;
    targetW = w;
    targetH = h;
    for (WGPUTexture texture : {scene, colour, depth})
        if (texture)
            wgpuTextureRelease(texture);
    if (resolveGroup)
        wgpuBindGroupRelease(resolveGroup);
    resolveGroup = nullptr;
    WGPUTextureDescriptor info = WGPU_TEXTURE_DESCRIPTOR_INIT;
    info.size = {static_cast<uint32_t>(w), static_cast<uint32_t>(h), 1};
    info.format = WGPUTextureFormat_RGBA8Unorm;
    info.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding;
    scene = wgpuDeviceCreateTexture(device, &info);
    colour = wgpuDeviceCreateTexture(device, &info);
    info.format = WGPUTextureFormat_Depth24Plus;
    info.usage = WGPUTextureUsage_RenderAttachment;
    depth = wgpuDeviceCreateTexture(device, &info);
    if (presentGroup)
        wgpuBindGroupRelease(presentGroup);
    WGPUTextureView colourView = wgpuTextureCreateView(colour, nullptr);
    WGPUBindGroupEntry entry = WGPU_BIND_GROUP_ENTRY_INIT;
    entry.binding = 0;
    entry.textureView = colourView;
    WGPUBindGroupDescriptor group = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    group.layout = presentLayout;
    group.entryCount = 1;
    group.entries = &entry;
    presentGroup = wgpuDeviceCreateBindGroup(device, &group);
    wgpuTextureViewRelease(colourView);
}

// ---------------------------------------------------------------------------
// draw — see the header: the bodies drawn by the physics first (their own
// run), then GlMap's passes: the surface into the samples (each its colour
// or its laid shape; the depth kept), resolved into the supersampled
// picture over the background, with in debug the mesh's edges, the level's
// edge and the bodies over it on the surface's depths; then onto the
// window.
// ---------------------------------------------------------------------------
void View::draw(WGPUTextureView target, int w, int h, GpuPhysics &gpu, const ParticleWorld &world,
                const ParticleSpace &space, const Scene::Made &made)
{
    sampling = SUPERSAMPLE;
    const int tw = w * sampling, th = h * sampling;
    makeTargets(tw, th);
    cam = makeCamera(tw, th);

    const BodyDrawer::Look look = makeLook(world, space, made);
    unsigned unusedName = 0;
    int bodyVertices = 0;
    WGPUBuffer bodies = nullptr;
    // (On the GPU while its world is current; else, as after bodies were
    // removed while paused, made here from the world as fetched.)
    if (world.gpu && world.gpuCurrent())
    {
        if (gpu.drawBodies(look, unusedName, bodyVertices) && bodyVertices > 0)
            bodies = static_cast<WebGpuDevice *>(gpu.gpuDevice())->buffer(BODY_VERTICES);
    }
    else
    {
        meshBodies(world, space, look, mesh);
        const size_t bytes = mesh.size() * sizeof(BodyVertex);
        if (bytes > meshCapacity)
        {
            if (meshBuffer)
                wgpuBufferRelease(meshBuffer);
            meshCapacity = std::max<size_t>(2 * bytes, 65536);
            WGPUBufferDescriptor info = WGPU_BUFFER_DESCRIPTOR_INIT;
            info.usage = WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst;
            info.size = meshCapacity;
            meshBuffer = wgpuDeviceCreateBuffer(device, &info);
        }
        if (bytes > 0)
        {
            wgpuQueueWriteBuffer(queue, meshBuffer, 0, mesh.data(), bytes);
            bodies = meshBuffer;
            bodyVertices = static_cast<int>(mesh.size());
        }
    }

    // The level's edge.
    std::vector<Vertex> edge;
    edgeTriangles(edge);
    const uint32_t levelVertices = static_cast<uint32_t>(edge.size());
    grabTriangles(edge);
    const size_t edgeBytes = edge.size() * sizeof(Vertex);
    if (edgeBytes > edgeCapacity)
    {
        if (edgeBuffer)
            wgpuBufferRelease(edgeBuffer);
        edgeCapacity = std::max<size_t>(edgeBytes, 65536);
        WGPUBufferDescriptor info = WGPU_BUFFER_DESCRIPTOR_INIT;
        info.usage = WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst;
        info.size = edgeCapacity;
        edgeBuffer = wgpuDeviceCreateBuffer(device, &info);
    }
    if (edgeBytes > 0)
        wgpuQueueWriteBuffer(queue, edgeBuffer, 0, edge.data(), edgeBytes);

    UniformData data{};
    const float farZ = glm::length(cam.eye - centre) + 1.01f * radius;
    cameraMatrix(cam, farZ, tw, th, data.mvp);
    const glm::vec4 eye(cam.eye, 1.0f), outside = colour4(SURFACE_OUTSIDE), inside = colour4(SURFACE_INSIDE),
                    wire = colour4(SURFACE_EDGE);
    std::memcpy(data.eye, &eye, 16);
    std::memcpy(data.outside, &outside, 16);
    std::memcpy(data.inside, &inside, 16);
    std::memcpy(data.wire, &wire, 16);
    data.params[0] = SURFACE_AMBIENT;
    data.params[1] = 0.5f * LINE_THIN * sampling;
    data.params[2] = FILL_SHADE;
    data.params[3] = OUTLINE_SHADE;
    data.band[0] = static_cast<int>(LINE_NORMAL) * sampling;
    wgpuQueueWriteBuffer(queue, uniforms, 0, &data, sizeof data);
    makeResolveGroup();

    WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(device, nullptr);
    WGPUTextureView sceneView = wgpuTextureCreateView(scene, nullptr), colourView = wgpuTextureCreateView(colour, nullptr),
                    depthView = wgpuTextureCreateView(depth, nullptr);

    // 1. The surface: each sample its lit colour or its laid shape, nothing
    // (alpha 0) where it is not.
    WGPURenderPassColorAttachment sceneAttachment = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    sceneAttachment.view = sceneView;
    sceneAttachment.loadOp = WGPULoadOp_Clear;
    sceneAttachment.storeOp = WGPUStoreOp_Store;
    sceneAttachment.clearValue = {0.0, 0.0, 0.0, 0.0};
    WGPURenderPassDepthStencilAttachment depthAttachment = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
    depthAttachment.view = depthView;
    depthAttachment.depthLoadOp = WGPULoadOp_Clear;
    depthAttachment.depthStoreOp = WGPUStoreOp_Store;
    depthAttachment.depthClearValue = 1.0f;
    WGPURenderPassDescriptor passInfo = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    passInfo.colorAttachmentCount = 1;
    passInfo.colorAttachments = &sceneAttachment;
    passInfo.depthStencilAttachment = &depthAttachment;
    WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(encoder, &passInfo);
    wgpuRenderPassEncoderSetBindGroup(pass, 0, uniformGroup, 0, nullptr);
    wgpuRenderPassEncoderSetBindGroup(pass, 1, piecesGroup, 0, nullptr);
    wgpuRenderPassEncoderSetPipeline(pass, surfacePipeline);
    wgpuRenderPassEncoderSetVertexBuffer(pass, 0, surfaceBuffer, 0, WGPU_WHOLE_SIZE);
    wgpuRenderPassEncoderDraw(pass, surfaceVertices, 1, 0, 0);
    // The bodies drawn solid: their skins' shape samples (the bodies'
    // last vertices), on the surface's depths.
    const int solid = bodies ? std::min(solidVertices, bodyVertices) : 0;
    if (solid > 0)
    {
        wgpuRenderPassEncoderSetPipeline(pass, shapesPipeline);
        wgpuRenderPassEncoderSetVertexBuffer(pass, 0, bodies, static_cast<uint64_t>(bodyVertices - solid) * 16,
                                             static_cast<uint64_t>(solid) * 16);
        wgpuRenderPassEncoderDraw(pass, static_cast<uint32_t>(solid), 1, 0, 0);
    }
    wgpuRenderPassEncoderEnd(pass);
    wgpuRenderPassEncoderRelease(pass);

    // 2. Resolved over the background, then over it (on the surface's
    // depths) in debug the mesh's edges, the level's edge, the bodies.
    WGPURenderPassColorAttachment colourAttachment = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    colourAttachment.view = colourView;
    colourAttachment.loadOp = WGPULoadOp_Clear;
    colourAttachment.storeOp = WGPUStoreOp_Store;
    colourAttachment.clearValue = {BACKGROUND.r / 255.0, BACKGROUND.g / 255.0, BACKGROUND.b / 255.0, 1.0};
    depthAttachment.depthLoadOp = WGPULoadOp_Load;
    depthAttachment.depthStoreOp = WGPUStoreOp_Discard;
    passInfo.colorAttachments = &colourAttachment;
    pass = wgpuCommandEncoderBeginRenderPass(encoder, &passInfo);
    wgpuRenderPassEncoderSetBindGroup(pass, 0, uniformGroup, 0, nullptr);
    wgpuRenderPassEncoderSetBindGroup(pass, 1, resolveGroup, 0, nullptr);
    wgpuRenderPassEncoderSetPipeline(pass, resolvePipeline);
    wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
    wgpuRenderPassEncoderSetVertexBuffer(pass, 0, surfaceBuffer, 0, WGPU_WHOLE_SIZE);
    if (debug)
    {
        wgpuRenderPassEncoderSetPipeline(pass, wirePipeline);
        wgpuRenderPassEncoderDraw(pass, surfaceVertices, 1, 0, 0);
    }
    wgpuRenderPassEncoderSetPipeline(pass, flatPipeline);
    if (levelVertices > 0)
    {
        wgpuRenderPassEncoderSetVertexBuffer(pass, 0, edgeBuffer, 0, edgeBytes);
        wgpuRenderPassEncoderDraw(pass, levelVertices, 1, 0, 0);
    }
    if (bodies && bodyVertices > solid)
    {
        wgpuRenderPassEncoderSetVertexBuffer(pass, 0, bodies, 0, static_cast<uint64_t>(bodyVertices - solid) * 16);
        wgpuRenderPassEncoderDraw(pass, static_cast<uint32_t>(bodyVertices - solid), 1, 0, 0);
    }
    if (edge.size() > levelVertices)
    {
        wgpuRenderPassEncoderSetVertexBuffer(pass, 0, edgeBuffer, 0, edgeBytes);
        wgpuRenderPassEncoderDraw(pass, static_cast<uint32_t>(edge.size()) - levelVertices, 1, levelVertices, 0);
    }
    wgpuRenderPassEncoderEnd(pass);
    wgpuRenderPassEncoderRelease(pass);

    WGPURenderPassColorAttachment windowAttachment = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    windowAttachment.view = target;
    windowAttachment.loadOp = WGPULoadOp_Clear;
    windowAttachment.storeOp = WGPUStoreOp_Store;
    WGPURenderPassDescriptor windowInfo = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    windowInfo.colorAttachmentCount = 1;
    windowInfo.colorAttachments = &windowAttachment;
    pass = wgpuCommandEncoderBeginRenderPass(encoder, &windowInfo);
    wgpuRenderPassEncoderSetPipeline(pass, presentPipeline);
    wgpuRenderPassEncoderSetBindGroup(pass, 0, presentGroup, 0, nullptr);
    wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
    wgpuRenderPassEncoderEnd(pass);
    wgpuRenderPassEncoderRelease(pass);

    WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, nullptr);
    wgpuQueueSubmit(queue, 1, &commands);
    wgpuCommandBufferRelease(commands);
    wgpuCommandEncoderRelease(encoder);
    wgpuTextureViewRelease(sceneView);
    wgpuTextureViewRelease(colourView);
    wgpuTextureViewRelease(depthView);
}
