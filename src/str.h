#ifndef SAMSON_STR_H
#define SAMSON_STR_H

#ifndef _MSC_VER
#ifndef _TRUNCATE
#define _TRUNCATE ((size_t)-1)
#endif

extern size_t strnlen_s(const char* str, size_t maxlen);
extern int strncat_s(char* dest, size_t destsz, const char* src, size_t count);
extern int strcat_s(char* dest, size_t destsz, const char* src);

#endif

#endif
