#pragma once
#include "mobius/mobius.hpp"
#include <vector>
#include <webgpu/webgpu.h>

// ---------------------------------------------------------------------------
// View — the map drawn as Saddle draws it (its MapView and GlMap, the look
// from the same constants), on WebGPU: the surface lit by how squarely each
// corner faces the eye (its outside and inside in two colours, an ambient
// floor), the laid objects on it (each sample's piece looked up on its
// triangle, then filled or outlined by its neighbours: GlMap's passes), in
// debug its mesh's edges (from each triangle's corner weights,
// smooth), the level's edge as a ribbon, and the bodies as the physics drew
// them on the GPU (halos, joins, cores: GpuPhysics::drawBodies), never
// read back; with the physics on the CPU, the same made there (meshBodies).
// Zoomed out (a body's particles nearer than SOLID_PIXELS) a body is drawn
// solid instead: its skin (Mobius's Skin), a shape drawn with the surface
// (its shape number after the laid ones', its colour in their palette), so
// the resolve pass fills and outlines it as it does them.
// Drawn SUPERSAMPLE times the canvas's width and height, each block of
// samples averaged into a pixel.
//
// The camera orbits the surface's middle (moved by pan), from far enough to
// see it all at zoom 1, `tilt` above the horizontal, turned `turn` about +Y.
//
// On WebGPU (init, draw) or, where the browser has none, on WebGL2 (initGl,
// drawGl: view_gl.cpp, Saddle's GlMap in GLSL ES; the physics then on the
// CPU, its bodies made there).
// ---------------------------------------------------------------------------
class View
{
public:
    // The pipelines, for pictures of `format` (the canvas's).
    bool init(WGPUDevice device, WGPUTextureFormat format);
    // The same on WebGL2 (the canvas's context current).
    bool initGl();
    // The surface to draw (its corners' normals, its open edges, the sphere
    // round it) and the objects laid on it (their pieces by triangle, their
    // colours); the first one frames the camera.
    void setSurface(const mobius::Surface &surface, const mobius::LaidShapes &laid);
    // The frame into target (w × h pixels): the surface, its edge, and the
    // bodies (on the GPU's physics: drawn there).
    void draw(WGPUTextureView target, int w, int h, mobius::GpuPhysics &gpu, const mobius::ParticleWorld &world,
              const mobius::ParticleSpace &space, const mobius::Scene::Made &made);
    void drawGl(int w, int h, const mobius::ParticleWorld &world, const mobius::ParticleSpace &space,
                const mobius::Scene::Made &made);

    void orbit(float dx, float dy);
    void pan(float dx, float dy);
    void zoomBy(float steps);
    void reset();
    void setAngles(float turnTo, float tiltTo)
    {
        turn = turnTo;
        tilt = tiltTo;
    }
    // Zoomed in by `zoomTo` on a point (Saddle's MapView::focus).
    void focus(glm::vec3 point, float zoomTo);
    bool debug = false;
    // The bodies drawn solid: -1 as the zoom has it (SOLID_PIXELS), 0 never, 1 always.
    int solid = -1;

    // Against the last frame's picture (x, y: the canvas's pixels from its
    // top left; MapView's): the surface under a pixel (the camera's ray
    // through it, Surface::pick: the place and its depth; false if none);
    // the particle nearest the pixel within `reach` pixels (or its dot's
    // radius, if larger) and not behind the surface there (-1: none); where
    // a point is on the canvas (false if behind the camera).
    bool pick(const mobius::Surface &surface, float x, float y, mobius::Surface::Place &at, float &depth) const;
    int particleAt(const mobius::ParticleWorld &world, const mobius::ParticleSpace &space, float x, float y,
                   float reach, bool hit, float depth) const;
    bool toScreen(glm::vec3 p, float &x, float &y) const;
    // What is selected (bodies' ids: outlined, BodyDrawer::Look's outline
    // and filled triangles, Saddle's SELECTED_COLOUR), and a grab's pull
    // (grabbing: a line from the held particle to the point it is pulled
    // to, a dot at its end).
    std::vector<int> selected;
    bool grabbing = false;
    glm::vec3 grabFrom{0.0f}, grabTo{0.0f};

private:
    struct Vertex
    {
        float x, y, z;
        mobius::Rgba colour;
    };
    WGPUDevice device = nullptr;
    WGPUQueue queue = nullptr;
    WGPURenderPipeline surfacePipeline = nullptr, wirePipeline = nullptr, resolvePipeline = nullptr,
                       flatPipeline = nullptr, presentPipeline = nullptr, shapesPipeline = nullptr;
    WGPUBindGroupLayout presentLayout = nullptr, piecesLayout = nullptr, resolveLayout = nullptr;
    WGPUBuffer uniforms = nullptr, surfaceBuffer = nullptr, edgeBuffer = nullptr, meshBuffer = nullptr;
    WGPUBuffer piecesBuffer = nullptr, paletteBuffer = nullptr;
    size_t edgeCapacity = 0, meshCapacity = 0;
    std::vector<mobius::BodyVertex> mesh; // the bodies made on the CPU (its physics')
    WGPUBindGroup uniformGroup = nullptr, presentGroup = nullptr, piecesGroup = nullptr, resolveGroup = nullptr;
    WGPUTexture scene = nullptr, colour = nullptr, depth = nullptr; // scene: the surface pass's samples
    int targetW = 0, targetH = 0;
    uint32_t surfaceVertices = 0;

