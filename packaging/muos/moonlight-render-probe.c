/* Diagnostic only: exercise the pinned Moonlight SDL renderer without a PC. */
#define HAVE_SDL 1
#include "sdl.c"
int sdlinput_handle_event(SDL_Window *w, SDL_Event *e) { (void)w; (void)e; return 0; }
int main(void) {
    sdl_init(640, 480, true);
    SDL_RendererInfo info;
    if (SDL_GetRendererInfo(renderer, &info) != 0) return 2;
    printf("Moonlight renderer: %s / %s\n", SDL_GetCurrentVideoDriver(), info.name);
    fflush(stdout);
    for (int i=0; i<90; ++i) {
        SDL_SetRenderDrawColor(renderer, i<30 ? 255 : 0, i>=30 && i<60 ? 255 : 0, i>=60 ? 255 : 0, 255);
        SDL_RenderClear(renderer);
        SDL_RenderPresent(renderer);
        SDL_Delay(25);
    }
    SDL_DestroyTexture(bmp);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
