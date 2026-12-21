#ifndef GANGSTAR_UPDATE_H
#define GANGSTAR_UPDATE_H

#include <SDL3/SDL.h>

#define PORT_VERSION "V1.0.0"

enum { UP_OFF, UP_CHECKING, UP_NONE, UP_READY, UP_DOWNLOADING, UP_VERIFYING, UP_EXTRACTING, UP_STAGED, UP_FAILED,
       UP_CANCELLED };

enum { UPAD_UP = 1, UPAD_DOWN, UPAD_LEFT, UPAD_RIGHT };
enum { UPAD_A = 1, UPAD_B = 2 };

typedef struct {
    char tag[32], date[16], info[64], name[128], url[512], sums_url[512];
    long size;
    char *body;
} Release;

void update_start(void);
int update_poll(void);
const Release *update_release(void);
void update_progress(long *got, long *total);
const char *update_error(void);
const char *update_note(void);
void update_begin(void);
void update_cancel(void);
void update_install(void);

int upd_extract(const char *archive, const char *dir, const char *const *keep, size_t nkeep, size_t nrequired,
                char *err, size_t n);

int update_ui_tick(int pad_dir, unsigned pad_buttons);
int update_ui_event(const SDL_Event *e);

#endif
