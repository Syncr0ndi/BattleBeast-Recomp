#pragma once
#include <stddef.h>
#include <stdint.h>
/* Small LZ77 block codec (LZ4-style tokens): fast to decode, used for the HD art pack. */
size_t lz_bound(size_t n);                                         /* worst-case compressed size */
size_t lz_compress(const uint8_t *in, size_t n, uint8_t *out);     /* returns compressed size */
int lz_decompress(const uint8_t *in, size_t n, uint8_t *out, size_t out_n);   /* 1 = ok, exactly out_n bytes */
