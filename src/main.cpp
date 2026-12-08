#include "mobius/mobius.hpp"
#include "look.hpp"
#include "view.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <emscripten.h>
#include <emscripten/html5.h>
#include <memory>
#include <string>
#include <utility>

using namespace mobius;

// ---------------------------------------------------------------------------
// The demo: a scene (?scene=NAME at first, from assets/scenes; break by default)
// stepped by Mobius on the CPU (its threads: ThreadPool) and drawn as Saddle
// draws it (View, on WebGL2), on the page's canvas, a frame each time the
// browser paints. The page (web/ui.js) has the input (pointer events:
// mouse, touch, pen; the keys) and calls in: scenes (demo_load), pause and
// the mesh (demo_toggle), the camera (demo_camera), and what the pointer
// does to bodies, as Saddle's editor: the body under a point
// (demo_body_at: a particle, or a shape), grabbed and dragged (demo_grab, demo_aim, demo_let_go:
// Mobius's Grab), selected by a click or a box (demo_select, demo_box,
// demo_clear), deleted (demo_delete).
//
// Nothing waits for the browser: a scene is loaded over a few frames
// (stepLoading), the page's loading bar painted between them.
// ---------------------------------------------------------------------------
void shotCamera();

namespace
{
struct Demo
{
    int width = 0, height = 0;
    // The scene (made anew for each loaded) and its world.
    std::string name;
    std::unique_ptr<Scene> scene;
    std::unique_ptr<ThreadPool> pool;
    std::unique_ptr<ParticleWorld> world;
    Scene::Made made;
    View view;
    bool paused = false;
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE gl = 0;
    // A scene being loaded, a stage a frame (loadStage: what it is doing; the
    // bar painted after each), its scene read (frames neither step nor draw
    // meanwhile).
    std::string loadName;
    int loadStage = 0;
    std::unique_ptr<Scene> loadScene;
    bool loadedOnce = false;
    // The pointer's work: a body held (grab: aimed at the surface under
    // the pointer, eased and, paused, stepped alone each frame) and the
    // bodies selected (ids).
    Grab grab;
    std::vector<int> selected;
    // Where on a shape the pointer last found it (demo_body_at: its offset
    // in the shape's frame), and where on the one held (grabOffset).
    Vec2 pickedOffset = {0.0f, 0.0f}, grabOffset = {0.0f, 0.0f};
    // What the page shows: frames and their time since it last said.
    int frames = 0;
    double since = 0.0, stepMs = 0.0; // (since: the page's clock, performance.now)
    // A picture asked for (?shot=SECONDS[&turn=&tilt=&debug=1]): the
    // canvas sent to /result after that much simulated time (frames of
    // 1/60 s, however fast they come), then nothing more.
    double shotAt = -1.0;
    int stepped = 0;
    bool shotTaken = false;
};
Demo demo;

void say(const std::string &line)
{
    printf("%s\n", line.c_str());
    EM_ASM({ if (window.mobiusSay) window.mobiusSay(UTF8ToString($0)); }, line.c_str());
}

// A parameter of the page's address (?key=value), or fallback.
std::string param(const char *key, const char *fallback)
{
    const std::string script = "new URLSearchParams(location.search).get('" + std::string(key) + "') || '" + fallback + "'";
    return std::string(emscripten_run_script_string(script.c_str()));
}

// What the demo is doing while it starts or loads a scene, on the page's
// loading bar ("" hides it).
void loading(const std::string &what)
{
    EM_ASM({ if (window.mobiusLoading) window.mobiusLoading(UTF8ToString($0)); }, what.c_str());
}

// WebGL2 on the canvas.
bool openGl()
{
    EmscriptenWebGLContextAttributes attributes;
    emscripten_webgl_init_context_attributes(&attributes);
    attributes.majorVersion = 2;
    attributes.minorVersion = 0;
    attributes.alpha = false;
    attributes.depth = false;
    attributes.antialias = false;
    demo.gl = emscripten_webgl_create_context("#canvas", &attributes);
    if (demo.gl <= 0)
        return false;
    emscripten_webgl_make_context_current(demo.gl);
    return true;
}

// The canvas as big as it is shown (device pixels).
void fitCanvas()
{
    double cssW = 0.0, cssH = 0.0;
    emscripten_get_element_css_size("#canvas", &cssW, &cssH);
    const double ratio = emscripten_get_device_pixel_ratio();
    const int w = std::max(1, static_cast<int>(cssW * ratio)), h = std::max(1, static_cast<int>(cssH * ratio));
    if (w == demo.width && h == demo.height)
        return;
    demo.width = w;
    demo.height = h;
    emscripten_set_canvas_element_size("#canvas", w, h);
}

void stepLoading();

// A frame: a step (unless paused), then the picture; once a second what
// it took told to the page (its status bar).
bool frame(double now, void *)
{
    if (demo.shotTaken)
        return false;
    if (!demo.loadName.empty())
    {
        stepLoading();
        return true;
    }
    if (!demo.world)
        return true;
    fitCanvas();
    const double started = emscripten_get_now();
    if (demo.grab.holding())
    {
        demo.grab.ease(*demo.world);
        if (demo.paused)
            demo.grab.stepAlone(*demo.world, 1.0f / 60.0f);
    }
    if (!demo.paused)
    {
        demo.world->step(1.0f / 60.0f);
        demo.stepped++;
    }
    demo.stepMs += emscripten_get_now() - started;
    // The grab's pull drawn from where the held particle was a step before.
    demo.view.grabbing = demo.grab.holding();
    if (demo.view.grabbing)
    {
        const ParticleWorld &world = *demo.world;
        const SpacePoint from = demo.grab.shape() >= 0
                                    ? world.placeShapePoint(world.shapes()[demo.grab.shape()], demo.grabOffset).at
                                    : world.particles()[demo.grab.particle()].at;
        demo.view.grabFrom = demo.scene->space->position(from);
    }
    demo.view.selected = demo.selected;
    demo.view.draw(demo.width, demo.height, *demo.world, *demo.scene->space, demo.made);
    // (In the same task as the drawing: the canvas still holds it.)
    if (demo.shotAt >= 0.0 && demo.stepped >= static_cast<int>(demo.shotAt * 60.0 + 0.5))
    {
        demo.shotTaken = true;
        EM_ASM({ fetch('/result', { method: 'POST', body: document.getElementById('canvas').toDataURL('image/png') }); });
    }
    demo.frames++;
    if (now - demo.since > 1000.0)
    {
        const double fps = demo.frames * 1000.0 / (now - demo.since), stepMs = demo.stepMs / std::max(1, demo.frames);
        EM_ASM({ if (window.mobiusStatus) window.mobiusStatus($0, $1, $2); }, fps, stepMs, demo.paused ? 1 : 0);
        demo.frames = 0;
        demo.stepMs = 0.0;
        demo.since = now;
    }
    return true;
}

// The bodies there are (each made one, its pieces counted as one: their
// roots among the particles and shapes not removed) and their particles.
void count(int &bodies, int &particles)
{
    const std::vector<ParticleWorld::Particle> &points = std::as_const(*demo.world).particles();
    std::vector<char> seen(std::max(0, demo.world->bodyCount()), 0);
    bodies = particles = 0;
    for (const ParticleWorld::Particle &p : points)
        if (!p.gone)
        {
            particles++;
            const int root = demo.world->rootOf(p.body);
            if (root >= 0 && root < static_cast<int>(seen.size()) && !seen[root])
            {
                seen[root] = 1;
                bodies++;
            }
        }
    for (const ParticleWorld::Shape &shape : demo.world->shapes())
    {
        const int root = shape.gone ? -1 : demo.world->rootOf(shape.body);
        if (root >= 0 && root < static_cast<int>(seen.size()) && !seen[root])
        {
            seen[root] = 1;
            bodies++;
        }
    }
}

// The bodies a body is part of: a jointed one's rigid part and limbs all
// (selected, deleted together), any other alone.
std::vector<int> wholeOf(int body)
{
    const int root = demo.world->rootOf(body);
    for (const std::shared_ptr<const JointedBody> &j : demo.made.jointed)
        if (j)
        {
            const std::vector<int> ids = j->bodies();
            if (std::find(ids.begin(), ids.end(), root) != ids.end())
                return ids;
        }
    return {body};
}
void select(int body)
{
    for (int b : wholeOf(body))
        if (std::find(demo.selected.begin(), demo.selected.end(), b) == demo.selected.end())
            demo.selected.push_back(b);
}

// What the pointer found (demo_body_at): a particle (0 up), a shape (the
// particles' count on: particles count + its number), or none (-1). Its
// shape (-1: a particle, or none) and its body (-1: none, or removed).
int shapeOf(int thing)
{
    const int particles = static_cast<int>(demo.world->particles().size());
    const int s = thing - particles;
    return thing >= particles && s < static_cast<int>(demo.world->shapes().size()) ? s : -1;
}
int bodyOf(int thing)
{
    const std::vector<ParticleWorld::Particle> &points = std::as_const(*demo.world).particles();
    if (thing >= 0 && thing < static_cast<int>(points.size()))
        return points[thing].gone ? -1 : points[thing].body;
    const int s = shapeOf(thing);
    return s >= 0 && !demo.world->shapes()[s].gone ? demo.world->shapes()[s].body : -1;
}

// The page told how many bodies are selected (its delete button).
void selectionChanged()
{
    EM_ASM({ if (window.mobiusSelected) window.mobiusSelected($0); }, static_cast<int>(demo.selected.size()));
}

// A point given by the page (CSS pixels from the canvas's top left) in the
// canvas's pixels.
float pixels(float css) { return css * static_cast<float>(emscripten_get_device_pixel_ratio()); }

// Whether the world is there to be pointed at (loaded, none loading).
bool pointable() { return demo.world && demo.loadName.empty(); }

// ---------------------------------------------------------------------------
// stepLoading — a stage of loading demo.loadName (assets/scenes/NAME.json),
// a frame each, the page's loading bar saying the next before it is
// painted: the scene read (its file, surface and laid objects); then its
// world, the bodies placed, the view on its surface, the page told what it
// holds. A scene that cannot be read leaves the one before running.
// ---------------------------------------------------------------------------
void stepLoading()
{
    const std::string name = demo.loadName;
    if (demo.loadStage == 0)
    {
        loading("loading " + name);
        demo.loadStage = 1;
        return;
    }
    if (demo.loadStage == 1)
    {
        demo.loadScene = std::make_unique<Scene>();
        const std::string path = "assets/scenes/" + name + ".json";
        if (!demo.loadScene->load(path, "assets/surfaces"))
        {
            demo.loadScene.reset();
            demo.loadName.clear();
            loading("");
            say("Could not load " + path);
            return;
        }
        loading("placing the bodies");
        demo.loadStage = 2;
        return;
    }
    demo.grab.forget();
    demo.selected.clear();
    selectionChanged();
    demo.world.reset();
    demo.scene = std::move(demo.loadScene);
    demo.name = name;
    demo.loadName.clear();
    demo.world = std::make_unique<ParticleWorld>(*demo.scene->space);
    demo.world->pool = demo.pool.get();
    demo.made = demo.scene->populate(*demo.world);
    demo.view.setSurface(demo.scene->surface, demo.scene->laid);
    if (!demo.loadedOnce)
        shotCamera();
    demo.loadedOnce = true;
    int bodies = 0, particles = 0;
    count(bodies, particles);
    demo.frames = 0;
    demo.stepMs = 0.0;
    demo.since = emscripten_performance_now();
    EM_ASM({ if (window.mobiusScene) window.mobiusScene(UTF8ToString($0), $1, $2, UTF8ToString($3)); }, name.c_str(),
           bodies, particles, demo.scene->surfaceFile.c_str());
}

// A scene to load from the next frame on (stepLoading); one already
// loading is given up for it.
void startLoading(const std::string &name)
{
    demo.loadName = name;
    demo.loadStage = 0;
    demo.loadScene.reset();
}

} // namespace

