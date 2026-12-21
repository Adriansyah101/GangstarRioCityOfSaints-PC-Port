#ifndef RT_SCRUB_H
#define RT_SCRUB_H

#include <stddef.h>

#define SCRUB_ROOM 256

void rt_scrub_init(void);
void rt_scrub_path(const char *path, const char *tag);
size_t rt_scrub(char *s, size_t n, size_t cap);
#ifdef _WIN32
void rt_scrub_dump(unsigned char *d, size_t n);
void rt_scrub_memory(unsigned char *d, size_t n);
#endif

#endif
