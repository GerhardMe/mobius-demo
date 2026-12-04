#include "mobius/gpu/webgpu_device.hpp"
#include "mobius/mobius.hpp"
#include "view.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <emscripten.h>
#include <emscripten/html5.h>
#include <memory>
#include <string>
#include <webgpu/webgpu.h>

using namespace mobius;

// ---------------------------------------------------------------------------
// The demo: a scene (?scene=NAME at first, from assets/scenes; break by default)
// stepped on the GPU through the browser's WebGPU and drawn as Saddle draws
// it (View), on the page's canvas, a frame each time the browser paints.
// Drag turns the camera (left or middle button), right drag moves it, the
// wheel zooms; the page (web/ui.js) has the rest: scenes (demo_load), the
// physics on the GPU or the CPU (demo_physics), pause and the mesh
// (demo_toggle), and their keys.
//
// Setting up waits for the browser (the adapter, the device, the
// pipelines: JSPI hands it its turn meanwhile); a frame never waits (the
// breaks are read when they are back: GpuPhysics::waitForBreaks off).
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
    // Dragging: the button held and where the mouse was.
    int button = -1;
    double lastX = 0.0, lastY = 0.0;
    // What the page shows: frames and their time since it last said.
    int frames = 0;
    double since = 0.0, stepMs = 0.0;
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

// What the demo is doing while it starts or loads a scene, on the page's
// loading bar ("" hides it).
void loading(const std::string &what)
{
    EM_ASM({ if (window.mobiusLoading) window.mobiusLoading(UTF8ToString($0)); }, what.c_str());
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
    if (!demo.paused)
    {
        demo.world->step(1.0f / 60.0f);
        demo.stepped++;
    }
    demo.stepMs += emscripten_get_now() - started;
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

// A scene loaded (assets/scenes/NAME.json): its world, its physics on the
// GPU (where there is one; on it if onGpu), the view on its surface; the
// page told what it holds. Waits for the GPU (the physics' pipelines): from
// main or a JSPI export only.
bool loadScene(const std::string &name, bool onGpu)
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
    demo.world.reset();
    demo.gpu.reset();
    demo.scene = std::move(scene);
    demo.name = name;
    demo.world = std::make_unique<ParticleWorld>(*demo.scene->space);
    demo.world->pool = demo.pool.get();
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
        if (onGpu)
            demo.world->gpu = demo.gpu.get();
    }
    loading("placing the bodies");
    demo.made = demo.scene->populate(*demo.world);
    demo.view.setSurface(demo.scene->surface, demo.scene->laid);
    demo.frames = 0;
    demo.stepMs = 0.0;
    EM_ASM({ if (window.mobiusScene) window.mobiusScene(UTF8ToString($0), $1, $2, UTF8ToString($3)); }, name.c_str(),
           static_cast<int>(demo.made.bodies.size()), static_cast<int>(demo.world->particles().size()),
           demo.scene->surfaceFile.c_str());
    return true;
}

bool mouseDown(int, const EmscriptenMouseEvent *e, void *)
{
    demo.button = e->button;
    demo.lastX = e->clientX;
    demo.lastY = e->clientY;
    return true;
}

bool mouseUp(int, const EmscriptenMouseEvent *, void *)
{
    demo.button = -1;
    return false;
}

bool mouseMove(int, const EmscriptenMouseEvent *e, void *)
{
    if (demo.button < 0)
        return false;
    const double ratio = emscripten_get_device_pixel_ratio();
    const float dx = static_cast<float>((e->clientX - demo.lastX) * ratio);
    const float dy = static_cast<float>((e->clientY - demo.lastY) * ratio);
    demo.lastX = e->clientX;
    demo.lastY = e->clientY;
    if (demo.button == 2)
        demo.view.pan(dx, dy);
    else
        demo.view.orbit(dx, dy);
    return true;
}

bool wheel(int, const EmscriptenWheelEvent *e, void *)
{
    demo.view.zoomBy(e->deltaY < 0 ? 1.0f : -1.0f);
    return true;
}
} // namespace

// ---------------------------------------------------------------------------
// demo_physics — the physics on the GPU (1) or the CPU (0), switched while
// running; called from the page (a JSPI export: going to the CPU waits for
// the GPU's world to come back). Returns where it is now.
// ---------------------------------------------------------------------------
extern "C" EMSCRIPTEN_KEEPALIVE int demo_physics(int onGpu)
{
    if (!demo.world || demo.switching || demo.onGl)
        return demo.world && demo.world->gpu ? 1 : 0;
    demo.switching = true;
    demo.world->setGpu(onGpu ? demo.gpu.get() : nullptr);
    demo.switching = false;
    demo.frames = 0;
    demo.stepMs = 0.0;
    return demo.world->gpu ? 1 : 0;
}

// ---------------------------------------------------------------------------
// demo_load — a scene loaded by name (a JSPI export: it waits for the GPU),
// the physics where it was. 1 if it loaded.
// ---------------------------------------------------------------------------
extern "C" EMSCRIPTEN_KEEPALIVE int demo_load(const char *name)
{
    if (demo.switching)
        return 0;
    demo.switching = true;
    const bool onGpu = demo.world && demo.world->gpu;
    const bool ok = loadScene(name, onGpu);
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
    const bool canWait = EM_ASM_INT({ return typeof WebAssembly.Suspending == 'function' ? 1 : 0; });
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
    if (!loadScene(name, param("physics", "gpu") != "cpu"))
        return 1;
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
    emscripten_set_mousedown_callback("#canvas", nullptr, true, mouseDown);
    emscripten_set_mouseup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, mouseUp);
    emscripten_set_mousemove_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, mouseMove);
    emscripten_set_wheel_callback("#canvas", nullptr, true, wheel);
    emscripten_request_animation_frame_loop(frame, nullptr);
    EM_ASM({ window.mobiusReady = true; });
    return 0;
}
