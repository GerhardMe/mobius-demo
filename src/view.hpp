#pragma once
#include "mobius/mobius.hpp"
#include <vector>

// ---------------------------------------------------------------------------
// View — the map drawn as Saddle draws it (its MapView and GlMap, the look
// from the same constants), on WebGL2 (GlMap's shaders in GLSL ES 3.00:
// view_gl.cpp): the surface lit by how squarely each corner faces the eye
// (its outside and inside in two colours, an ambient floor), the laid
// objects on it (each sample's piece looked up on its triangle, then
// filled or outlined by its neighbours: GlMap's passes), in debug its
// mesh's edges (from each triangle's corner weights, smooth), the level's
// edge as a ribbon, and the bodies as Mobius meshes them (meshBodies):
// solid (a body of particles as discs and bands of their size, a shape as
// its drawing, piece by piece), drawn with the surface as shapes (each
// colour of a body a shape number after the laid ones', in their palette),
// so the resolve pass fills and outlines them as it does the laid ones; in
// debug as their networks (particles, joins), over the mesh's edges.
// Drawn SUPERSAMPLE times the canvas's width and height, each block of
// samples averaged into a pixel.
//
// The camera orbits the surface's middle (moved by pan), from far enough to
// see it all at zoom 1, `tilt` above the horizontal, turned `turn` about +Y.
// ---------------------------------------------------------------------------
class View
{
public:
    // The programs (the canvas's WebGL2 context current).
    bool init();
    // The surface to draw (its corners' normals, its open edges, the sphere
    // round it) and the objects laid on it (their pieces by triangle, their
    // colours); the first one frames the camera.
    void setSurface(const mobius::Surface &surface, const mobius::LaidShapes &laid);
    // The frame onto the canvas (w × h pixels): the surface, its edge, and
    // the bodies.
    void draw(int w, int h, const mobius::ParticleWorld &world, const mobius::ParticleSpace &space,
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
    // What is selected (bodies' ids: outlined, BodyLook's outline
    // and filled triangles, Saddle's SELECTED_COLOUR), and a grab's pull
    // (grabbing: a line from the held particle to the point it is pulled
    // to, a dot at its end).
    std::vector<int> selected;
    bool grabbing = false;
    glm::vec3 grabFrom{0.0f}, grabTo{0.0f};
    // The toolbox's tool where it would go (its outlines on the surface;
    // drawn as GHOST_COLOUR lines), and the scene's static shapes (frozen
    // into walls: drawn filled as the laid objects are; null: none).
    std::vector<std::vector<glm::vec3>> ghost;
    const std::vector<mobius::Scene::Frozen> *frozen = nullptr;

private:
    struct Vertex
    {
        float x, y, z;
        mobius::Rgba colour;
    };
    std::vector<mobius::BodyVertex> mesh; // the bodies' triangles, made each frame
    uint32_t surfaceVertices = 0;

    // The programs, the surface's buffer, the frame's triangles'
    // buffer, the laid pieces and their colours, the surface pass's samples
    // and the supersampled picture (one depth between them).
    unsigned glSurface = 0, glWire = 0, glResolve = 0, glFlat = 0, glPresent = 0;
    unsigned glSurfaceVao = 0, glSurfaceVbo = 0, glFlatVao = 0, glFlatVbo = 0, glEmptyVao = 0;
    unsigned glLaid = 0, glPalette = 0;
    unsigned glSceneFbo = 0, glScene = 0, glFbo = 0, glColour = 0, glDepth = 0;
    int glTargetW = 0, glTargetH = 0;
    std::vector<float> surfaceData; // per corner: position, normal, its triangle's first and end piece
    // The laid pieces, two vec4s each (corners a, b; c and its shape), and
    // per shape its fill (RGB, 0 to 1; alpha 0: quiet, never outlined nor
    // outlining what it meets) and its outline (shape 0 none): the laid
    // shapes' (laidFill, laidLine: as setSurface made them), then the
    // bodies' (makeLook, each frame).
    std::vector<float> pieceData, fillData, lineData, laidFill, laidLine;

    std::vector<glm::vec3> positions;
    std::vector<std::array<int, 2>> openEdges;
    glm::vec3 centre{0.0f}, shift{0.0f};
    float radius = 1.0f, zoom = 1.0f, turn = 0.0f, tilt = 0.6f;
    float orbitRoom = 1.0f; // look.hpp's ORBIT_ROOM, or ORBIT_ROOM_ROUND (setSurface)
    bool framed = false; // the camera set once (setSurface)
    mobius::Camera3D cam;
    int sampling = 2;

    mobius::Camera3D makeCamera(int w, int h) const;
    // The bodies' look (Saddle's numbers, each body's colour) for the camera
    // now, and the palette with their colours (makeLook in view.cpp).
    mobius::BodyLook makeLook(const mobius::ParticleWorld &world, const mobius::Scene::Made &made);
    // A made body's colour (its drawing's, or BODY_PALETTE's by its place),
    // and one of its drawing's elements' (quiet: never outlined).
    static mobius::Rgba bodyColour(const mobius::Scene::Made &made, size_t k);
    static mobius::Rgba elementColour(const mobius::Scene::Made &made, size_t k, int element, bool &quiet);
    void uploadPalette();
    // The level's edge as ribbons for the camera now.
    void edgeTriangles(std::vector<Vertex> &out) const;
    // The grab's pull as triangles, for the camera now (none if not grabbing).
    void grabTriangles(std::vector<Vertex> &out) const;
    // The world's solids as faces (wound counter-clockwise seen from
    // outside), lit for the camera now.
    void solidTriangles(const mobius::ParticleWorld &world, std::vector<Vertex> &out) const;
    // Where each solid cuts the surface (its slice, what the bodies meet)
    // as LINE_NORMAL ribbons for the camera now: on each triangle the part
    // of each flat face's line in it (its corners whole); a rounded solid's,
    // the edge between where its distance changes sign along the sides.
    void sliceTriangles(const mobius::ParticleWorld &world, const mobius::ParticleSpace &space,
                        std::vector<Vertex> &out) const;
    // The static shapes' triangles as shape samples (their palette entries:
    // frozenShapes, makeLook's), lit as the surface under each corner,
    // appended to out (the mesh's solid part).
    void frozenTriangles(const mobius::ParticleSpace &space, std::vector<mobius::BodyVertex> &out) const;
    std::vector<std::vector<int>> frozenShapes; // per static shape, per triangle
    // In debug, each static's own outline drawn over the fills (two
    // overlapping: both outlines seen).
    void frozenOutlines(const mobius::ParticleSpace &space, std::vector<Vertex> &out) const;
    void uploadSurface();
    void ribbon(std::vector<Vertex> &out, glm::vec3 a, glm::vec3 b, mobius::Rgba colour, float pixels) const;
};