// ---------------------------------------------------------------------------
// demo_load — a scene loaded by name, over the next few frames
// (stepLoading).
// ---------------------------------------------------------------------------
extern "C" EMSCRIPTEN_KEEPALIVE void demo_load(const char *name) { startLoading(name); }

// ---------------------------------------------------------------------------
// demo_toggle — the page's switches: 0 pause, 1 the mesh's edges. Returns
// the switch's state now.
// ---------------------------------------------------------------------------
extern "C" EMSCRIPTEN_KEEPALIVE int demo_toggle(int what)
{
    if (what == 0)
        return demo.paused = !demo.paused;
    if (what == 1)
        return demo.view.debug = !demo.view.debug;
    return 0;
}

// ---------------------------------------------------------------------------
// demo_camera — the camera moved by the page's pointer: 0 turned (a drag of
// a, b CSS pixels), 1 moved along the screen (likewise), 2 zoomed (a: steps
// of the wheel, fractions for a pinch; positive closer).
// ---------------------------------------------------------------------------
extern "C" EMSCRIPTEN_KEEPALIVE void demo_camera(int what, float a, float b)
{
    if (what == 0)
        demo.view.orbit(pixels(a), pixels(b));
    else if (what == 1)
        demo.view.pan(pixels(a), pixels(b));
    else if (what == 2)
        demo.view.zoomBy(a);
}

