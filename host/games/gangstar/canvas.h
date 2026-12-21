#ifndef GANGSTAR_CANVAS_H
#define GANGSTAR_CANVAS_H

#include <stdint.h>

#define CHARCOAL 0x161914u
#define CHAR_DEEP 0x0b0e0au
#define OLIVE 0x4f6328u
#define MOSS 0x6a9936u
#define LIME 0x93b85au
#define GOLD 0xf2c43au
#define AMBER 0xc98a1fu
#define BONE 0xeef0e4u
#define SAGE 0xc3c9b0u

enum { FONT_TEXT, FONT_BOLD, FONT_DISPLAY };

typedef struct {
    int w, h;
    uint8_t *px;
} Canvas;

void cv_blend(uint8_t *d, uint32_t rgb, float a);
int cv_new(Canvas *c, int w, int h);
void cv_free(Canvas *c);
void cv_fill(Canvas *c, int x0, int y0, int x1, int y1, uint32_t rgb, float a);
void cv_outline(Canvas *c, int x0, int y0, int x1, int y1, int t, uint32_t rgb, float a);
int cv_text_w(const char *s, int n, float em, int font);
void cv_text(Canvas *c, int tx, int top, const char *s, int n, float em, int font, uint32_t rgb, float a);
void cv_text_mid(Canvas *c, int tx, int mid, const char *s, float em, int font, uint32_t rgb, float a);
uint32_t cv_mix(uint32_t a, uint32_t b, float t);

#endif
