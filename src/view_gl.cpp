#include "look.hpp"
#include "view.hpp"
#include <GLES3/gl3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>
#include <vector>

using namespace mobius;
using namespace look;

// ---------------------------------------------------------------------------
// The view on WebGL2: Saddle's GlMap (its OpenGL 3.3 shaders, in GLSL ES
// 3.00), the bodies meshed by Mobius (meshBodies). Its passes: the surface (lit per corner; each sample its colour or its laid shape),
// resolved over the background (the laid shapes filled or outlined), in
// debug its edges, the frame's triangles (the level's edge, the bodies),
// into a picture SUPERSAMPLE times the canvas, then averaged onto it.
// ---------------------------------------------------------------------------
namespace
{
// The laid pieces' texture's width (texels; rows as many as they need).
constexpr int DATA_WIDTH = 1024;

// The surface's corners (GlMap's SURFACE_VS): lit, their place in the
// triangle, their triangle's laid pieces' first and end.
const char *SURFACE_VS = R"(#version 300 es
layout(location = 0) in vec3 pos;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 laid;
uniform mat4 uMvp;
uniform vec3 uEye, uOutside, uInside;
uniform float uAmbient;
invariant gl_Position;
out vec3 vColour;
out float vLight;
out vec2 vWeights;
flat out ivec2 vLaid;
void main()
{
    gl_Position = uMvp * vec4(pos, 1.0);
    vec3 toEye = uEye - pos;
    float len = length(toEye);
    float facing = len > 0.0 ? dot(normal, toEye / len) : 0.0;
    vLight = uAmbient + (1.0 - uAmbient) * abs(facing);
    vColour = min((facing >= 0.0 ? uOutside : uInside) * vLight, vec3(1.0));
    int k = gl_VertexID % 3;
    vWeights = k == 1 ? vec2(1.0, 0.0) : k == 2 ? vec2(0.0, 1.0) : vec2(0.0);
    vLaid = ivec2(laid + 0.5);
})";

// The surface pass (GlMap's SURFACE_FS): which laid piece covers the
// sample (MapView's inPiece, the point pulled onto the triangle first):
// its shape's number in r, g and the light in b, alpha 0.5; else the lit
// colour, alpha 1.
const char *SURFACE_FS = R"(#version 300 es
precision highp float;
precision highp int;
in vec3 vColour;
in float vLight;
in vec2 vWeights;
flat in ivec2 vLaid;
uniform highp sampler2D uLaid;
out vec4 fragColor;
const int DATA_WIDTH = 1024;
vec4 fetchLaid(int i) { return texelFetch(uLaid, ivec2(i % DATA_WIDTH, i / DATA_WIDTH), 0); }
float side(vec2 a, vec2 b, vec2 q) { return (b.x - a.x) * (q.y - a.y) - (b.y - a.y) * (q.x - a.x); }
void main()
{
    int shape = 0;
    if (vLaid.y > vLaid.x)
    {
        vec2 w = max(vWeights, vec2(0.0));
        if (w.x + w.y > 1.0)
            w /= w.x + w.y;
        for (int p = vLaid.x; p < vLaid.y; p++)
        {
            vec4 ab = fetchLaid(2 * p), c = fetchLaid(2 * p + 1);
            float d1 = side(ab.xy, ab.zw, w), d2 = side(ab.zw, c.xy, w), d3 = side(c.xy, ab.xy, w);
            const float SLACK = 1e-7;
            if ((d1 >= -SLACK && d2 >= -SLACK && d3 >= -SLACK) || (d1 <= SLACK && d2 <= SLACK && d3 <= SLACK))
                shape = int(c.z + 0.5);
        }
    }
    if (shape > 0)
        fragColor = vec4(float(shape & 255) / 255.0, float(shape >> 8) / 255.0, clamp(vLight, 0.0, 1.0), 0.5);
    else
        fragColor = vec4(vColour, 1.0);
})";

