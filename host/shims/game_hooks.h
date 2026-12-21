#ifndef RT_GAME_HOOKS_H
#define RT_GAME_HOOKS_H

#include <SDL3/SDL.h>

void game_input_event(const SDL_Event *e);
void game_input_script(const char *spec);
void game_input_keys(const char *spec);
void game_frame_tick(void);
const char *game_settings_template(void);
void game_settings_apply(void);
void game_bundle_redirect(char *path, size_t n);
void game_overlay(int w, int h);
void game_update_preview(const char *notes);

#endif
