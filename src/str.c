#include <stdint.h>
#include <stddef.h>
#include "str.h"

#ifndef _MSC_VER
#ifndef _TRUNCATE
#define _TRUNCATE ((size_t)-1)
#endif

size_t strnlen_s(const char* str, size_t maxlen)
{
    size_t len = 0;
    while (len < maxlen && str[len] != '\0') {
        len++;
    }
    return len;
}

int strncat_s(char* dest, size_t destsz, const char* src, size_t count)
{
    if (!dest || !src || destsz == 0) {
        return -1; // Invalid parameters
    }

    size_t dest_len = strnlen_s(dest, destsz);
    if (dest_len >= destsz) {
        return -1; // Destination buffer is already full
    }

    size_t i;
    for (i = 0; i < count && src[i] != '\0' && (dest_len + i) < (destsz - 1); i++) {
        dest[dest_len + i] = src[i];
    }

    dest[dest_len + i] = '\0'; // Null-terminate the result
    return 0;
}

int strcat_s(char* dest, size_t destsz, const char* src)
{
    if (!dest || !src || destsz == 0) {
        return -1; // Invalid parameters
    }

    size_t dest_len = strnlen_s(dest, destsz);
    if (dest_len >= destsz) {
        return -1; // Destination buffer is already full
    }

    size_t i;
    for (i = 0; src[i] != '\0' && (dest_len + i) < (destsz - 1); i++) {
        dest[dest_len + i] = src[i];
    }

    dest[dest_len + i] = '\0'; // Null-terminate the result
    return 0;
}
#endif