const char *WIRE_FS = R"(#version 300 es
precision highp float;
in vec3 vColour;
in float vLight;
in vec2 vWeights;
flat in ivec2 vLaid;
uniform vec4 uWire;
uniform float uWireHalf;
out vec4 fragColor;
void main()
{
    vec3 b = vec3(1.0 - vWeights.x - vWeights.y, vWeights);
    vec3 d = b / max(fwidth(b), vec3(1e-6));
    float cover = clamp(uWireHalf + 0.5 - min(d.x, min(d.y, d.z)), 0.0, 1.0);
    if (cover <= 0.0)
        discard;
    fragColor = vec4(uWire.rgb, uWire.a * cover);
})";

const char *FLAT_VS = R"(#version 300 es
layout(location = 0) in vec3 pos;
layout(location = 1) in vec4 colour;
uniform mat4 uMvp;
out vec4 vColour;
void main()
{
    gl_Position = uMvp * vec4(pos, 1.0);
    vColour = colour;
})";

const char *FLAT_FS = R"(#version 300 es
precision highp float;
in vec4 vColour;
out vec4 fragColor;
void main() { fragColor = vColour; })";

// The resolve pass (GlMap's RESOLVE_FS, MapView::paintLaid): nothing drawn
// the background (written here: a clear of the picture first was a pass of
// its own over every sample), the plain surface as it is, a shape's
// sample its fill (the palette's first row), or its outline (its second)
// where a sample within the band shows no shape, or within half of it
// another that is not quiet (fill alpha 0: an eye); a quiet one never
// outlined; lit as the surface there.
const char *RESOLVE_FS = R"(#version 300 es
precision highp float;
precision highp int;
uniform highp sampler2D uScene, uPalette;
uniform float uFillShade, uOutlineShade;
uniform int uBand;
uniform vec3 uBackground;
out vec4 fragColor;
int shapeOf(vec4 t) { return t.a > 0.25 && t.a < 0.75 ? int(t.r * 255.0 + 0.5) + 256 * int(t.g * 255.0 + 0.5) : 0; }
void main()
{
    ivec2 p = ivec2(gl_FragCoord.xy), size = textureSize(uScene, 0);
    vec4 t = texelFetch(uScene, p, 0);
    if (t.a < 0.25)
    {
        fragColor = vec4(uBackground, 1.0);
        return;
    }
    if (t.a > 0.75)
    {
        fragColor = vec4(t.rgb, 1.0);
        return;
    }
    int shape = shapeOf(t);
    vec4 fill = texelFetch(uPalette, ivec2(shape, 0), 0);
    bool edge = false, quiet = fill.a < 0.5;
    for (int dy = -uBand; dy <= uBand && !edge && !quiet; dy++)
        for (int dx = -uBand; dx <= uBand && !edge; dx++)
        {
            int d2 = dx * dx + dy * dy;
            ivec2 q = p + ivec2(dx, dy);
            if (d2 == 0 || d2 > uBand * uBand || q.x < 0 || q.y < 0 || q.x >= size.x || q.y >= size.y)
                continue;
            int other = shapeOf(texelFetch(uScene, q, 0));
            edge = other == 0 || (other != shape && 4 * d2 <= uBand * uBand &&
                                  texelFetch(uPalette, ivec2(other, 0), 0).a > 0.5);
        }
    vec3 c = edge ? texelFetch(uPalette, ivec2(shape, 1), 0).rgb : fill.rgb;
    fragColor = vec4(min(c * (edge ? uOutlineShade : uFillShade) * t.b, vec3(1.0)), 1.0);
})";

const char *SCREEN_VS = R"(#version 300 es
void main()
{
    vec2 p = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0);
    gl_Position = vec4(p, 0.0, 1.0);
})";

const char *PRESENT_FS = R"(#version 300 es
precision highp float;
uniform sampler2D uPicture;
uniform int uSamples;
out vec4 fragColor;
void main()
{
    ivec2 p = ivec2(gl_FragCoord.xy) * uSamples;
    vec3 sum = vec3(0.0);
    for (int sy = 0; sy < uSamples; sy++)
        for (int sx = 0; sx < uSamples; sx++)
            sum += texelFetch(uPicture, p + ivec2(sx, sy), 0).rgb;
    fragColor = vec4(sum / float(uSamples * uSamples), 1.0);
})";

