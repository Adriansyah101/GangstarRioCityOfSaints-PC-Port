#ifndef GANGSTAR_SWF_H
#define GANGSTAR_SWF_H

#include <stddef.h>
#include <stdint.h>

enum {
    SWF_END = 0,
    SWF_SHOW_FRAME = 1,
    SWF_DO_ACTION = 12,
    SWF_EDIT_TEXT = 37,
    SWF_PLACE2 = 26,
    SWF_REMOVE2 = 28,
    SWF_SPRITE = 39,
    SWF_EXPORT = 56,
    SWF_PLACE3 = 70
};

typedef struct { uint8_t *p; size_t n, cap; int bad; } SwfBuf;

typedef struct { int code; const uint8_t *body; size_t len, total; } SwfTag;

typedef struct {
    int has_scale, has_rot;
    int32_t sx, sy, r0, r1, tx, ty;
} SwfMatrix;

typedef struct {
    int code, flags, depth, cid;
    const char *name;
    size_t name_len;
    int has_matrix;
    SwfMatrix m;
    size_t matrix_at, matrix_end;
} SwfPlace;

void swf_put(SwfBuf *b, const void *s, size_t n);
void swf_put8(SwfBuf *b, unsigned v);
void swf_put16(SwfBuf *b, unsigned v);
void swf_put32(SwfBuf *b, uint32_t v);
void swf_put_str(SwfBuf *b, const char *s);
void swf_tag_head(SwfBuf *b, int code, size_t len);
void swf_tag_copy(SwfBuf *b, const SwfTag *t);

int swf_tag_at(const uint8_t *p, size_t n, SwfTag *t);
size_t swf_body_start(const uint8_t *file, size_t n);
int swf_export_cid(const uint8_t *file, size_t n, const char *name);
int swf_max_cid(const uint8_t *file, size_t n);
int swf_place_read(const SwfTag *t, SwfPlace *o);
void swf_matrix_put(SwfBuf *b, const SwfMatrix *m);
void swf_place_write(SwfBuf *b, const SwfTag *t, const SwfPlace *pl, const SwfMatrix *m);
void swf_place_new(SwfBuf *b, int depth, int cid, const char *name, const SwfMatrix *m);
int swf_place_named(const SwfPlace *pl, const char *name);
int swf_find_def(const uint8_t *file, size_t n, int cid, SwfTag *out);
int swf_first_child(const SwfTag *sprite);
int swf_edittext_color(const SwfTag *src, uint32_t *rgb);
int swf_edittext_clone(SwfBuf *b, const SwfTag *src, int cid, int width_px, int height_px);

enum {
    AS_END = 0x00,
    AS_SUBTRACT = 0x0b,
    AS_MULTIPLY = 0x0c,
    AS_DIVIDE = 0x0d,
    AS_NOT = 0x12,
    AS_POP = 0x17,
    AS_GET_VARIABLE = 0x1c,
    AS_CALL_FUNCTION = 0x3d,
    AS_INIT_ARRAY = 0x42,
    AS_EQUALS2 = 0x49,
    AS_GET_MEMBER = 0x4e,
    AS_SET_MEMBER = 0x4f,
    AS_CALL_METHOD = 0x52,
    AS_STORE_REGISTER = 0x87,
    AS_IF = 0x9d
};

void as_push(SwfBuf *b, const char *fmt, ...);
void as_op(SwfBuf *b, int code);
void as_store_register(SwfBuf *b, int reg);
size_t as_if(SwfBuf *b);
void as_land(SwfBuf *b, size_t at);
void as_function(SwfBuf *b, const SwfBuf *body);

#endif