// ---------------------------------------------------------------------------
// demo_body_at — what is under a point of the canvas (CSS pixels), on the
// last frame's picture: the particle within reach CSS pixels of it (or its
// dot), not behind the surface; else the shape on the surface there
// (ParticleWorld::shapeAt; where on it kept for demo_grab); -1 if none (as
// shapeOf numbers them).
// ---------------------------------------------------------------------------
extern "C" EMSCRIPTEN_KEEPALIVE int demo_body_at(float x, float y, float reach)
{
    if (!pointable())
        return -1;
    Surface::Place place;
    float depth = 0.0f;
    const bool hit = demo.view.pick(demo.scene->surface, pixels(x), pixels(y), place, depth);
    const int particle =
        demo.view.particleAt(*demo.world, *demo.scene->space, pixels(x), pixels(y), pixels(reach), hit, depth);
    if (particle >= 0 || !hit)
        return particle;
    const int shape = demo.world->shapeAt({place.triangle, demo.scene->surface.chartPoint(place)}, demo.pickedOffset);
    return shape < 0 ? -1 : static_cast<int>(demo.world->particles().size()) + shape;
}

// The surface point under a point of the canvas (CSS pixels); false if none.
static bool surfaceAt(float x, float y, SpacePoint &out)
{
    Surface::Place place;
    float depth = 0.0f;
    if (!demo.view.pick(demo.scene->surface, pixels(x), pixels(y), place, depth))
        return false;
    out = {place.triangle, demo.scene->surface.chartPoint(place)};
    demo.view.grabTo = demo.scene->surface.position(place);
    return true;
}