    // WebGL2's: the programs, the surface's buffer, the frame's triangles'
    // buffer, the laid pieces and their colours, the surface pass's samples
    // and the supersampled picture (one depth between them).
    bool onGl = false;
    unsigned glSurface = 0, glWire = 0, glResolve = 0, glFlat = 0, glPresent = 0;
    unsigned glSurfaceVao = 0, glSurfaceVbo = 0, glFlatVao = 0, glFlatVbo = 0, glEmptyVao = 0;
    unsigned glLaid = 0, glPalette = 0;
    unsigned glSceneFbo = 0, glScene = 0, glFbo = 0, glColour = 0, glDepth = 0;
    int glTargetW = 0, glTargetH = 0;
    std::vector<float> surfaceData; // per corner: position, normal, its triangle's first and end piece
    // The laid pieces, two vec4s each (corners a, b; c and its shape), and
    // per shape its colour (RGBA, 0 to 1; shape 0 none).
    std::vector<float> pieceData, paletteData;

    std::vector<glm::vec3> positions;
    std::vector<std::array<int, 2>> openEdges;
    glm::vec3 centre{0.0f}, shift{0.0f};
    float radius = 1.0f, zoom = 1.0f, turn = 0.0f, tilt = 0.6f;
    bool framed = false; // the camera set once (setSurface)
    mobius::Camera3D cam;
    int sampling = 2;

    mobius::Camera3D makeCamera(int w, int h) const;
    // The bodies' look (Saddle's numbers, each body's colour) for the camera
    // now; those drawn solid in `sheet` (their skins: makeSkins).
    mobius::BodyDrawer::Look makeLook(const mobius::ParticleWorld &world, const mobius::ParticleSpace &space,
                                      const mobius::Scene::Made &made);
    // A made body's colour (its drawing's, or BODY_PALETTE's by its place).
    static mobius::Rgba bodyColour(const mobius::Scene::Made &made, size_t k);
    // Its skin's pieces' colours (a drawing's elements', in order).
    static std::vector<mobius::Rgba> pieceColours(const mobius::Scene::Made &made, size_t k);
    // Each made body's skin, made again when the bodies made change (skinKey:
    // each one's first particle), and the palette with their colours after
    // the laid shapes' (laidPalette: paletteData as setSurface made it; the
    // bodies' shapes numbered from laidShapes).
    void makeSkins(const mobius::Scene::Made &made);
    void uploadPalette();
    void uploadPaletteGl();
    std::vector<mobius::Skin> skins;
    std::vector<int> skinKey;
    std::vector<std::vector<int>> pieceShapes; // per made body, each piece's shape number
    mobius::SkinSheet sheet;
    std::vector<float> laidPalette;
    int laidShapes = 1;
    int solidVertices = 0; // the bodies' last vertices: shape samples (BodyDrawer::solidVertices)
    // The level's edge as ribbons for the camera now.
    void edgeTriangles(std::vector<Vertex> &out) const;
    // The grab's pull as triangles, for the camera now (none if not grabbing).
    void grabTriangles(std::vector<Vertex> &out) const;
    void uploadSurface();
    void uploadSurfaceGl();
    void makeResolveGroup();
    void makeTargets(int w, int h);
    void ribbon(std::vector<Vertex> &out, glm::vec3 a, glm::vec3 b, mobius::Rgba colour, float pixels) const;
};