unsigned compile(GLenum kind, const char *source, const char *name)
{
    const GLuint shader = glCreateShader(kind);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok)
    {
        char log[2048];
        glGetShaderInfoLog(shader, sizeof log, nullptr, log);
        printf("WebGL2: %s does not compile: %s\n", name, log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

unsigned program(const char *vertex, const char *fragment, const char *name)
{
    const GLuint vs = compile(GL_VERTEX_SHADER, vertex, name), fs = compile(GL_FRAGMENT_SHADER, fragment, name);
    if (!vs || !fs)
        return 0;
    const GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok)
    {
        char log[2048];
        glGetProgramInfoLog(p, sizeof log, nullptr, log);
        printf("WebGL2: %s does not link: %s\n", name, log);
        return 0;
    }
    return p;
}

// The camera as a matrix (by column), as Saddle's GlMap: OpenGL's depth,
// −1 at nearZ to 1 at farZ.
void cameraMatrix(const Camera3D &cam, float farZ, int w, int h, float out[16])
{
    const float sx = cam.focal / (0.5f * w), sy = cam.focal / (0.5f * h);
    const float n = cam.nearZ, f = std::max(farZ, 2.0f * n);
    const float a = (f + n) / (f - n), b = -2.0f * f * n / (f - n);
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

void colour3(unsigned p, const char *name, Rgba c)
{
    glUniform3f(glGetUniformLocation(p, name), c.r / 255.0f, c.g / 255.0f, c.b / 255.0f);
}

// A texture read texel by texel (nearest, clamped), bound to TEXTURE_2D.
void makeTexture(unsigned &tex)
{
    if (!tex)
        glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}
} // namespace

// ---------------------------------------------------------------------------
// init — see the header.
// ---------------------------------------------------------------------------
bool View::init()
{
    glSurface = program(SURFACE_VS, SURFACE_FS, "the surface");
    glWire = program(SURFACE_VS, WIRE_FS, "the mesh's edges");
    glResolve = program(SCREEN_VS, RESOLVE_FS, "the laid shapes");
    glFlat = program(FLAT_VS, FLAT_FS, "the frame's triangles");
    glPresent = program(SCREEN_VS, PRESENT_FS, "the window");
    if (!glSurface || !glWire || !glResolve || !glFlat || !glPresent)
        return false;
    glGenVertexArrays(1, &glSurfaceVao);
    glGenVertexArrays(1, &glFlatVao);
    glGenVertexArrays(1, &glEmptyVao);
    glGenBuffers(1, &glSurfaceVbo);
    glGenBuffers(1, &glFlatVbo);
    glBindVertexArray(glFlatVao);
    glBindBuffer(GL_ARRAY_BUFFER, glFlatVbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(BodyVertex), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(BodyVertex), reinterpret_cast<void *>(12));
    glBindVertexArray(0);
    return glGetError() == GL_NO_ERROR;
}

// ---------------------------------------------------------------------------
// uploadSurface — the surface's corners (position, normal, the triangle's
// laid pieces' first and end); the pieces in glLaid (two texels a piece:
// corners a, b; c and its shape; DATA_WIDTH a row) and the shapes' colours
// in glPalette (texel s shape s's), as GlMap::setSurface. Each at least a
// texel, so the shaders always read a whole texture.
// ---------------------------------------------------------------------------
void View::uploadSurface()
{
    glBindVertexArray(glSurfaceVao);
    glBindBuffer(GL_ARRAY_BUFFER, glSurfaceVbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(surfaceData.size() * sizeof(float)), surfaceData.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 32, nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 32, reinterpret_cast<void *>(12));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 32, reinterpret_cast<void *>(24));
    glBindVertexArray(0);

    const size_t texels = std::max<size_t>(pieceData.size() / 4, 1);
    const int rows = static_cast<int>((texels + DATA_WIDTH - 1) / DATA_WIDTH);
    std::vector<float> data(static_cast<size_t>(rows) * DATA_WIDTH * 4, 0.0f);
    std::copy(pieceData.begin(), pieceData.end(), data.begin());
    makeTexture(glLaid);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, DATA_WIDTH, rows, 0, GL_RGBA, GL_FLOAT, data.data());
    uploadPalette();
}

