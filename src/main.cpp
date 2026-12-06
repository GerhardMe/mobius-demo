#include "mobius/gpu/webgpu_device.hpp"
#include "mobius/mobius.hpp"
#include "look.hpp"
#include "view.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <emscripten.h>
#include <emscripten/html5.h>
#include <memory>
#include <string>
#include <utility>
#include <webgpu/webgpu.h>

using namespace mobius;

// ---------------------------------------------------------------------------
// The demo: a scene (?scene=NAME at first, from assets/scenes; break by default)
// stepped on the GPU through the browser's WebGPU and drawn as Saddle draws
// it (View), on the page's canvas, a frame each time the browser paints.
// The page (web/ui.js) has the input (pointer events: mouse, touch, pen;
// the keys) and calls in: scenes (demo_load), the physics on the GPU or
// the CPU (demo_physics), pause and the mesh (demo_toggle), the camera
// (demo_camera), and what the pointer does to bodies, as Saddle's editor:
// the body under a point (demo_body_at), grabbed and dragged (demo_grab,
// demo_aim, demo_let_go: Mobius's Grab), selected by a click or a box
// (demo_select, demo_box, demo_clear), deleted (demo_delete).
//
// Setting up waits for the browser (the adapter, the device, the
// pipelines: JSPI hands it its turn meanwhile); a frame never waits (the
// breaks are read when they are back: GpuPhysics::waitForBreaks off; what
// is read, the particles under the pointer, the grab's strain, is the step
// before's copy: ParticleWorld::lateReads). Only the JSPI exports
// (demo_physics, demo_load, demo_delete) may wait: removing a body fetches
// the GPU's world. While one waits (switching) the frames and the other
// exports do nothing.
// ---------------------------------------------------------------------------
namespace
{
struct Demo
{
    WGPUInstance instance = nullptr;
    WGPUAdapter adapter = nullptr;
    WGPUDevice device = nullptr;
    WGPUSurface surface = nullptr;
    WGPUTextureFormat format = WGPUTextureFormat_BGRA8Unorm;
    int width = 0, height = 0;
    // The scene (made anew for each loaded), its world and its physics on
    // the GPU (on its surface: made anew with it).
    std::string name;
    std::unique_ptr<Scene> scene;
    std::unique_ptr<ThreadPool> pool;
    std::unique_ptr<ParticleWorld> world;
    std::unique_ptr<GpuPhysics> gpu;
    Scene::Made made;
    View view;
    bool paused = false;
    // No WebGPU here: drawn on WebGL2, the physics on the CPU.
    bool onGl = false;
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE gl = 0;
    // Switching the physics between the GPU and the CPU, or loading a scene
    // (frames neither step nor draw meanwhile).
    bool switching = false;
    // The pointer's work: a body held (grab: aimed at the surface under
    // the pointer, eased and, paused, stepped alone each frame) and the
    // bodies selected (ids).
    Grab grab;
    std::vector<int> selected;
    // What the page shows: frames and their time since it last said.
    int frames = 0;
    double since = 0.0, stepMs = 0.0; // (since: the page's clock, performance.now)
    // The physics on the CPU or the GPU, chosen for each scene (Mobius's
    // PhysicsChoice: by its size, then measured each second) unless the
    // page chose (?physics=, or switched by hand). A switch it asks for is
    // made by the page (demo_physics: going to the CPU waits), so asked
    // marks one on its way (not measured meanwhile); chosenFrom: when the
    // scene loaded (choosing's time told).
    PhysicsChoice choice;
    bool choosing = false, asked = false;
    double chosenFrom = 0.0;
    // A picture asked for (?shot=SECONDS[&turn=&tilt=&debug=1]): the
    // canvas sent to /result after that much simulated time (frames of
    // 1/60 s, however fast they come), then nothing more.
    double shotAt = -1.0;
    int stepped = 0;
    bool shotTaken = false;
};
Demo demo;

std::string text(WGPUStringView v)
{
    return v.data ? std::string(v.data, v.length == WGPU_STRLEN ? std::strlen(v.data) : v.length) : std::string();
}

void say(const std::string &line)
{
    printf("%s\n", line.c_str());
    EM_ASM({ if (window.mobiusSay) window.mobiusSay(UTF8ToString($0)); }, line.c_str());
}

// The browser given its turn until it has painted (a frame's animation
// callbacks, then a task after them; a tenth of a second at most, as a
// hidden page paints nothing). Waits: from main or a JSPI export only.
EM_ASYNC_JS(void, nextPaint, (), {
    await new Promise(done => {
        requestAnimationFrame(() => setTimeout(done, 0));
        setTimeout(done, 100);
    });
});

// What the demo is doing while it starts or loads a scene, on the page's
// loading bar ("" hides it). Where the browser can be waited for (JSPI),
// it is let paint the bar before going on, so each stage shows, however
// long what follows blocks the page (reading and laying a scene). From
// main or a JSPI export only.
void loading(const std::string &what)
{
    EM_ASM({ if (window.mobiusLoading) window.mobiusLoading(UTF8ToString($0)); }, what.c_str());
    static const bool canWait = EM_ASM_INT({ return window.mobiusJspi ? 1 : 0; });
    if (canWait && !what.empty())
        nextPaint();
}

struct Answer
{
    void *got = nullptr;
    std::string message;
};

// The instance (able to wait), the adapter (the fast one), the device with
// all the adapter allows, the canvas as a surface.
bool openGpu()
{
    WGPUInstanceDescriptor instanceInfo = WGPU_INSTANCE_DESCRIPTOR_INIT;
    const WGPUInstanceFeatureName timed = WGPUInstanceFeatureName_TimedWaitAny;
    instanceInfo.requiredFeatureCount = 1;
    instanceInfo.requiredFeatures = &timed;
    demo.instance = wgpuCreateInstance(&instanceInfo);
    if (!demo.instance)
        return false;
    Answer adapter;
    WGPURequestAdapterOptions options = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
    options.powerPreference = WGPUPowerPreference_HighPerformance;
    WGPURequestAdapterCallbackInfo adapterCallback = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
    adapterCallback.mode = WGPUCallbackMode_WaitAnyOnly;
    adapterCallback.callback = [](WGPURequestAdapterStatus status, WGPUAdapter got, WGPUStringView message, void *a, void *) {
        static_cast<Answer *>(a)->got = status == WGPURequestAdapterStatus_Success ? got : nullptr;
        static_cast<Answer *>(a)->message = text(message);
    };
    adapterCallback.userdata1 = &adapter;
    WGPUFutureWaitInfo wait{wgpuInstanceRequestAdapter(demo.instance, &options, adapterCallback), false};
    wgpuInstanceWaitAny(demo.instance, 1, &wait, UINT64_MAX);
    demo.adapter = static_cast<WGPUAdapter>(adapter.got);
    if (!demo.adapter)
    {
        say("No WebGPU adapter: " + adapter.message);
        return false;
    }
    WGPUAdapterInfo info = WGPU_ADAPTER_INFO_INIT;
    wgpuAdapterGetInfo(demo.adapter, &info);
    say("WebGPU on " + text(info.vendor) + " " + text(info.architecture) + " " + text(info.device));
    wgpuAdapterInfoFreeMembers(info);

    WGPULimits limits = WGPU_LIMITS_INIT;
    wgpuAdapterGetLimits(demo.adapter, &limits);
    WGPUDeviceDescriptor deviceInfo = WGPU_DEVICE_DESCRIPTOR_INIT;
    deviceInfo.requiredLimits = &limits;
    // The GPU's time measured where the browser allows it (the status line).
    const WGPUFeatureName timestamps = WGPUFeatureName_TimestampQuery;
    if (wgpuAdapterHasFeature(demo.adapter, timestamps))
    {
        deviceInfo.requiredFeatureCount = 1;
        deviceInfo.requiredFeatures = &timestamps;
    }
    deviceInfo.uncapturedErrorCallbackInfo.callback = [](WGPUDevice const *, WGPUErrorType, WGPUStringView message,
                                                         void *, void *) { say("WebGPU error: " + text(message)); };
    Answer device;
    WGPURequestDeviceCallbackInfo deviceCallback = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
    deviceCallback.mode = WGPUCallbackMode_WaitAnyOnly;
    deviceCallback.callback = [](WGPURequestDeviceStatus status, WGPUDevice got, WGPUStringView message, void *a, void *) {
        static_cast<Answer *>(a)->got = status == WGPURequestDeviceStatus_Success ? got : nullptr;
        static_cast<Answer *>(a)->message = text(message);
    };
    deviceCallback.userdata1 = &device;
    wait = {wgpuAdapterRequestDevice(demo.adapter, &deviceInfo, deviceCallback), false};
    wgpuInstanceWaitAny(demo.instance, 1, &wait, UINT64_MAX);
    demo.device = static_cast<WGPUDevice>(device.got);
    if (!demo.device)
    {
        say("No WebGPU device: " + device.message);
        return false;
    }

    WGPUEmscriptenSurfaceSourceCanvasHTMLSelector canvas = WGPU_EMSCRIPTEN_SURFACE_SOURCE_CANVAS_HTML_SELECTOR_INIT;
    canvas.selector = WGPUStringView{"#canvas", WGPU_STRLEN};
    WGPUSurfaceDescriptor surfaceInfo = WGPU_SURFACE_DESCRIPTOR_INIT;
    surfaceInfo.nextInChain = &canvas.chain;
    demo.surface = wgpuInstanceCreateSurface(demo.instance, &surfaceInfo);
    WGPUSurfaceCapabilities capabilities = WGPU_SURFACE_CAPABILITIES_INIT;
    wgpuSurfaceGetCapabilities(demo.surface, demo.adapter, &capabilities);
    if (capabilities.formatCount > 0)
        demo.format = capabilities.formats[0];
    wgpuSurfaceCapabilitiesFreeMembers(capabilities);
    return true;
}

// WebGL2 on the canvas (where there is no WebGPU).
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

// The canvas as big as it is shown (device pixels), the surface made to fit.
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
    if (demo.onGl)
        return;
    WGPUSurfaceConfiguration config = WGPU_SURFACE_CONFIGURATION_INIT;
    config.device = demo.device;
    config.format = demo.format;
    config.usage = WGPUTextureUsage_RenderAttachment;
    config.width = static_cast<uint32_t>(w);
    config.height = static_cast<uint32_t>(h);
    config.alphaMode = WGPUCompositeAlphaMode_Opaque;
    config.presentMode = WGPUPresentMode_Fifo;
    wgpuSurfaceConfigure(demo.surface, &config);
}

