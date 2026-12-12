/* Stock RG40XX H renderer probe. Uses the same ARMhf SDL 1.2 ABI as dmenu. */
#define _POSIX_C_SOURCE 200809L
#include <dlfcn.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct {
    uint32_t flags;
    void *format;
    int width;
    int height;
} SurfacePrefix;

static volatile sig_atomic_t running = 1;
static void stop(int signum) { (void)signum; running = 0; }
static double now(void)
{
    struct timespec value;
    clock_gettime(CLOCK_MONOTONIC, &value);
    return value.tv_sec + value.tv_nsec / 1000000000.0;
}

int main(int argc, char **argv)
{
    if (argc != 3 || strcmp(argv[1], "--pattern") != 0)
        return 2;
    int seconds = atoi(argv[2]);
    if (seconds < 1 || seconds > 30)
        return 2;
    void *library = dlopen("/mnt/vendor/lib/libSDL-1.2.so.0.11.4", RTLD_NOW | RTLD_LOCAL);
    if (!library) { fprintf(stderr, "SDL load: %s\n", dlerror()); return 1; }
    int (*SDL_Init)(uint32_t);
    void (*SDL_Quit)(void);
    const char *(*SDL_GetError)(void);
    SurfacePrefix *(*SDL_SetVideoMode)(int,int,int,uint32_t);
    char *(*SDL_VideoDriverName)(char *,int);
    uint32_t (*SDL_MapRGB)(void *,uint8_t,uint8_t,uint8_t);
    int (*SDL_FillRect)(SurfacePrefix *,const void *,uint32_t);
    int (*SDL_Flip)(SurfacePrefix *);
    void (*SDL_PumpEvents)(void);
    void (*SDL_Delay)(uint32_t);
#define LOAD(name) do { \
    *(void **)(&name) = dlsym(library, #name); \
    if (!name) { fprintf(stderr,"Missing %s\n",#name); return 1; } \
} while (0)
    LOAD(SDL_Init); LOAD(SDL_Quit); LOAD(SDL_GetError); LOAD(SDL_SetVideoMode);
    LOAD(SDL_VideoDriverName); LOAD(SDL_MapRGB); LOAD(SDL_FillRect);
    LOAD(SDL_Flip); LOAD(SDL_PumpEvents); LOAD(SDL_Delay);
    signal(SIGTERM, stop);
    signal(SIGINT, stop);
    if (SDL_Init(0x20) != 0) { fprintf(stderr,"SDL init: %s\n",SDL_GetError()); return 1; }
    int result = 1;
    SurfacePrefix *screen = SDL_SetVideoMode(640,480,0,0);
    if (!screen) { fprintf(stderr,"SDL mode: %s\n",SDL_GetError()); goto done; }
    char driver[64] = {0};
    SDL_VideoDriverName(driver,sizeof(driver));
    printf("SDL12_RENDERER driver=%s width=%d height=%d\n",driver,screen->width,screen->height);
    fflush(stdout);
    const uint8_t colors[3][3] = {{180,30,30},{30,180,30},{30,30,180}};
    double start = now();
    unsigned frames = 0;
    while (running && now()-start < seconds) {
        unsigned index = (unsigned)(now()-start) % 3;
        uint32_t pixel = SDL_MapRGB(screen->format,colors[index][0],colors[index][1],colors[index][2]);
        if (SDL_FillRect(screen,NULL,pixel) != 0 || SDL_Flip(screen) != 0) {
            fprintf(stderr,"SDL present: %s\n",SDL_GetError()); goto done;
        }
        SDL_PumpEvents();
        ++frames;
        SDL_Delay(100);
    }
    printf("SDL12_FRAMES_PRESENTED=%u\n",frames);
    result = 0;
done:
    SDL_Quit();
    dlclose(library);
    return result;
}
