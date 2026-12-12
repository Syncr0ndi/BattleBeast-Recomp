#pragma once
#include <stdint.h>
/* Read a PNG file (8-bit greyscale, RGB, RGBA, grey+alpha or palette; not interlaced) as ARGB8888.
 * Returns a malloc'd w*h array, or NULL. Path is UTF-8. */
uint32_t *png_read_argb(const char *path, int *w, int *h);