void choose(double fps, double stepMs, double now);

// A frame: a step (unless paused), then the picture; once a second what
// it took told to the page (its status bar).
bool frame(double now, void *)
{
    if (demo.shotTaken)
        return false;
    if (demo.switching || !demo.world)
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
        demo.view.grabFrom = demo.scene->space->position(std::as_const(*demo.world).particles()[demo.grab.particle()].at);
    demo.view.selected = demo.selected;
    WGPUSurfaceTexture texture = WGPU_SURFACE_TEXTURE_INIT;
    if (demo.onGl)
        demo.view.drawGl(demo.width, demo.height, *demo.world, *demo.scene->space, demo.made);
    else
        wgpuSurfaceGetCurrentTexture(demo.surface, &texture);
    if (texture.texture)
    {
        WGPUTextureView target = wgpuTextureCreateView(texture.texture, nullptr);
        demo.view.draw(target, demo.width, demo.height, *demo.gpu, *demo.world, *demo.scene->space, demo.made);
        wgpuTextureViewRelease(target);
        wgpuTextureRelease(texture.texture);
    }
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
        const double gpuMs = demo.gpu && demo.gpu->timed ? demo.gpu->gpuMs / demo.gpu->timed : -1.0;
        EM_ASM({ if (window.mobiusStatus) window.mobiusStatus($0, $1, $2, $3, $4); }, demo.world->gpu ? 1 : 0, fps,
               stepMs, gpuMs, demo.paused ? 1 : 0);
        if (demo.choosing && !demo.asked && !demo.paused)
            choose(fps, stepMs, now);
        demo.frames = 0;
        demo.stepMs = 0.0;
        demo.since = now;
        if (demo.gpu)
        {
            demo.gpu->gpuMs = 0.0;
            demo.gpu->timed = 0;
        }
    }
    return true;
}

