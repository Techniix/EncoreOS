/*
 * Plasma: a native surface (docs/native-sdk.md, section 8). An animated
 * plasma drawn by the PC's GPU with OpenGL ES 2 inside a Mac OS 9 window,
 * at the screen's real resolution, with a QuickDraw status line under it.
 * Mac OS draws the window, menus and anything over it; the GPU draws the
 * picture. Drag the window, or cover it with another one: the picture
 * stays exactly inside its area.
 *
 * SPDX-License-Identifier: MIT
 */
#include <Encore/Encore.h>
#include <Encore/Surface.h>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <wayland-egl.h>

#include <math.h>
#include <stdio.h>
#include <time.h>

enum { kW = 480, kH = 300, kStatus = 22 };

static const char *kVert =
    "attribute vec2 p; varying vec2 uv;\n"
    "void main() { uv = p * 0.5 + 0.5; gl_Position = vec4(p, 0.0, 1.0); }\n";
static const char *kFrag =
    "precision mediump float; varying vec2 uv; uniform float t;\n"
    "void main() {\n"
    "  vec2 q = uv * 6.0;\n"
    "  float v = sin(q.x + t) + sin(q.y * 1.3 + t * 1.7) +\n"
    "            sin((q.x + q.y) * 0.7 + t * 0.9) + sin(length(q - 3.0) * 1.8 - t * 2.1);\n"
    "  gl_FragColor = vec4(0.5 + 0.5 * sin(v * 3.14159 + vec3(0.0, 2.1, 4.2)), 1.0);\n"
    "}\n";

static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static GLuint shader(GLenum type, const char *src)
{
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    return s;
}

static void status(WindowPtr w, const char *text)
{
    Rect r;
    unsigned char s[128];
    SetPortWindowPort(w);
    SetRect(&r, 0, kH, kW, kH + kStatus);
    EraseRect(&r);
    MoveTo(8, kH + 15);
    s[0] = (unsigned char)snprintf((char *)s + 1, 127, "%s", text);
    DrawString(s);
}

int main(void)
{
    Rect r, area;
    WindowPtr win;
    EncoreSurface *surf;
    EGLDisplay dpy;
    EGLSurface es = EGL_NO_SURFACE;
    EGLContext ctx;
    struct wl_egl_window *ew = NULL;
    GLint ut = -1;
    int pw = 0, ph = 0, frames = 0;
    double t0 = now(), tf = t0;
    char line[96] = "Drawn by the PC's GPU (OpenGL ES 2).";

    EncoreInitToolbox();
    SetRect(&r, 0, 0, kW, kH + kStatus);
    OffsetRect(&r, 60, 70);
    win = NewCWindow(NULL, &r, "\pPlasma", true, noGrowDocProc, (WindowPtr)-1, true, 0);
    SetRect(&area, 0, 0, kW, kH);
    surf = EncoreNewSurface(win, &area);
    if (!surf) {
        status(win, "No GPU surface here: this needs EncoreOS with a 32-bit screen.");
    } else {
        static const EGLint cfg_attr[] = { EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RED_SIZE, 8,
                                           EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
                                           EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_NONE };
        static const EGLint ctx_attr[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
        static const GLfloat quad[] = { -1, -1, 1, -1, -1, 1, 1, 1 };
        EGLConfig cfg;
        EGLint n;
        GLuint prog;

        dpy = eglGetDisplay((EGLNativeDisplayType)EncoreSurfaceDisplay(surf));
        eglInitialize(dpy, NULL, NULL);
        eglBindAPI(EGL_OPENGL_ES_API);
        eglChooseConfig(dpy, cfg_attr, &cfg, 1, &n);
        ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctx_attr);
        EncoreSurfaceGetSize(surf, &pw, &ph);
        ew = wl_egl_window_create(EncoreSurfaceWlSurface(surf), pw, ph);
        es = eglCreateWindowSurface(dpy, cfg, (EGLNativeWindowType)ew, NULL);
        eglMakeCurrent(dpy, es, es, ctx);
        eglSwapInterval(dpy, 0);     /* the Mac's event loop paces us */
        prog = glCreateProgram();
        glAttachShader(prog, shader(GL_VERTEX_SHADER, kVert));
        glAttachShader(prog, shader(GL_FRAGMENT_SHADER, kFrag));
        glBindAttribLocation(prog, 0, "p");
        glLinkProgram(prog);
        glUseProgram(prog);
        ut = glGetUniformLocation(prog, "t");
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, quad);
        glEnableVertexAttribArray(0);
        status(win, line);
    }

    while (!EncoreQuitRequested()) {
        EventRecord ev;
        WindowPtr w;
        if (WaitNextEvent(everyEvent, &ev, surf ? 0 : 30, NULL)) {
            switch (ev.what) {
            case updateEvt:
                BeginUpdate(win);
                if (surf)
                    EncoreSurfaceDrawKey(surf);
                status(win, surf ? line : "No GPU surface here.");
                EndUpdate(win);
                break;
            case mouseDown:
                switch (FindWindow(ev.where, &w)) {
                case inDrag: {
                    Rect lim;
                    EncoreGetScreenBounds(&lim);
                    DragWindow(w, ev.where, &lim);
                    if (surf)
                        EncoreSurfaceUpdate(surf, NULL);   /* the window moved */
                    break;
                }
                case inGoAway:
                    if (TrackGoAway(w, ev.where))
                        return 0;
                    break;
                case inContent:
                    SelectWindow(w);
                    break;
                }
                break;
            }
        }
        if (!surf)
            continue;
        if (EncoreSurfacePoll(surf)) {
            EncoreSurfaceGetSize(surf, &pw, &ph);
            wl_egl_window_resize(ew, pw, ph, 0, 0);
        }
        glViewport(0, 0, pw, ph);
        glUniform1f(ut, (float)(now() - t0));
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        eglSwapBuffers(dpy, es);
        frames++;
        if (now() - tf >= 1.0) {
            snprintf(line, sizeof line, "Drawn by the PC's GPU (OpenGL ES 2): %d x %d pixels, %.0f frames a second.",
                     pw, ph, frames / (now() - tf));
            status(win, line);
            frames = 0;
            tf = now();
        }
    }
    return 0;
}
