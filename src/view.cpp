#include "view.hpp"
#include "look.hpp"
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
// v made unit length, or zero if it has none.
glm::vec3 normalizedOrZero(glm::vec3 v)
{
    const float length = glm::length(v);
    return length > 0.0f ? v / length : glm::vec3(0.0f);
}
} // namespace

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
    laidFill.clear();
    if (hasLaid)
    {
        for (const LaidShapes::Piece &piece : laid.pieces)
            pieceData.insert(pieceData.end(), {piece.a.x, piece.a.y, piece.b.x, piece.b.y, piece.c.x, piece.c.y,
                                               static_cast<float>(piece.shape), 0.0f});
        for (const SvgShape::Colour &c : laid.colours)
            laidFill.insert(laidFill.end(), {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f});
    }
    // (Shape 0 none: the bodies' from 1 at least.)
    if (laidFill.empty())
        laidFill.assign(4, 1.0f);
    laidLine = laidFill;
    fillData = laidFill;
    lineData = laidLine;
    uploadSurface();

    glm::vec3 low = positions.empty() ? glm::vec3(0.0f) : positions[0], high = low;
    for (const glm::vec3 &p : positions)
    {
        low = glm::min(low, p);
        high = glm::max(high, p);
    }
    centre = 0.5f * (low + high);
    orbitRoom = high.y - low.y > 0.5f * std::max(high.x - low.x, high.z - low.z) ? ORBIT_ROOM_ROUND : ORBIT_ROOM;
    radius = 1e-3f;
    for (const glm::vec3 &p : positions)
        radius = std::max(radius, glm::length(p - centre));
    // The camera framed the first time only: a restart, or another scene,
    // keeps it where the user put it.
    if (!framed)
        reset();
    framed = true;
}

// What a drawing's outline is drawn in: its texture's colour, where
// look.hpp knows it (a game's skins: Displaced's creature's), else its own;
// quiet: its texture never outlined.
Rgba outlineColour(const SvgShape::Outline &o, bool *quiet = nullptr)
{
    if (quiet)
        *quiet = false;
    for (const Texture &t : TEXTURE_COLOURS)
        if (o.texture == t.name)
        {
            if (quiet)
                *quiet = t.quiet;
            return t.colour;
        }
    return {o.colour.r, o.colour.g, o.colour.b, 255};
}

// ---------------------------------------------------------------------------
// elementColour, bodyColour — a drawn element's colour (the first outline
// of it; quiet as outlineColour's), and a made body's: its drawing's first
// element's, or BODY_PALETTE's by its place among the bodies made.
// ---------------------------------------------------------------------------
Rgba View::elementColour(const Scene::Made &made, size_t k, int element, bool &quiet)
{
    quiet = false;
    const Scene::BodySpec &spec = *made.specs[k];
    for (const SvgShape::Outline &o : spec.svg.outlines)
        if (!spec.file.empty() && o.element == element)
            return outlineColour(o, &quiet);
    return bodyColour(made, k);
}