// The shapes' colours alone (the bodies' added: makeLook): two rows, the
// fills, then the outlines.
void View::uploadPalette()
{
    std::vector<float> palette = fillData;
    palette.insert(palette.end(), lineData.begin(), lineData.end());
    makeTexture(glPalette);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, static_cast<GLsizei>(fillData.size() / 4), 2, 0, GL_RGBA, GL_FLOAT,
                 palette.data());
}

// ---------------------------------------------------------------------------
// draw — see the header.
// ---------------------------------------------------------------------------
void View::draw(int w, int h, const ParticleWorld &world, const ParticleSpace &space, const Scene::Made &made)
{
    sampling = SUPERSAMPLE;
    const int tw = w * sampling, th = h * sampling;
    if (tw != glTargetW || th != glTargetH || !glFbo)
    {
        glTargetW = tw;
        glTargetH = th;
        if (!glFbo)
        {
            glGenFramebuffers(1, &glSceneFbo);
            glGenFramebuffers(1, &glFbo);
            glGenRenderbuffers(1, &glDepth);
        }
        glBindRenderbuffer(GL_RENDERBUFFER, glDepth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, tw, th);
        // The surface pass's samples and the picture, the one depth between them.
        for (auto [fbo, tex] : {std::pair<unsigned, unsigned *>{glSceneFbo, &glScene}, {glFbo, &glColour}})
        {
            makeTexture(*tex);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glBindFramebuffer(GL_FRAMEBUFFER, fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *tex, 0);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, glDepth);
        }
    }
    cam = makeCamera(tw, th);
    float mvp[16];
    cameraMatrix(cam, glm::length(cam.eye - centre) + 1.01f * radius, tw, th, mvp);

    // The frame's triangles: the level's edge, the bodies made here, the
    // grab's pull.
    std::vector<Vertex> edge, grab;
    edgeTriangles(edge);
    grabTriangles(grab);
    meshBodies(world, space, makeLook(world, made), mesh);
    frozenTriangles(space, mesh);
    if (debug)
        frozenOutlines(space, edge);
    // (The bodies drawn solid: their shape samples, the mesh's last
    // triangles (alpha 128; or one not drawn: alpha 0, all its
    // corners at 0), drawn with the surface.)
    auto sample = [&](size_t v) {
        const BodyVertex &b = mesh[v];
        return b.colour.a == 128 || (b.colour.a == 0 && b.x == 0.0f && b.y == 0.0f && b.z == 0.0f);
    };
    size_t network = mesh.size() - mesh.size() % 3;
    while (network >= 3 && sample(network - 3))
        network -= 3;
    const size_t solid = mesh.size() - network;
    std::vector<BodyVertex> frame(edge.size() + network);
    for (size_t k = 0; k < edge.size(); k++)
        frame[k] = {edge[k].x, edge[k].y, edge[k].z, edge[k].colour};
    std::copy(mesh.begin(), mesh.begin() + static_cast<long>(network), frame.begin() + static_cast<long>(edge.size()));
    for (const Vertex &v : grab)
        frame.push_back({v.x, v.y, v.z, v.colour});

    // 1. The surface: each sample its lit colour or its laid shape, nothing
    // (alpha 0) where it is not.
    glBindFramebuffer(GL_FRAMEBUFFER, glSceneFbo);
    glViewport(0, 0, tw, th);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glDisable(GL_BLEND);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    auto surfaceUniforms = [&](unsigned p) {
        glUseProgram(p);
        glUniformMatrix4fv(glGetUniformLocation(p, "uMvp"), 1, GL_FALSE, mvp);
        glUniform3f(glGetUniformLocation(p, "uEye"), cam.eye.x, cam.eye.y, cam.eye.z);
        colour3(p, "uOutside", SURFACE_OUTSIDE);
        colour3(p, "uInside", SURFACE_INSIDE);
        glUniform1f(glGetUniformLocation(p, "uAmbient"), SURFACE_AMBIENT);
    };
    surfaceUniforms(glSurface);
    glUniform1i(glGetUniformLocation(glSurface, "uLaid"), 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, glLaid);
    glBindVertexArray(glSurfaceVao);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(surfaceVertices));
    if (solid > 0)
    {
        glUseProgram(glFlat);
        glUniformMatrix4fv(glGetUniformLocation(glFlat, "uMvp"), 1, GL_FALSE, mvp);
        glBindVertexArray(glFlatVao);
        glBindBuffer(GL_ARRAY_BUFFER, glFlatVbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(solid * sizeof(BodyVertex)), mesh.data() + network,
                     GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(solid));
    }

    // 2. Resolved over the background, then over it (on the surface's
    // depths) in debug the mesh's edges, the level's edge, the bodies.
    glBindFramebuffer(GL_FRAMEBUFFER, glFbo);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glUseProgram(glResolve);
    glUniform1i(glGetUniformLocation(glResolve, "uScene"), 0);
    glUniform1i(glGetUniformLocation(glResolve, "uPalette"), 1);
    glUniform1f(glGetUniformLocation(glResolve, "uFillShade"), FILL_SHADE);
    glUniform1f(glGetUniformLocation(glResolve, "uOutlineShade"), OUTLINE_SHADE);
    glUniform1i(glGetUniformLocation(glResolve, "uBand"), static_cast<int>(LINE_NORMAL) * sampling);
    glUniform3f(glGetUniformLocation(glResolve, "uBackground"), BACKGROUND.r / 255.0f, BACKGROUND.g / 255.0f,
                BACKGROUND.b / 255.0f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, glScene);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, glPalette);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(glEmptyVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    if (debug)
    {
        surfaceUniforms(glWire);
        glBindVertexArray(glSurfaceVao);
        glUniform4f(glGetUniformLocation(glWire, "uWire"), SURFACE_EDGE.r / 255.0f, SURFACE_EDGE.g / 255.0f,
                    SURFACE_EDGE.b / 255.0f, SURFACE_EDGE.a / 255.0f);
        glUniform1f(glGetUniformLocation(glWire, "uWireHalf"), 0.5f * LINE_THIN * sampling);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(surfaceVertices));
    }
    if (!frame.empty())
    {
        glUseProgram(glFlat);
        glUniformMatrix4fv(glGetUniformLocation(glFlat, "uMvp"), 1, GL_FALSE, mvp);
        glBindVertexArray(glFlatVao);
        glBindBuffer(GL_ARRAY_BUFFER, glFlatVbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(frame.size() * sizeof(BodyVertex)), frame.data(),
                     GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(frame.size()));
    }
    // The solids, over all that (on the surface's and the bodies' depths:
    // what lies under the surface hidden, so it is seen cutting through
    // it), their faces away from the eye left out (each is convex: no
    // depth needed among its own faces); in debug their slices after them,
    // on the surface's depth alone (the solids write none), so seen
    // through them.
    std::vector<Vertex> solids;
    solidTriangles(world, solids);
    const size_t solidFaces = solids.size();
    if (debug)
        sliceTriangles(world, space, solids);
    if (!solids.empty())
    {
        std::vector<BodyVertex> faces;
        for (const Vertex &v : solids)
            faces.push_back({v.x, v.y, v.z, v.colour});
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);
        glUseProgram(glFlat);
        glUniformMatrix4fv(glGetUniformLocation(glFlat, "uMvp"), 1, GL_FALSE, mvp);
        glBindVertexArray(glFlatVao);
        glBindBuffer(GL_ARRAY_BUFFER, glFlatVbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(faces.size() * sizeof(BodyVertex)), faces.data(),
                     GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(solidFaces));
        glDisable(GL_CULL_FACE);
        if (faces.size() > solidFaces)
            glDrawArrays(GL_TRIANGLES, static_cast<GLint>(solidFaces),
                         static_cast<GLsizei>(faces.size() - solidFaces));
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, w, h);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glUseProgram(glPresent);
    glUniform1i(glGetUniformLocation(glPresent, "uPicture"), 0);
    glUniform1i(glGetUniformLocation(glPresent, "uSamples"), sampling);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, glColour);
    glBindVertexArray(glEmptyVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
}