// A second measured while choosing where the physics steps: a switch
// asked of the page if the choice wants one (frames never wait: the page
// calls demo_physics), the page told once it is chosen and why.
void choose(double fps, double stepMs, double now)
{
    const bool onGpu = demo.world->gpu != nullptr;
    const bool want = demo.choice.measured(onGpu, fps, stepMs);
    if (want != onGpu)
    {
        demo.asked = true;
        EM_ASM({ if (window.mobiusSwitch) window.mobiusSwitch($0); }, want ? 1 : 0);
    }
    if (!demo.choice.deciding())
    {
        demo.choosing = false;
        EM_ASM({ if (window.mobiusChosen) window.mobiusChosen(UTF8ToString($0), $1); }, demo.choice.why().c_str(),
               (now - demo.chosenFrom) / 1000.0);
    }
}

// The bodies there are (each made one, its pieces counted as one: their
// roots among the particles not removed) and their particles.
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

// The page told how many bodies are selected (its delete button).
void selectionChanged()
{
    EM_ASM({ if (window.mobiusSelected) window.mobiusSelected($0); }, static_cast<int>(demo.selected.size()));
}

// A point given by the page (CSS pixels from the canvas's top left) in the
// canvas's pixels.
float pixels(float css) { return css * static_cast<float>(emscripten_get_device_pixel_ratio()); }

