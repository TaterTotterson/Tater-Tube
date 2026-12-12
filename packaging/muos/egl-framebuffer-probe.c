/* Bounded, ROM-free test of SDL3-style EGL device selection and fbdev output. */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <stdio.h>
#include <unistd.h>

int main(void) {
    PFNEGLQUERYDEVICESEXTPROC devices = (PFNEGLQUERYDEVICESEXTPROC)eglGetProcAddress("eglQueryDevicesEXT");
    PFNEGLGETPLATFORMDISPLAYEXTPROC platform = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    EGLDeviceEXT device;
    EGLint count = 0;
    if (!devices || !platform || !devices(1, &device, &count) || !count) return 1;
    EGLDisplay display = platform(EGL_PLATFORM_DEVICE_EXT, device, NULL);
    EGLint major, minor;
    if (!eglInitialize(display, &major, &minor)) return 2;
    const EGLint attrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR,
                           EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE};
    EGLConfig config;
    if (!eglChooseConfig(display, attrs, &config, 1, &count) || !count) return 3;
    const EGLint surfaceAttrs[] = {EGL_WIDTH, 320, EGL_HEIGHT, 240, EGL_NONE};
    EGLSurface surface = eglCreatePbufferSurface(display, config, surfaceAttrs);
    const EGLint contextAttrs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    eglBindAPI(EGL_OPENGL_ES_API);
    EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttrs);
    if (!eglMakeCurrent(display, surface, surface, context)) return 4;
    printf("EGL %d.%d; %s; %s\n", major, minor, glGetString(GL_VERSION), glGetString(GL_RENDERER));
    fflush(stdout);
    glViewport(0, 0, 320, 240);
    for (int frame = 0; frame < 180; ++frame) {
        glClearColor(frame < 60 ? 1 : 0, frame >= 60 && frame < 120 ? 1 : 0, frame >= 120 ? 1 : 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        if (!eglSwapBuffers(display, surface)) return 5;
        usleep(33333);
    }
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(display, context);
    eglDestroySurface(display, surface);
    eglTerminate(display);
    return 0;
}