Rgba View::bodyColour(const Scene::Made &made, size_t k)
{
    const Scene::BodySpec &spec = *made.specs[k];
    if (spec.file.empty() || spec.svg.outlines.empty())
        return BODY_PALETTE[k % (sizeof BODY_PALETTE / sizeof BODY_PALETTE[0])];
    return outlineColour(spec.svg.outlines.front());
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
    const float distance = orbitRoom * radius / std::sin(0.5f * FIELD_OF_VIEW) / zoom;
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
    const float distance = orbitRoom * radius / std::sin(0.5f * FIELD_OF_VIEW) / zoom;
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
// bodies made; the pieces it broke into keep it). In debug each body as its
// network (particles, joins; a shape's drawing see-through, each piece
// outlined in its colour); else
// solid (BodyLook: discs and bands of the particles' size, a shape's
// drawing), each colour of a made body a shape number of its own after the
// laid shapes' (its pieces of one colour one shape: no outline between a
// head and its limbs, or between the pieces it broke into), its palette
// entry its fill and outline (white if selected; a quiet texture's none).
// ---------------------------------------------------------------------------
BodyLook View::makeLook(const ParticleWorld &world, const Scene::Made &made)
{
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
    auto madeOf = [&](int body) {
        const int root = world.rootOf(body);
        return root >= 0 && root < static_cast<int>(madeIndex.size()) ? madeIndex[root] : -1;
    };
    auto isSelected = [&](int body) {
        for (int b : selected)
            if (b == body || world.rootOf(b) == world.rootOf(body))
                return true;
        return false;
    };

    // The palette: the laid shapes', then each made body's colours.
    fillData = laidFill;
    lineData = laidLine;
    std::vector<std::vector<std::pair<Rgba, int>>> numbers(made.bodies.size()); // per made body: colour, number
    auto numberOf = [&](size_t k, Rgba c, bool quiet, bool chosen) {
        for (const auto &[used, n] : numbers[k])
            if (used.r == c.r && used.g == c.g && used.b == c.b)
                return n;
        const int n = static_cast<int>(fillData.size() / 4);
        numbers[k].push_back({c, n});
        fillData.insert(fillData.end(), {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, quiet ? 0.0f : 1.0f});
        const float white = 1.0f / OUTLINE_SHADE;
        if (chosen)
            lineData.insert(lineData.end(), {white, white, white, 1.0f});
        else
            lineData.insert(lineData.end(), {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f});
        return n;
    };
    // Per body id, its particles' colour (a limb's: its part's outline's),
    // and their drawn size (a limb's its drawing's width).
    std::vector<Rgba> particleColour(world.bodyCount(), BODY_PALETTE[0]);
    std::vector<float> solidScale(world.bodyCount(), 1.0f);
    for (int body = 0; body < world.bodyCount(); body++)
    {
        const int k = madeOf(body);
        if (k < 0)
            continue;
        particleColour[body] = bodyColour(made, static_cast<size_t>(k));
        if (k < static_cast<int>(made.jointed.size()) && made.jointed[k])
            for (const JointedBody::Limb &limb : made.jointed[k]->limbs)
                if (limb.body == world.rootOf(body))
                {
                    solidScale[body] = 1.0f / JointedBody::LIMB_THICKNESS;
                    for (const SvgShape::Outline &o : made.specs[k]->svg.outlines)
                        if (o.part == limb.part)
                        {
                            particleColour[body] = outlineColour(o);
                            break;
                        }
                }
    }

    BodyLook look;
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
    look.pieceShapes.resize(world.bodyCount());
    look.solidScale = solidScale;
    for (int body = 0; body < world.bodyCount(); body++)
    {
        const int k = madeOf(body);
        Rgba c = particleColour[body], node = c;
        if (!debug && k >= 0) // solid: its shape number instead
        {
            const int n = numberOf(static_cast<size_t>(k), c, false, isSelected(body));
            c.a = 0;
            node = {static_cast<uint8_t>(n & 255), static_cast<uint8_t>(n >> 8), 0, 0};
        }
        look.lineColour.push_back(c);
        look.nodeColour.push_back(node);
        look.outlineColour.push_back(debug && isSelected(body) ? SELECTED_COLOUR : Rgba{0, 0, 0, 0});
    }
    // A shape's pieces (a drawing's elements), each in its element's colour:
    // its shape number, or in debug the colour itself.
    look.pieceColours.resize(world.bodyCount());
    for (const ParticleWorld::Shape &s : world.shapes())
    {
        const int k = madeOf(s.body);
        if (s.gone || k < 0)
            continue;
        for (const ParticleWorld::Shape::Piece &piece : s.drawing)
        {
            bool quiet = false;
            const Rgba c = elementColour(made, static_cast<size_t>(k), piece.piece, quiet);
            if (debug)
                look.pieceColours[s.body].push_back(c);
            else
                look.pieceShapes[s.body].push_back(numberOf(static_cast<size_t>(k), c, quiet, isSelected(s.body)));
        }
    }
    // The static shapes: per triangle a shape number, its drawn element's
    // colour (a shrine's parts each theirs), or STATIC_COLOUR where it has
    // no drawing; one colour one number across them all, so statics of a
    // colour that overlap are one shape (filled as one, no outline between).
    frozenShapes.clear();
    std::vector<std::pair<Rgba, int>> used;
    if (frozen)
        for (const Scene::Frozen &f : *frozen)
        {
            frozenShapes.emplace_back();
            for (size_t t = 0; t < f.triangles.size(); t++)
            {
                Rgba c = STATIC_COLOUR;
                if (f.spec && !f.spec->file.empty())
                    for (const SvgShape::Outline &o : f.spec->svg.outlines)
                        if (t < f.elements.size() ? o.element == f.elements[t] : true)
                        {
                            c = outlineColour(o);
                            break;
                        }
                int n = -1;
                for (const auto &[u, k] : used)
                    if (u.r == c.r && u.g == c.g && u.b == c.b)
                        n = k;
                if (n < 0)
                {
                    n = static_cast<int>(fillData.size() / 4);
                    used.push_back({c, n});
                    fillData.insert(fillData.end(), {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f});
                    lineData.insert(lineData.end(), {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f});
                }
                frozenShapes.back().push_back(n);
            }
        }
    uploadPalette();
    if (!debug || selected.empty())
        return look;
    // In debug the selected are outlined, and their triangles (whole: their
    // three joins there) filled over the outline, so it shows round their edge.
    const std::vector<ParticleWorld::Particle> &points = world.particles();
    for (const ParticleBody &body : made.bodies)
        for (const std::array<int, 3> &t : body.triangles)
        {
            const ParticleWorld::Particle &p0 = points[t[0]];
            if (p0.gone || !isSelected(p0.body) || p0.body != points[t[1]].body || p0.body != points[t[2]].body ||
                !world.linked(t[0], t[1]) || !world.linked(t[1], t[2]) || !world.linked(t[2], t[0]))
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
// pulled to (MapView's, a few pixels across); and the toolbox's ghost.
void View::grabTriangles(std::vector<Vertex> &out) const
{
    for (const std::vector<glm::vec3> &loop : ghost)
        for (size_t k = 0; k < loop.size(); k++)
            ribbon(out, loop[k], loop[(k + 1) % loop.size()], GHOST_COLOUR, LINE_NORMAL);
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

// ---------------------------------------------------------------------------
// solidTriangles — see the header. A diamond as its eight faces, its six
// tips exact; anything else (a rounded box, a sphere, a capsule) as a
// sphere of rings round its middle, each corner moved out along its way
// to where the solid's distance is 0 (halved towards it: a solid is
// convex, so a ray from its middle leaves it once). Each face lit by how
// squarely it faces the eye, as the surface is.
// ---------------------------------------------------------------------------
void View::solidTriangles(const ParticleWorld &world, std::vector<Vertex> &out) const
{
    auto face = [&](glm::vec3 a, glm::vec3 b, glm::vec3 c) {
        const glm::vec3 n = normalizedOrZero(glm::cross(b - a, c - a));
        const glm::vec3 toEye = normalizedOrZero(cam.eye - (a + b + c) / 3.0f);
        const float light = SOLID_AMBIENT + (1.0f - SOLID_AMBIENT) * std::max(0.0f, glm::dot(n, toEye));
        const Rgba colour = {static_cast<uint8_t>(SOLID_COLOUR.r * light), static_cast<uint8_t>(SOLID_COLOUR.g * light),
                             static_cast<uint8_t>(SOLID_COLOUR.b * light), SOLID_COLOUR.a};
        for (const glm::vec3 &p : {a, b, c})
            out.push_back({p.x, p.y, p.z, colour});
    };
    for (const ParticleWorld::Solid &s : world.solids)
    {
        const glm::vec3 middle = s.where();
        if (s.form == ParticleWorld::Solid::Form::Diamond)
        {
            const glm::vec3 half = s.half + glm::vec3(s.radius);
            for (int k = 0; k < 8; k++)
            {
                const glm::vec3 sign(k & 1 ? -1.0f : 1.0f, k & 2 ? -1.0f : 1.0f, k & 4 ? -1.0f : 1.0f);
                const glm::vec3 x = middle + s.turn * glm::vec3(sign.x * half.x, 0.0f, 0.0f);
                const glm::vec3 y = middle + s.turn * glm::vec3(0.0f, sign.y * half.y, 0.0f);
                const glm::vec3 z = middle + s.turn * glm::vec3(0.0f, 0.0f, sign.z * half.z);
                if (sign.x * sign.y * sign.z > 0.0f)
                    face(x, y, z);
                else
                    face(x, z, y);
            }
            continue;
        }
        const float far = s.extent();
        auto corner = [&](int row, int column) {
            const float lat = static_cast<float>(M_PI) * static_cast<float>(row) / SOLID_ROWS;
            const float lon = static_cast<float>(M_PI) * static_cast<float>(column) / SOLID_ROWS;
            const glm::vec3 way(std::sin(lat) * std::cos(lon), std::cos(lat), std::sin(lat) * std::sin(lon));
            float in = 0.0f, outside = far;
            glm::vec3 grows;
            for (int step = 0; step < 20; step++)
            {
                const float mid = 0.5f * (in + outside);
                (s.distance(middle + way * mid, grows) < 0.0f ? in : outside) = mid;
            }
            return middle + way * outside;
        };
        for (int row = 0; row < SOLID_ROWS; row++)
            for (int column = 0; column < 2 * SOLID_ROWS; column++)
            {
                const glm::vec3 a = corner(row, column), b = corner(row + 1, column);
                const glm::vec3 c = corner(row + 1, column + 1), d = corner(row, column + 1);
                if (row > 0)
                    face(a, d, c);
                if (row + 1 < SOLID_ROWS)
                    face(a, c, b);
            }
    }
}

// ---------------------------------------------------------------------------
// flatFaces — a solid's faces as planes round its middle (their way out in
// xyz, how far out in w), if they are flat and meet at sharp edges: a
// diamond's eight, a box's six; none for a rounded one.
// ---------------------------------------------------------------------------
static std::vector<glm::vec4> flatFaces(const ParticleWorld::Solid &s)
{
    std::vector<glm::vec4> faces;
    if (s.form == ParticleWorld::Solid::Form::Diamond)
    {
        const glm::vec3 k = 1.0f / glm::max(s.half, glm::vec3(1e-6f));
        const float across = glm::length(k);
        for (int f = 0; f < 8; f++)
        {
            const glm::vec3 sign(f & 1 ? -1.0f : 1.0f, f & 2 ? -1.0f : 1.0f, f & 4 ? -1.0f : 1.0f);
            faces.push_back(glm::vec4(s.turn * (sign * k / across), 1.0f / across + s.radius));
        }
    }
    else if (s.radius <= 0.0f)
        for (int f = 0; f < 6; f++)
        {
            glm::vec3 way(0.0f);
            way[f / 2] = f % 2 ? -1.0f : 1.0f;
            faces.push_back(glm::vec4(s.turn * way, s.half[f / 2]));
        }
    return faces;
}

// ---------------------------------------------------------------------------
// sliceTriangles — see the header: each triangle within reach of a solid.
// One with flat faces: where each face's plane crosses the triangle, the
// part of that line within all the other faces, so the slice's corners are
// whole wherever in a triangle they fall (joining the crossings on the
// triangle's sides cut them off). A rounded one: the points where its
// distance is 0 along the triangle's sides joined.
// ---------------------------------------------------------------------------
void View::sliceTriangles(const ParticleWorld &world, const ParticleSpace &space, std::vector<Vertex> &out) const
{
    const auto *surface = dynamic_cast<const SurfaceParticleSpace *>(&space);
    if (!surface)
        return;
    for (const ParticleWorld::Solid &s : world.solids)
    {
        const glm::vec3 middle = s.where();
        const float far = s.extent() + 2.0f * space.cellSize();
        const std::vector<glm::vec4> faces = flatFaces(s);
        for (size_t t = 0; t < surface->mesh().size(); t++)
        {
            const MeshCell &c = surface->mesh()[t];
            if (glm::length(c.origin - middle) > far)
                continue;
            glm::vec3 at[3], way;
            float d[3];
            for (int k = 0; k < 3; k++)
            {
                at[k] = space.position({static_cast<int>(t), c.corner[k]});
                d[k] = s.distance(at[k], way);
            }
            glm::vec3 cuts[2];
            int n = 0;
            for (size_t f = 0; f < faces.size(); f++)
            {
                auto past = [&](size_t g, const glm::vec3 &p) { return glm::dot(glm::vec3(faces[g]), p - middle) - faces[g].w; };
                n = 0;
                for (int k = 0; k < 3 && n < 2; k++)
                {
                    const int j = (k + 1) % 3;
                    const float from = past(f, at[k]), to = past(f, at[j]);
                    if ((from < 0.0f) != (to < 0.0f))
                        cuts[n++] = at[k] + (at[j] - at[k]) * (from / (from - to));
                }
                if (n < 2)
                    continue;
                float first = 0.0f, last = 1.0f; // the shares of it within the others
                for (size_t g = 0; g < faces.size() && first < last; g++)
                {
                    const float from = past(g, cuts[0]), to = past(g, cuts[1]);
                    if (g == f || (from <= 0.0f && to <= 0.0f))
                        continue;
                    if (from > 0.0f && to > 0.0f)
                        last = first;
                    else if (from > 0.0f)
                        first = std::max(first, from / (from - to));
                    else
                        last = std::min(last, from / (from - to));
                }
                if (first < last)
                    ribbon(out, cuts[0] + (cuts[1] - cuts[0]) * first, cuts[0] + (cuts[1] - cuts[0]) * last, SLICE_COLOUR,
                           LINE_NORMAL);
            }
            if (!faces.empty())
                continue;
            for (int k = 0; k < 3 && n < 2; k++)
            {
                const int j = (k + 1) % 3;
                if ((d[k] < 0.0f) != (d[j] < 0.0f))
                    cuts[n++] = at[k] + (at[j] - at[k]) * (d[k] / (d[k] - d[j]));
            }
            if (n == 2)
                ribbon(out, cuts[0], cuts[1], SLICE_COLOUR, LINE_NORMAL);
        }
    }
}

// ---------------------------------------------------------------------------
// frozenTriangles — see the header: each corner raised STATIC_LIFT (and a
// hair more with distance) towards the eye, each static STATIC_STEP more
// than the one put before it (two overlapping in different colours fought
// for the same depth, flickering: the later now lies over), lit by the
// surface's smooth normal there (as meshBodies lights the bodies).
// ---------------------------------------------------------------------------
void View::frozenTriangles(const ParticleSpace &space, std::vector<BodyVertex> &out) const
{
    if (!frozen)
        return;
    for (size_t k = 0; k < frozen->size() && k < frozenShapes.size(); k++)
        for (size_t n = 0; n < (*frozen)[k].triangles.size() && n < frozenShapes[k].size(); n++)
            for (const SpacePoint &q : (*frozen)[k].triangles[n])
            {
                const glm::vec3 p = space.position(q), toEye = cam.eye - p;
                const float distance = glm::length(toEye);
                const float light = SURFACE_AMBIENT + (1.0f - SURFACE_AMBIENT) *
                                                          std::fabs(glm::dot(space.smoothNormal(q), toEye / distance));
                const float lift = STATIC_LIFT + STATIC_STEP * static_cast<float>(k);
                const glm::vec3 raised = p + toEye * ((lift + LIFT * distance) / distance);
                const int shape = frozenShapes[k][n];
                out.push_back({raised.x, raised.y, raised.z,
                               {static_cast<uint8_t>(shape & 255), static_cast<uint8_t>(shape >> 8),
                                static_cast<uint8_t>(std::clamp(light, 0.0f, 1.0f) * 255.0f + 0.5f), 128}});
            }
}

// ---------------------------------------------------------------------------
// frozenOutlines — see the header: each static's outline loops as ribbons
// LINE_NORMAL wide, in its first triangle's colour made bright (the
// outline's shade), raised over every static's fill (frozenTriangles').
// ---------------------------------------------------------------------------
void View::frozenOutlines(const ParticleSpace &space, std::vector<Vertex> &out) const
{
    if (!frozen)
        return;
    for (size_t k = 0; k < frozen->size() && k < frozenShapes.size(); k++)
    {
        Rgba c = STATIC_COLOUR;
        if (!frozenShapes[k].empty())
        {
            const float *f = &fillData[4 * frozenShapes[k][0]];
            auto bright = [](float v) { return static_cast<uint8_t>(std::min(255.0f, v * OUTLINE_SHADE * 255.0f)); };
            c = {bright(f[0]), bright(f[1]), bright(f[2]), 255};
        }
        const float lift = STATIC_LIFT + STATIC_STEP * static_cast<float>(frozen->size());
        auto raised = [&](SpacePoint q) {
            const glm::vec3 p = space.position(q), toEye = cam.eye - p;
            const float distance = glm::length(toEye);
            return p + toEye * ((lift + LIFT * distance) / distance);
        };
        for (const std::vector<SpacePoint> &loop : (*frozen)[k].outline)
            for (size_t i = 0; i < loop.size(); i++)
                ribbon(out, raised(loop[i]), raised(loop[(i + 1) % loop.size()]), c, LINE_NORMAL);
    }
}