// Whether the world is there to be pointed at (loaded, not switching).
bool pointable() { return demo.world && !demo.switching; }

// A scene loaded (assets/scenes/NAME.json): its world, its physics on the
// GPU (where there is one; on it if where is 1, the CPU if 0, -1: chosen,
// PhysicsChoice::start by its particles, then measured), the view on its
// surface; the page told what it holds. The bodies placed on the CPU, then
// given to the GPU (nothing to wait for). Waits for the GPU (the physics'
// pipelines): from main or a JSPI export only.
bool loadScene(const std::string &name, int where)
{
    loading("loading " + name);
    auto scene = std::make_unique<Scene>();
    const std::string path = "assets/scenes/" + name + ".json";
    if (!scene->load(path, "assets/surfaces"))
    {
        loading("");
        say("Could not load " + path);
        return false;
    }
    demo.grab.forget();
    demo.selected.clear();
    selectionChanged();
    demo.world.reset();
    demo.gpu.reset();
    demo.scene = std::move(scene);
    demo.name = name;
    demo.world = std::make_unique<ParticleWorld>(*demo.scene->space);
    demo.world->pool = demo.pool.get();
    demo.world->lateReads = true;
    if (!demo.onGl)
    {
        demo.gpu = std::make_unique<GpuPhysics>();
        auto device = std::make_unique<WebGpuDevice>(demo.instance, demo.device);
        loading("starting the physics");
        if (!device->init() || !demo.gpu->start(std::move(device), *demo.scene->space))
        {
            loading("");
            say("The physics could not start on this GPU");
            return false;
        }
        demo.gpu->waitForBreaks = false;
    }
    loading("placing the bodies");
    demo.made = demo.scene->populate(*demo.world);
    demo.view.setSurface(demo.scene->surface, demo.scene->laid);
    int bodies = 0, particles = 0;
    count(bodies, particles);
    demo.choosing = demo.gpu && where < 0;
    demo.asked = false;
    if (demo.choosing)
        where = demo.choice.start(particles, EM_ASM_DOUBLE({ return window.mobiusRefresh || 60; })) ? 1 : 0;
    if (demo.gpu && where == 1)
        demo.world->setGpu(demo.gpu.get());
    demo.frames = 0;
    demo.stepMs = 0.0;
    demo.since = demo.chosenFrom = emscripten_performance_now();
    EM_ASM({ if (window.mobiusScene) window.mobiusScene(UTF8ToString($0), $1, $2, UTF8ToString($3), $4); }, name.c_str(),
           bodies, particles, demo.scene->surfaceFile.c_str(), demo.world->gpu ? 1 : 0);
    if (demo.choosing && !demo.choice.deciding()) // (decided by the count)
        choose(0.0, 0.0, demo.chosenFrom);
    return true;
}

} // namespace