// ---------------------------------------------------------------------------
// demo_grab, demo_aim, demo_let_go — a particle or a shape (demo_body_at's;
// a shape where it found it) grabbed, pulled to the surface under the
// pointer (x, y: CSS pixels; whole: the whole body, not turning), then to
// where it moves, then let go (paused, or the whole body: it stays).
// Nothing waits (Grab). demo_grab says whether it holds.
// ---------------------------------------------------------------------------
extern "C" EMSCRIPTEN_KEEPALIVE int demo_grab(int thing, float x, float y, int whole)
{
    if (!pointable() || bodyOf(thing) < 0)
        return 0;
    const ParticleWorld &world = *demo.world;
    const int shape = shapeOf(thing);
    SpacePoint target = shape >= 0 ? world.placeShapePoint(world.shapes()[shape], demo.pickedOffset).at
                                   : world.particles()[thing].at;
    if (!surfaceAt(x, y, target))
        demo.view.grabTo = demo.scene->space->position(target);
    // (A jointed body grabbed whole by a limb: held by its rigid part, a
    // shape, steady, at the point grabbed, its limbs following.)
    int held = shape;
    Vec2 offset = demo.pickedOffset;
    if (held < 0 && whole)
    {
        const int root = world.rootOf(bodyOf(thing));
        for (const std::shared_ptr<const JointedBody> &j : demo.made.jointed)
            if (j && j->rigid.shape >= 0)
            {
                const std::vector<int> ids = j->bodies();
                if (std::find(ids.begin(), ids.end(), root) == ids.end())
                    continue;
                const ParticleWorld::Shape &s = world.shapes()[j->rigid.shape];
                const Vec2 d = demo.scene->space->between(s.at, world.particles()[thing].at);
                const Vec2 across = {-s.axis.y, s.axis.x};
                held = j->rigid.shape;
                offset = {d.dot(s.axis), s.hand * d.dot(across)};
            }
    }
    if (held >= 0)
    {
        demo.grabOffset = offset;
        demo.grab.startOnShape(*demo.world, held, demo.grabOffset, target, whole != 0,
                               wholeOf(world.shapes()[held].body));
    }
    else
        demo.grab.start(*demo.world, thing, target, whole != 0, wholeOf(bodyOf(thing)));
    return demo.grab.holding() ? 1 : 0;
}

