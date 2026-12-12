/* Per-process SDL3 offscreen presentation adapter for the native muOS fbdev ABI.
 * Native EGL/GLES still render the game. Only presentation is copied to fb0.
 * Selected explicitly by SDL_EGL_LIBRARY; never installed as a system driver. */
#define _GNU_SOURCE
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

static void *native_egl;
static pthread_once_t once = PTHREAD_ONCE_INIT;
static void load_native(void) {
    native_egl = dlopen("/usr/lib/libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!native_egl) native_egl = dlopen("/usr/lib/libEGL.so", RTLD_NOW | RTLD_LOCAL);
    if (!native_egl) fprintf(stderr, "[Tater fbdev] Native EGL unavailable: %s\n", dlerror());
}
static void *native(const char *name) {
    pthread_once(&once, load_native);
    return native_egl ? dlsym(native_egl, name) : NULL;
}

#define FORWARD(ret, name, params, args) \
    EGLAPI ret EGLAPIENTRY name params { \
        typedef ret (*Fn) params; Fn fn = (Fn)native(#name); \
        return fn ? fn args : (ret)0; \
    }
FORWARD(EGLDisplay, eglGetDisplay, (EGLNativeDisplayType d), (d))
FORWARD(EGLBoolean, eglInitialize, (EGLDisplay d, EGLint *a, EGLint *b), (d,a,b))
FORWARD(EGLBoolean, eglTerminate, (EGLDisplay d), (d))
FORWARD(EGLint, eglGetError, (void), ())
FORWARD(const char *, eglQueryString, (EGLDisplay d, EGLint n), (d,n))
FORWARD(EGLBoolean, eglChooseConfig, (EGLDisplay d, const EGLint *a, EGLConfig *c, EGLint s, EGLint *n), (d,a,c,s,n))
FORWARD(EGLBoolean, eglGetConfigAttrib, (EGLDisplay d, EGLConfig c, EGLint a, EGLint *v), (d,c,a,v))
FORWARD(EGLContext, eglCreateContext, (EGLDisplay d, EGLConfig c, EGLContext s, const EGLint *a), (d,c,s,a))
FORWARD(EGLBoolean, eglDestroyContext, (EGLDisplay d, EGLContext c), (d,c))
FORWARD(EGLSurface, eglCreatePbufferSurface, (EGLDisplay d, EGLConfig c, const EGLint *a), (d,c,a))
FORWARD(EGLSurface, eglCreateWindowSurface, (EGLDisplay d, EGLConfig c, EGLNativeWindowType w, const EGLint *a), (d,c,w,a))
FORWARD(EGLBoolean, eglDestroySurface, (EGLDisplay d, EGLSurface s), (d,s))
FORWARD(EGLBoolean, eglMakeCurrent, (EGLDisplay d, EGLSurface a, EGLSurface b, EGLContext c), (d,a,b,c))
FORWARD(EGLBoolean, eglSwapInterval, (EGLDisplay d, EGLint n), (d,n))
FORWARD(EGLBoolean, eglBindAPI, (EGLenum a), (a))
FORWARD(EGLBoolean, eglWaitNative, (EGLint n), (n))
FORWARD(EGLBoolean, eglWaitGL, (void), ())
FORWARD(EGLBoolean, eglQuerySurface, (EGLDisplay d, EGLSurface s, EGLint a, EGLint *v), (d,s,a,v))

/* SDL3's offscreen backend enumerates EGL devices. This adapter exposes the
 * single native fbdev display through that interface, without replacing Mali. */
static EGLBoolean query_devices(EGLint maximum, EGLDeviceEXT *devices, EGLint *count) {
    if (!count || maximum < 0) return EGL_FALSE;
    *count = 1;
    if (maximum && devices) devices[0] = (EGLDeviceEXT)(uintptr_t)1;
    return EGL_TRUE;
}
static EGLDisplay platform_display(EGLenum platform, void *display, const EGLint *attributes) {
    if (platform == EGL_PLATFORM_DEVICE_EXT && display == (void *)(uintptr_t)1)
        return eglGetDisplay(EGL_DEFAULT_DISPLAY);
    PFNEGLGETPLATFORMDISPLAYEXTPROC fn = (PFNEGLGETPLATFORMDISPLAYEXTPROC)native("eglGetPlatformDisplayEXT");
    return fn ? fn(platform, display, attributes) : EGL_NO_DISPLAY;
}

static int fb = -1;
static uint8_t *mapping, *pixels;
static size_t mapped_bytes, pixel_bytes;
static struct fb_fix_screeninfo fixed;
static struct fb_var_screeninfo variable;
static int announced;
static void present(EGLDisplay display, EGLSurface surface) {
    EGLint width = 0, height = 0;
    if (!eglQuerySurface(display, surface, EGL_WIDTH, &width)
            || !eglQuerySurface(display, surface, EGL_HEIGHT, &height)
            || width <= 0 || height <= 0 || width > 1920 || height > 1080) return;
    if (!mapping) {
        fb = open("/dev/fb0", O_RDWR | O_CLOEXEC);
        if (fb < 0 || ioctl(fb, FBIOGET_FSCREENINFO, &fixed) < 0
                || ioctl(fb, FBIOGET_VSCREENINFO, &variable) < 0
                || variable.bits_per_pixel != 32) goto failed;
        mapped_bytes = fixed.smem_len;
        mapping = mmap(NULL, mapped_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fb, 0);
        if (mapping == MAP_FAILED) { mapping = NULL; goto failed; }
    }
    if (ioctl(fb, FBIOGET_VSCREENINFO, &variable) < 0) return;
    const size_t required = (size_t)width * height * 4;
    if (required > pixel_bytes) {
        void *next = realloc(pixels, required);
        if (!next) return;
        pixels = next; pixel_bytes = required;
    }
    GLint alignment, row_length, skip_rows, skip_pixels, pack_buffer, read_framebuffer;
    glGetIntegerv(GL_PACK_ALIGNMENT, &alignment);
    glGetIntegerv(GL_PACK_ROW_LENGTH, &row_length);
    glGetIntegerv(GL_PACK_SKIP_ROWS, &skip_rows);
    glGetIntegerv(GL_PACK_SKIP_PIXELS, &skip_pixels);
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack_buffer);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_framebuffer);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    glPixelStorei(GL_PACK_SKIP_ROWS, 0);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glPixelStorei(GL_PACK_ALIGNMENT, alignment);
    glPixelStorei(GL_PACK_ROW_LENGTH, row_length);
    glPixelStorei(GL_PACK_SKIP_ROWS, skip_rows);
    glPixelStorei(GL_PACK_SKIP_PIXELS, skip_pixels);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pack_buffer);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read_framebuffer);
    const size_t offset = (size_t)variable.yoffset * fixed.line_length + variable.xoffset * 4;
    if (offset + (size_t)variable.yres * fixed.line_length > mapped_bytes) return;
    for (uint32_t y = 0; y < variable.yres; ++y) {
        const uint8_t *row = pixels + (size_t)(height - 1 - y * height / variable.yres) * width * 4;
        uint32_t *output = (uint32_t *)(mapping + offset + (size_t)y * fixed.line_length);
        for (uint32_t x = 0; x < variable.xres; ++x) {
            const uint8_t *p = row + (size_t)(x * width / variable.xres) * 4;
            output[x] = ((uint32_t)p[0] << variable.red.offset)
                      | ((uint32_t)p[1] << variable.green.offset)
                      | ((uint32_t)p[2] << variable.blue.offset)
                      | (variable.transp.length ? (255u << variable.transp.offset) : 0);
        }
    }
    if (!announced++) fprintf(stderr, "[Tater fbdev] Native GLES presentation %dx%d -> %ux%u\n", width, height, variable.xres, variable.yres);
    return;
failed:
    if (fb >= 0) close(fb);
    fb = -1;
}

EGLAPI EGLBoolean EGLAPIENTRY eglSwapBuffers(EGLDisplay display, EGLSurface surface) {
    present(display, surface);
    PFNEGLSWAPBUFFERSPROC fn = (PFNEGLSWAPBUFFERSPROC)native("eglSwapBuffers");
    return fn ? fn(display, surface) : EGL_FALSE;
}

EGLAPI __eglMustCastToProperFunctionPointerType EGLAPIENTRY eglGetProcAddress(const char *name) {
    if (!strcmp(name, "eglQueryDevicesEXT")) return (__eglMustCastToProperFunctionPointerType)query_devices;
    if (!strcmp(name, "eglGetPlatformDisplayEXT")) return (__eglMustCastToProperFunctionPointerType)platform_display;
    if (!strcmp(name, "eglSwapBuffers")) return (__eglMustCastToProperFunctionPointerType)eglSwapBuffers;
    PFNEGLGETPROCADDRESSPROC fn = (PFNEGLGETPROCADDRESSPROC)native("eglGetProcAddress");
    return fn ? fn(name) : NULL;
}
