/* Equality test for frame rows (no ordering, unlike memcmp).
 *
 * The presenter's dirty-row diff compares every row of the frame against a
 * shadow copy each vsync; on the A1222 glibc's e500 memcmp was a quarter of
 * the emulation thread during AmiKit's boot. Rows are 4-byte aligned, and
 * equality needs no byte-order work, so XOR 32-bit words in blocks of 8
 * with a cache-line touch ahead.
 */
#ifndef OD_UNIX_ROWS_EQUAL_H
#define OD_UNIX_ROWS_EQUAL_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* rows are byte buffers filled by memcpy: read them through a may_alias type */
typedef uint32_t __attribute__((may_alias)) unix_row_word;

static inline bool unix_rows_equal(const void *a, const void *b, size_t len)
{
    if ((((uintptr_t)a | (uintptr_t)b) & 3) != 0) {
        return memcmp(a, b, len) == 0;
    }
    const unix_row_word *p = (const unix_row_word *)a;
    const unix_row_word *q = (const unix_row_word *)b;
    size_t n = len / 4;
    while (n >= 8) {
#if defined(__powerpc__)
        __asm__ __volatile__("dcbt 0,%0" :: "r"(p + 16));
        __asm__ __volatile__("dcbt 0,%0" :: "r"(q + 16));
#elif defined(__GNUC__)
        __builtin_prefetch(p + 16);
        __builtin_prefetch(q + 16);
#endif
        uint32_t d = (p[0] ^ q[0]) | (p[1] ^ q[1]) | (p[2] ^ q[2]) | (p[3] ^ q[3]) |
            (p[4] ^ q[4]) | (p[5] ^ q[5]) | (p[6] ^ q[6]) | (p[7] ^ q[7]);
        if (d) {
            return false;
        }
        p += 8;
        q += 8;
        n -= 8;
    }
    while (n--) {
        if (*p++ != *q++) {
            return false;
        }
    }
    return memcmp(p, q, len & 3) == 0;
}

#endif