extern "C" EMSCRIPTEN_KEEPALIVE void demo_aim(float x, float y)
{
    SpacePoint target;
    if (pointable() && demo.grab.holding() && surfaceAt(x, y, target))
        demo.grab.aim(*demo.world, target);
}

extern "C" EMSCRIPTEN_KEEPALIVE void demo_let_go()
{
    if (pointable())
        demo.grab.release(*demo.world, demo.paused);
}

// ---------------------------------------------------------------------------
// demo_select, demo_box, demo_clear — the selection: a click on a particle
// or a shape (demo_body_at's; -1: on nothing) selects its body, or adds it
// (add: shift); a click on nothing clears it unless adding. A box (CSS
// pixels, any two corners) selects every body with a particle or a shape's
// middle in it on the last frame's picture (adding: to what was selected). Each returns how many are selected.
// ---------------------------------------------------------------------------
extern "C" EMSCRIPTEN_KEEPALIVE int demo_select(int thing, int add)
{
    if (!pointable())
        return static_cast<int>(demo.selected.size());
    const int body = bodyOf(thing);
    if (!add)
        demo.selected.clear();
    if (body >= 0)
        select(body);
    selectionChanged();
    return static_cast<int>(demo.selected.size());
}

extern "C" EMSCRIPTEN_KEEPALIVE int demo_box(float x0, float y0, float x1, float y1, int add)
{
    if (!pointable())
        return static_cast<int>(demo.selected.size());
    if (!add)
        demo.selected.clear();
    const float bx0 = pixels(std::min(x0, x1)), bx1 = pixels(std::max(x0, x1));
    const float by0 = pixels(std::min(y0, y1)), by1 = pixels(std::max(y0, y1));
    const std::vector<ParticleWorld::Particle> &points = std::as_const(*demo.world).particles();
    for (const ParticleWorld::Particle &p : points)
    {
        float x, y;
        if (!p.gone && demo.view.toScreen(demo.scene->space->position(p.at), x, y) && x >= bx0 && x <= bx1 &&
            y >= by0 && y <= by1 && std::find(demo.selected.begin(), demo.selected.end(), p.body) == demo.selected.end())
            select(p.body);
    }
    for (const ParticleWorld::Shape &shape : std::as_const(*demo.world).shapes())
    {
        float x, y;
        if (!shape.gone && demo.view.toScreen(demo.scene->space->position(shape.at), x, y) && x >= bx0 && x <= bx1 &&
            y >= by0 && y <= by1 && std::find(demo.selected.begin(), demo.selected.end(), shape.body) == demo.selected.end())
            select(shape.body);
    }
    selectionChanged();
    return static_cast<int>(demo.selected.size());
}

// Whether body b is part of what body a is part of (a jointed body's rigid
// part and limbs: wholeOf), for tools/input-check.
extern "C" EMSCRIPTEN_KEEPALIVE int demo_together(int a, int b)
{
    if (!demo.world)
        return 0;
    const std::vector<int> whole = wholeOf(a);
    return std::find(whole.begin(), whole.end(), b) != whole.end() ? 1 : 0;
}

extern "C" EMSCRIPTEN_KEEPALIVE int demo_clear()
{
    demo.selected.clear();
    selectionChanged();
    return 0;
}

