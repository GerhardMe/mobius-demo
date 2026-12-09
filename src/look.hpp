#pragma once
#include "mobius/mobius.hpp"
#include <utility>

// ---------------------------------------------------------------------------
// The look: Saddle's numbers (its src/view/map_view.cpp), the same, so the
// demo draws the surface and the bodies as Saddle did. The camera's field
// of view, distance and turning; the background, the surface's two sides
// and their light, the mesh's edges and the level's edge; the laid
// objects' fill and outline; the bodies' colours, halos, joins, cores, lift
// and stress.
// ---------------------------------------------------------------------------
namespace look
{
using mobius::Rgba;
inline constexpr float FIELD_OF_VIEW = 0.6f, ORBIT_ROOM = 0.75f;
// A surface as tall as it is wide (a sphere, a torus on edge) framed from
// further (ORBIT_ROOM is a flat map's: its corners may leave the picture).
inline constexpr float ORBIT_ROOM_ROUND = 1.15f;
inline constexpr float DRAG_TURN = 0.01f, ZOOM_STEP = 1.15f, ZOOM_MIN = 0.5f, ZOOM_MAX = 400.0f;
inline constexpr float DEFAULT_TURN = 0.0f, DEFAULT_TILT = 0.6f;
inline constexpr Rgba BACKGROUND = {20, 20, 30, 255};
inline constexpr Rgba SURFACE_OUTSIDE = {78, 92, 120, 255};
inline constexpr Rgba SURFACE_INSIDE = {96, 70, 82, 255};
inline constexpr float SURFACE_AMBIENT = 0.3f;
inline constexpr Rgba SURFACE_EDGE = {200, 225, 215, 64};
inline constexpr Rgba LEVEL_EDGE = {205, 215, 235, 255};
inline constexpr float LINE_THIN = 1.0f, LINE_NORMAL = 2.0f, LINE_THICK = 3.0f;
// The laid objects (Displaced's MapFill): each lit as the surface under it,
// filled FILL_SHADE as bright as its colour, outlined (LINE_NORMAL pixels
// in from its edge) OUTLINE_SHADE as bright.
inline constexpr float FILL_SHADE = 0.6f, OUTLINE_SHADE = 1.4f;
inline constexpr int SUPERSAMPLE = 2;
inline constexpr float LIFT = 1e-3f;
inline constexpr Rgba BODY_PALETTE[] = {{255, 214, 90, 255},  {120, 220, 255, 255}, {255, 130, 170, 255},
                                 {140, 240, 150, 255}, {200, 160, 255, 255}, {255, 160, 90, 255}};
inline constexpr float DOT_PIXELS = 3.0f;
inline constexpr int DOT_CORNERS = 24, CORE_CORNERS = 16;
inline constexpr float HALO_SHADE = 0.4f, CORE_SHARE = 0.4f, JOIN_SHARE = 0.22f;
inline constexpr float BODY_LIFT = 0.5f, LAYER_STEP = 0.15f;
inline constexpr float OUTLINE_SHARE = 0.3f, OUTLINE_PIXELS = 2.0f;
// What is selected, outlined; the grab's pull, and how near the cursor
// (pixels) a particle must be to be grabbed.
inline constexpr Rgba SELECTED_COLOUR = {255, 255, 255, 255};
inline constexpr Rgba GRAB_COLOUR = {245, 245, 250, 255};
inline constexpr float GRAB_PIXELS = 12.0f;
// The toolbox: its tool's outline under the pointer (the page's accent),
// and what static shapes (frozen into walls) are filled in where their
// drawing gives no colour, raised STATIC_LIFT units over the surface.
inline constexpr Rgba GHOST_COLOUR = {255, 214, 90, 255};
inline constexpr Rgba STATIC_COLOUR = {150, 140, 125, 255};
inline constexpr float STATIC_LIFT = 0.3f, STATIC_STEP = 0.05f; // (each static a step over the one before)
// The colours of the textures drawings name (data-texture, a game's
// skins: Displaced's player_skin, a brighter green than its own base colour,
// which drawn at FILL_SHADE was all but black, and player_eye), and
// whether what is drawn in one is never outlined, nor outlines what it
// meets (Displaced's map: the eyes black, the skin's outline stopping at
// them).
struct Texture
{
    const char *name;
    Rgba colour;
    bool quiet;
};
inline constexpr Texture TEXTURE_COLOURS[] = {
    {"player_skin.json", {120, 205, 100, 255}, false},
    {"player_eye.json", {18, 16, 22, 255}, true},
};
// The solids (3D things through the surface): each face this colour, lit
// by how squarely it faces the eye over SOLID_AMBIENT, opaque; a round one
// drawn in SOLID_ROWS rings of twice as many corners. In debug, where each
// cuts the surface (what the bodies meet) outlined in SLICE_COLOUR, seen
// through it.
inline constexpr Rgba SOLID_COLOUR = {150, 225, 255, 255};
inline constexpr Rgba SLICE_COLOUR = {255, 90, 120, 255};
inline constexpr float SOLID_AMBIENT = 0.35f;
inline constexpr int SOLID_ROWS = 16;
inline constexpr Rgba BLOOD = {150, 6, 10, 255};
inline constexpr float CALM = 0.1f;

} // namespace look
