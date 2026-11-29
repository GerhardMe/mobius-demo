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
// The demo: a scene (?scene=NAME, from Mobius's assets; break by default)
// stepped on the GPU through the browser's WebGPU and drawn as Saddle draws
// it (View), on the page's canvas, a frame each time the browser paints.
// Drag turns the camera (left or middle button), right drag moves it, the
// wheel zooms; G the mesh's edges, R the camera back, Space pause; P (or
// the page's button) the physics on the GPU or the CPU (?physics=cpu to
// start there).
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
    Scene scene;
    std::unique_ptr<ThreadPool> pool;
    std::unique_ptr<ParticleWorld> world;
    GpuPhysics gpu;
    Scene::Made made;
    View view;
    bool paused = false;
    // No WebGPU here: drawn on WebGL2, the physics on the CPU.
    bool onGl = false;
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE gl = 0;
    // Switching the physics between the GPU and the CPU (frames neither
    // step nor draw meanwhile: the GPU's world is being fetched).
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

// A frame: a step (unless paused), then the picture.
bool frame(double now, void *)
{
    if (demo.shotTaken)
        return false;
    if (demo.switching)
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
        demo.view.drawGl(demo.width, demo.height, *demo.world, *demo.scene.space, demo.made);
    else
        wgpuSurfaceGetCurrentTexture(demo.surface, &texture);
    if (texture.texture)
    {
        WGPUTextureView target = wgpuTextureCreateView(texture.texture, nullptr);
        demo.view.draw(target, demo.width, demo.height, demo.gpu, *demo.world, *demo.scene.space, demo.made);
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
        char line[160];
        if (demo.world->gpu)
            snprintf(line, sizeof line, "physics on the GPU: %.0f frames a second, the CPU's part of a step %.2f ms; the GPU's %.2f ms%s",
                     demo.frames * 1000.0 / (now - demo.since), demo.stepMs / std::max(1, demo.frames),
                     demo.gpu.timed ? demo.gpu.gpuMs / demo.gpu.timed : 0.0, demo.paused ? " (paused)" : "");
        else
            snprintf(line, sizeof line, "physics on the CPU%s: %.0f frames a second, a step %.2f ms%s",
                     demo.onGl ? " (no WebGPU here: drawn with WebGL2)" : "",
                     demo.frames * 1000.0 / (now - demo.since), demo.stepMs / std::max(1, demo.frames),
                     demo.paused ? " (paused)" : "");
        EM_ASM({ if (window.mobiusStatus) window.mobiusStatus(UTF8ToString($0)); }, line);
        demo.frames = 0;
        demo.stepMs = 0.0;
        demo.since = now;
        demo.gpu.gpuMs = 0.0;
        demo.gpu.timed = 0;
    }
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
    return true;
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

bool key(int, const EmscriptenKeyboardEvent *e, void *)
{
    if (!std::strcmp(e->code, "KeyG"))
        demo.view.debug = !demo.view.debug;
    else if (!std::strcmp(e->code, "KeyR"))
        demo.view.reset();
    else if (!std::strcmp(e->code, "Space"))
        demo.paused = !demo.paused;
    else
        return false;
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
    demo.world->setGpu(onGpu ? &demo.gpu : nullptr);
    demo.switching = false;
    demo.frames = 0;
    demo.stepMs = 0.0;
    return demo.world->gpu ? 1 : 0;
}

int main()
{
    auto param = [](const char *key, const char *fallback) {
        const std::string script = "new URLSearchParams(location.search).get('" + std::string(key) + "') || '" + fallback + "'";
        return std::string(emscripten_run_script_string(script.c_str()));
    };
    const std::string name = param("scene", "break");
    demo.shotAt = std::atof(param("shot", "-1").c_str());
    const std::string scenePath = "assets/scenes/" + name + ".json";
    // WebGPU where the browser has it (an adapter), else WebGL2 and the CPU.
    const bool hasWebGpu = EM_ASM_INT({ return navigator.gpu ? 1 : 0; });
    if (!hasWebGpu || !openGpu())
    {
        if (!openGl())
        {
            say("This browser has neither WebGPU nor WebGL2");
            return 1;
        }
        demo.onGl = true;
        EM_ASM({ window.mobiusNoGpu = true; });
        say("No WebGPU here: the physics on the CPU, drawn with WebGL2");
    }
    if (!demo.scene.load(scenePath, "assets/surfaces"))
    {
        say("Could not load " + scenePath);
        return 1;
    }
    demo.pool = std::make_unique<ThreadPool>();
    demo.world = std::make_unique<ParticleWorld>(*demo.scene.space);
    demo.world->pool = demo.pool.get();
    if (!demo.onGl)
    {
        auto device = std::make_unique<WebGpuDevice>(demo.instance, demo.device);
        if (!device->init() || !demo.gpu.start(std::move(device), *demo.scene.space))
        {
            say("The physics could not start on this GPU");
            return 1;
        }
        demo.gpu.waitForBreaks = false;
        if (param("physics", "gpu") != "cpu")
            demo.world->gpu = &demo.gpu;
    }
    demo.made = demo.scene.populate(*demo.world);
    if (demo.onGl ? !demo.view.initGl() : !demo.view.init(demo.device, demo.format))
    {
        say("The view could not start here");
        return 1;
    }
    demo.view.setSurface(demo.scene.surface);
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
                middle += demo.scene.space->position(demo.world->particles()[i].at);
            demo.view.focus(middle / static_cast<float>(demo.made.bodies[0].particles.size()), close);
        }
    }
    say(name + ": " + std::to_string(demo.made.bodies.size()) + " bodies, " +
        std::to_string(demo.world->particles().size()) + " particles on " + demo.scene.surfaceFile);

    emscripten_set_mousedown_callback("#canvas", nullptr, true, mouseDown);
    emscripten_set_mouseup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, mouseUp);
    emscripten_set_mousemove_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, mouseMove);
    emscripten_set_wheel_callback("#canvas", nullptr, true, wheel);
    emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, key);
    emscripten_request_animation_frame_loop(frame, nullptr);
    EM_ASM({ window.mobiusReady = true; if (window.mobiusShowPhysics) window.mobiusShowPhysics(); });
    return 0;
}