// ---------------------------------------------------------------------------
// demo_delete — the selected bodies removed (none selected: the body under
// the point x, y, CSS pixels; x < 0: none); a held one let go first. The
// page told the counts anew (mobiusCounts). Returns how many were removed.
// ---------------------------------------------------------------------------
extern "C" EMSCRIPTEN_KEEPALIVE int demo_delete(float x, float y)
{
    if (!pointable())
        return 0;
    std::vector<int> doomed = demo.selected;
    if (doomed.empty() && x >= 0.0f)
    {
        const int body = bodyOf(demo_body_at(x, y, look::GRAB_PIXELS));
        if (body >= 0)
            doomed = wholeOf(body);
    }
    if (doomed.empty())
        return 0;
    for (int body : doomed)
    {
        if (demo.grab.holding() && demo.grab.heldBody() == body)
            demo.grab.forget();
        demo.world->removeBody(body);
    }
    demo.selected.clear();
    selectionChanged();
    int bodies = 0, particles = 0;
    count(bodies, particles);
    EM_ASM({ if (window.mobiusCounts) window.mobiusCounts($0, $1); }, bodies, particles);
    return static_cast<int>(doomed.size());
}

// ---------------------------------------------------------------------------
// demo_where — for the checks (tools/input-check.mjs): where a body (by id)
// is, as the page's window.mobiusWhere: its particle nearest its middle on
// the canvas (CSS pixels; -1 if behind the camera), its middle in level
// units, and how many particles it has left. Returns that count.
// ---------------------------------------------------------------------------
extern "C" EMSCRIPTEN_KEEPALIVE int demo_where(int body)
{
    if (!pointable())
        return 0;
    const std::vector<ParticleWorld::Particle> &points = std::as_const(*demo.world).particles();
    glm::vec3 middle(0.0f);
    int n = 0;
    for (const ParticleWorld::Particle &p : points)
        if (p.body == body && !p.gone)
        {
            middle += demo.scene->space->position(p.at);
            n++;
        }
    float x = -1.0f, y = -1.0f;
    if (n > 0)
    {
        middle /= static_cast<float>(n);
        float best = 1e30f;
        for (const ParticleWorld::Particle &p : points)
            if (p.body == body && !p.gone)
            {
                const glm::vec3 at = demo.scene->space->position(p.at);
                const float d = glm::length(at - middle);
                float px, py;
                if (d < best && demo.view.toScreen(at, px, py))
                {
                    best = d;
                    x = px;
                    y = py;
                }
            }
    }
    const float ratio = static_cast<float>(emscripten_get_device_pixel_ratio());
    EM_ASM({ window.mobiusWhere = ({ x: $0, y: $1, middle: [$2, $3, $4], particles: $5 }); }, x < 0.0f ? -1.0f : x / ratio,
           y < 0.0f ? -1.0f : y / ratio, middle.x, middle.y, middle.z, n);
    return n;
}

// The camera a picture asks for (?shot=: turn=, tilt=, debug=1, close=ZOOM:
// zoomed in on a made body's middle, the first or body=K's, --view-save
// --close), set once the first scene has loaded.
void shotCamera()
{
    if (demo.shotAt < 0.0)
        return;
    demo.view.setAngles(static_cast<float>(std::atof(param("turn", "0").c_str())),
                        static_cast<float>(std::atof(param("tilt", "0.6").c_str())));
    demo.view.debug = param("debug", "0") == "1";
    const float close = static_cast<float>(std::atof(param("close", "0").c_str()));
    const size_t k = static_cast<size_t>(std::max(0, std::atoi(param("body", "0").c_str())));
    if (close <= 0.0f || k >= demo.made.bodies.size())
        return;
    // (A shape's middle its pose's; it has no particles.)
    const ParticleBody &body = demo.made.bodies[k];
    glm::vec3 middle(0.0f);
    for (int i : body.particles)
        middle += demo.scene->space->position(demo.world->particles()[i].at);
    if (!body.particles.empty())
        middle /= static_cast<float>(body.particles.size());
    else
        for (const ParticleWorld::Shape &shape : demo.world->shapes())
            if (shape.body == body.body)
                middle = demo.scene->space->position(shape.at);
    demo.view.focus(middle, close);
}

int main()
{
    demo.shotAt = std::atof(param("shot", "-1").c_str());
    if (!openGl())
    {
        loading("");
        say("This browser has no WebGL2");
        return 1;
    }
    demo.pool = std::make_unique<ThreadPool>();
    loading("compiling the shaders");
    if (!demo.view.init())
    {
        loading("");
        say("The view could not start here");
        return 1;
    }
    startLoading(param("scene", "break"));
    emscripten_request_animation_frame_loop(frame, nullptr);
    EM_ASM({ window.mobiusReady = true; });
    return 0;
}
