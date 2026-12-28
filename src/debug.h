// debug.h - Debug output functions for SAMSON TTS engine

#ifndef SAMSON_DEBUG_H
#define SAMSON_DEBUG_H

#include <stddef.h>
#include <stdint.h>

void SAMSON_debug_print_phonemes(const uint8_t* phonemeindex, const uint8_t* phonemeLength, const uint8_t* stress);
void SAMSON_debug_print_output(
    const uint8_t* flag,
    const uint8_t* f1,
    const uint8_t* f2,
    const uint8_t* f3,
    const uint8_t* a1,
    const uint8_t* a2,
    const uint8_t* a3,
    const uint8_t* p);

// rulesLength: size of rulesArray in bytes, used to bound the read
void SAMSON_debug_print_rule(const uint8_t* rulesArray, size_t rulesLength, int32_t offset);

#endif
