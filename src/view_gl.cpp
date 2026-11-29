#include "look.hpp"
#include "view.hpp"
#include <GLES3/gl3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace mobius;
using namespace look;

// ---------------------------------------------------------------------------
// The view on WebGL2, where the browser has no WebGPU: Saddle's GlMap (its
// OpenGL 3.3 shaders, in GLSL ES 3.00), the bodies made on the CPU
// (meshBodies) as the physics runs there. The same passes as on WebGPU:
// the surface (lit per corner), in debug its edges, the frame's triangles
// (the level's edge, the bodies), into a picture SUPERSAMPLE times the
// canvas, then averaged onto it.
// ---------------------------------------------------------------------------
namespace
{
const char *SURFACE_VS = R"(#version 300 es
layout(location = 0) in vec3 pos;
layout(location = 1) in vec3 normal;
uniform mat4 uMvp;
uniform vec3 uEye, uOutside, uInside;
uniform float uAmbient;
invariant gl_Position;
out vec3 vColour;
out vec2 vWeights;
void main()
{
    gl_Position = uMvp * vec4(pos, 1.0);
    vec3 toEye = uEye - pos;
    float len = length(toEye);
    float facing = len > 0.0 ? dot(normal, toEye / len) : 0.0;
    float light = uAmbient + (1.0 - uAmbient) * abs(facing);
    vColour = min((facing >= 0.0 ? uOutside : uInside) * light, vec3(1.0));
    int k = gl_VertexID % 3;
    vWeights = k == 1 ? vec2(1.0, 0.0) : k == 2 ? vec2(0.0, 1.0) : vec2(0.0);
})";

const char *SURFACE_FS = R"(#version 300 es
precision highp float;
in vec3 vColour;
in vec2 vWeights;
out vec4 fragColor;
void main() { fragColor = vec4(vColour, 1.0); })";

const char *WIRE_FS = R"(#version 300 es
precision highp float;
in vec3 vColour;
in vec2 vWeights;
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
} // namespace

// ---------------------------------------------------------------------------
// initGl — see the header.
// ---------------------------------------------------------------------------
bool View::initGl()
{
    onGl = true;
    glSurface = program(SURFACE_VS, SURFACE_FS, "the surface");
    glWire = program(SURFACE_VS, WIRE_FS, "the mesh's edges");
    glFlat = program(FLAT_VS, FLAT_FS, "the frame's triangles");
    glPresent = program(SCREEN_VS, PRESENT_FS, "the window");
    if (!glSurface || !glWire || !glFlat || !glPresent)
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

void View::uploadSurfaceGl()
{
    glBindVertexArray(glSurfaceVao);
    glBindBuffer(GL_ARRAY_BUFFER, glSurfaceVbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(surfaceData.size() * sizeof(float)), surfaceData.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 24, reinterpret_cast<void *>(12));
    glBindVertexArray(0);
}

// ---------------------------------------------------------------------------
// drawGl — see the header.
// ---------------------------------------------------------------------------
void View::drawGl(int w, int h, const ParticleWorld &world, const ParticleSpace &space, const Scene::Made &made)
{
    sampling = SUPERSAMPLE;
    const int tw = w * sampling, th = h * sampling;
    if (tw != glTargetW || th != glTargetH || !glFbo)
    {
        glTargetW = tw;
        glTargetH = th;
        if (!glFbo)
        {
            glGenFramebuffers(1, &glFbo);
            glGenTextures(1, &glColour);
            glGenRenderbuffers(1, &glDepth);
        }
        glBindTexture(GL_TEXTURE_2D, glColour);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glBindRenderbuffer(GL_RENDERBUFFER, glDepth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, tw, th);
        glBindFramebuffer(GL_FRAMEBUFFER, glFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, glColour, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, glDepth);
    }
    cam = makeCamera(tw, th);
    float mvp[16];
    cameraMatrix(cam, glm::length(cam.eye - centre) + 1.01f * radius, tw, th, mvp);

    // The frame's triangles: the level's edge, then the bodies made here.
    std::vector<Vertex> edge;
    edgeTriangles(edge);
    meshBodies(world, space, makeLook(world, made), mesh);
    std::vector<BodyVertex> frame(edge.size() + mesh.size());
    for (size_t k = 0; k < edge.size(); k++)
        frame[k] = {edge[k].x, edge[k].y, edge[k].z, edge[k].colour};
    std::copy(mesh.begin(), mesh.end(), frame.begin() + static_cast<long>(edge.size()));

    glBindFramebuffer(GL_FRAMEBUFFER, glFbo);
    glViewport(0, 0, tw, th);
    glClearColor(BACKGROUND.r / 255.0f, BACKGROUND.g / 255.0f, BACKGROUND.b / 255.0f, 1.0f);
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
    glBindVertexArray(glSurfaceVao);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(surfaceVertices));
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    if (debug)
    {
        surfaceUniforms(glWire);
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
