// reciter.h - Text-to-phoneme conversion API for SAMSON TTS engine

#ifndef SAMSON_RECITER_H
#define SAMSON_RECITER_H

#include <stddef.h>

// Reciter Constants

// ASCII code for space character (32 in original code)
#define CHAR_SPACE 32

// Mask applied to characters >= 112 (95 in original code)
#define CHAR_MASK_HIGH 95

// Mask applied to characters >= 96 (79 in original code)
#define CHAR_MASK_MID 79

// Characters >= this value use high mask (112 in original code)
#define CHAR_THRESHOLD_HIGH 112

// Characters >= this value use mid mask (96 in original code)
#define CHAR_THRESHOLD_MID 96

// Marks the end of input text (27 in original code)
#define RECITER_END_MARKER 27

// Character '[' that marks start of phoneme output (155 in original code)
#define PHONEME_OUTPUT_START 155

// The phoneme output bound is the caller's out_size, checked on every write.

// Character codes used in phoneme matching rules
#define CHAR_H 72
#define CHAR_C 67
#define CHAR_S 83
#define CHAR_T 84
#define CHAR_E 69
#define CHAR_I 73
#define CHAR_Y 89
#define CHAR_N 78
#define CHAR_G 71
#define CHAR_R 82
#define CHAR_D 68
#define CHAR_L 76
#define CHAR_F 70
#define CHAR_U 85

// Character Flag Bit Masks
// These constants define the bit flags used in the charFlags[] array
// to classify characters for text-to-phoneme conversion rules.

// Used to check if high bit is set (0x80 = 128 in original code)
#define CHAR_FLAG_HIGH_BIT 0x80

// Used to mask off the high bit from a byte (0x7F = 127 in original code)
#define CHAR_FLAG_MASK 0x7F

// Indicates character is a vowel (0x40 = 64 in original code)
#define CHAR_FLAG_VOWEL 0x40

// Indicates character is an unvoiced consonant (0x20 = 32 in original code)
#define CHAR_FLAG_UNVOICED 0x20

// Indicates character is part of a diphthong (0x10 = 16 in original code)
#define CHAR_FLAG_DIPHTHONG 0x10

// Indicates character is a voiced consonant (0x08 = 8 in original code)
#define CHAR_FLAG_VOICED 0x08

// Indicates character is a consonant (0x04 = 4 in original code)
#define CHAR_FLAG_CONSONANT 0x04

// Indicates character uses ruleset2 table (0x02 = 2 in original code)
#define CHAR_FLAG_RULESET2 0x02

// Indicates character is a digit (0x01 = 1 in original code)
#define CHAR_FLAG_NUMERIC 0x01

// Starting value for ruleBase before processing (-1 so first increment makes it 0)
#define INITIAL_RULE_BASE -1

#ifdef __cplusplus
extern "C" {
#endif

// Reads one rule byte at rulesArray[ruleAddress + offset].
// rulesLength: size of rulesArray in bytes; returns 0 for an index outside it.
extern uint8_t SAMSON_reciter_get_rule(const uint8_t* rulesArray, size_t rulesLength, uint16_t ruleAddress, uint8_t offset);

// Converts input text to phonemes.
// ctx: SAMSON context. Uses ctx->input_temp (size SAMSON_MAX_TEXT) as scratch
//      space for a normalized copy of text; never touches ctx->input.
// text: Null-terminated string holding the text to convert. Read-only: this
//       buffer is never written to. At most SAMSON_MAX_TEXT bytes are read.
// out: Buffer that receives the phoneme output string.
// out_size: Size of out, in bytes.
// return: 1 on success. 0 if an error occurs (e.g. no matching rule found).
//         2 on success, but the phoneme output did not fit in out/out_size:
//         out still holds a valid, shorter phoneme string terminated by the
//         PHONEME_OUTPUT_START marker, so speech is shorter, not corrupt.
extern int SAMSON_reciter_text_to_phonemes(SAMSON_context* ctx, const uint8_t* text, uint8_t* out, size_t out_size);

#ifdef __cplusplus
};
#endif

#endif