// ---------------------------------------------------------------------------
// demo_physics — the physics on the GPU (1) or the CPU (0), switched while
// running; called from the page (a JSPI export: going to the CPU waits for
// the GPU's world to come back), by hand (byHand: the choice the user's
// from then on, for this scene) or as the choice asked (mobiusSwitch).
// Returns where it is now.
// ---------------------------------------------------------------------------
extern "C" EMSCRIPTEN_KEEPALIVE int demo_physics(int onGpu, int byHand)
{
    if (byHand)
        demo.choosing = false;
    if (!demo.world || demo.switching || demo.onGl)
        return demo.world && demo.world->gpu ? 1 : 0;
    demo.switching = true;
    demo.world->setGpu(onGpu ? demo.gpu.get() : nullptr);
    demo.switching = false;
    demo.asked = false;
    demo.frames = 0;
    demo.stepMs = 0.0;
    demo.since = emscripten_performance_now();
    return demo.world->gpu ? 1 : 0;
}

// ---------------------------------------------------------------------------
// demo_load — a scene loaded by name (a JSPI export: it waits for the GPU),
// the physics where (1 the GPU, 0 the CPU, -1 chosen: loadScene). 1 if it
// loaded.
// ---------------------------------------------------------------------------
extern "C" EMSCRIPTEN_KEEPALIVE int demo_load(const char *name, int where)
{
    if (demo.switching)
        return 0;
    demo.switching = true;
    const bool ok = loadScene(name, where);
    demo.switching = false;
    return ok ? 1 : 0;
}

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
// demo_body_at — the particle under a point of the canvas (CSS pixels), on
// the last frame's picture: within reach CSS pixels of it (or its dot),
// not behind the surface; -1 if none. Read as the step before left it.
// ---------------------------------------------------------------------------
extern "C" EMSCRIPTEN_KEEPALIVE int demo_body_at(float x, float y, float reach)
{
    if (!pointable())
        return -1;
    Surface::Place place;
    float depth = 0.0f;
    const bool hit = demo.view.pick(demo.scene->surface, pixels(x), pixels(y), place, depth);
    return demo.view.particleAt(*demo.world, *demo.scene->space, pixels(x), pixels(y), pixels(reach), hit, depth);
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
// demo_grab, demo_aim, demo_let_go — a particle (demo_body_at's) grabbed,
// pulled to the surface under the pointer (x, y: CSS pixels; whole: the
// whole body, not turning), then to where it moves, then let go (paused,
// or the whole body: it stays). Nothing waits (Grab). demo_grab says
// whether it holds.
// ---------------------------------------------------------------------------
extern "C" EMSCRIPTEN_KEEPALIVE int demo_grab(int particle, float x, float y, int whole)
{
    if (!pointable())
        return 0;
    const std::vector<ParticleWorld::Particle> &points = std::as_const(*demo.world).particles();
    if (particle < 0 || particle >= static_cast<int>(points.size()) || points[particle].gone)
        return 0;
    SpacePoint target = points[particle].at;
    if (!surfaceAt(x, y, target))
        demo.view.grabTo = demo.scene->space->position(target);
    demo.grab.start(*demo.world, particle, target, whole != 0,
                    wholeOf(std::as_const(*demo.world).particles()[particle].body));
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
// (-1: on nothing) selects its body, or adds it (add: shift); a click on
// nothing clears it unless adding. A box (CSS pixels, any two corners)
// selects every body with a particle in it on the last frame's picture
// (adding: to what was selected). Each returns how many are selected.
// ---------------------------------------------------------------------------
extern "C" EMSCRIPTEN_KEEPALIVE int demo_select(int particle, int add)
{
    if (!pointable())
        return static_cast<int>(demo.selected.size());
    const std::vector<ParticleWorld::Particle> &points = std::as_const(*demo.world).particles();
    const bool onBody = particle >= 0 && particle < static_cast<int>(points.size()) && !points[particle].gone;
    if (!add)
        demo.selected.clear();
    if (onBody)
        select(points[particle].body);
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
// the point x, y, CSS pixels; x < 0: none); a held one let go first. A
// JSPI export: removing fetches the GPU's world (waits). The page told the
// counts anew (mobiusCounts). Returns how many were removed.
// ---------------------------------------------------------------------------
extern "C" EMSCRIPTEN_KEEPALIVE int demo_delete(float x, float y)
{
    if (!pointable())
        return 0;
    std::vector<int> doomed = demo.selected;
    if (doomed.empty() && x >= 0.0f)
    {
        const int particle = demo_body_at(x, y, look::GRAB_PIXELS);
        if (particle >= 0)
            doomed = wholeOf(std::as_const(*demo.world).particles()[particle].body);
    }
    if (doomed.empty())
        return 0;
    demo.switching = true;
    for (int body : doomed)
    {
        if (demo.grab.holding() && demo.grab.heldBody() == body)
            demo.grab.forget();
        demo.world->removeBody(body);
    }
    demo.switching = false;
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

int main()
{
    auto param = [](const char *key, const char *fallback) {
        const std::string script = "new URLSearchParams(location.search).get('" + std::string(key) + "') || '" + fallback + "'";
        return std::string(emscripten_run_script_string(script.c_str()));
    };
    const std::string name = param("scene", "break");
    demo.shotAt = std::atof(param("shot", "-1").c_str());
    // WebGPU where the browser has it (an adapter) and can wait for it
    // (JSPI: demo-nojspi.js, for the browsers without, never waits), else
    // WebGL2 and the CPU.
    // Not in Firefox on Linux (?webgpu=1: anyway): its WebGPU canvas flashes
    // black now and then (the frame shared with the compositor as a dma-buf
    // shown before it is drawn; docs/PLAN.md).
    const bool hasWebGpu = EM_ASM_INT({ return navigator.gpu ? 1 : 0; });
    // (Whether this is the build with JSPI: the page says which it loaded.)
    const bool canWait = EM_ASM_INT({ return window.mobiusJspi ? 1 : 0; });
    const bool flickers = param("webgpu", "0") != "1" &&
                          EM_ASM_INT({ return /Firefox/.test(navigator.userAgent) && /Linux/.test(navigator.userAgent) ? 1 : 0; });
    loading("finding the GPU");
    if (!hasWebGpu || !canWait || flickers || !openGpu())
    {
        if (!openGl())
        {
            loading("");
            say("This browser has neither WebGPU nor WebGL2");
            return 1;
        }
        demo.onGl = true;
        // Why, for the page's status bar.
        const char *why = !hasWebGpu ? "no WebGPU here"
                          : !canWait ? "no JSPI here (WebGPU cannot be waited for)"
                          : flickers ? "Firefox's WebGPU flickers on Linux"
                                     : "no WebGPU adapter here";
        EM_ASM({ window.mobiusNoGpu = UTF8ToString($0); }, why);
        say(std::string(why) + ": the physics on the CPU, drawn with WebGL2");
    }
    demo.pool = std::make_unique<ThreadPool>();
    loading("compiling the shaders");
    if (demo.onGl ? !demo.view.initGl() : !demo.view.init(demo.device, demo.format))
    {
        loading("");
        say("The view could not start here");
        return 1;
    }
    // ?physics=cpu or gpu: there; else chosen for each scene.
    const std::string physics = param("physics", "");
    if (!loadScene(name, physics == "cpu" ? 0 : physics == "gpu" ? 1 : -1))
        return 1;
    // ?solid=1: the bodies always drawn solid; 0: never (else by zoom).
    demo.view.solid = param("solid", "") == "1" ? 1 : param("solid", "") == "0" ? 0 : -1;
    if (demo.shotAt >= 0.0)
    {
        demo.view.setAngles(static_cast<float>(std::atof(param("turn", "0").c_str())),
                            static_cast<float>(std::atof(param("tilt", "0.6").c_str())));
        demo.view.debug = param("debug", "0") == "1";
        // close=ZOOM: zoomed in on the first body's middle (--view-save --close).
        const float close = static_cast<float>(std::atof(param("close", "0").c_str()));
        if (close > 0.0f && !demo.made.bodies.empty())
        {
            glm::vec3 middle(0.0f);
            for (int i : demo.made.bodies[0].particles)
                middle += demo.scene->space->position(demo.world->particles()[i].at);
            demo.view.focus(middle / static_cast<float>(demo.made.bodies[0].particles.size()), close);
        }
    }
    emscripten_request_animation_frame_loop(frame, nullptr);
    EM_ASM({ window.mobiusReady = true; });
    return 0;
}
