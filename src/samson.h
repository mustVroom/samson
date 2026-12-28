// samson.h - Main API header for SAMSON TTS engine
// Provides context-based text-to-speech synthesis

#ifndef SAMSON_H
#define SAMSON_H

#include <stdint.h>
#include <stdbool.h>

// SAMSON magic number constants

// Maximum input TEXT length (characters), before text-to-phoneme conversion.
#define SAMSON_MAX_TEXT 8192

// PHONEME domain size: maximum length of the phoneme string, and the size of
// the phoneme index/length/stress arrays (input, stress, phoneme_length,
// phoneme_index, and their *_output counterparts).
#define SAMSON_MAX_INPUT 32768

#define SAMSON_PHONEME_DATA_SIZE 80   // Number of phonemes (0-79)
#define SAMSON_RENDER_FRAME_SIZE 4096 // Number of rendering frames

// End of input/phoneme array marker
#define END_OF_INPUT 255
// End of phoneme output marker
#define END_MARKER 255
// Number of phonemes in the phoneme table (entries 0-80)
#define PHONEME_COUNT 81
// Frame accumulation threshold for breath insertion
#define BREATH_THRESHOLD 232
// Breath phoneme marker
#define PHONEME_BREATH 254
// Glottal stop phoneme 'Q*'
#define PHONEME_GLOTTAL_STOP 31
// Default breath length in frames
#define DEFAULT_BREATH_LENGTH 4
// Maximum phoneme index
#define MAX_PHONEME_INDEX 80
// Default speech speed
#define DEFAULT_SPEED 72
// Default speech pitch
#define DEFAULT_PITCH 64
// Default mouth shape parameter
#define DEFAULT_MOUTH 128
// Default throat shape parameter
#define DEFAULT_THROAT 128
// Plosive devoicing offset
#define PLOSIVE_DEVOICING_OFFSET 12

// Fixed length for nasal before stop consonant
#define NASAL_BEFORE_STOP_LENGTH 5
// Fixed length for stop consonant after nasal
#define STOP_AFTER_NASAL_LENGTH 6

// Array boundary for phoneme processing
#define PHONEME_ARRAY_BOUNDARY (SAMSON_MAX_INPUT - 2)
// Safe guard position in phoneme array
#define PHONEME_SAFEGUARD_POS (SAMSON_MAX_INPUT - 1)
// End of line marker in input text
#define INPUT_END_MARKER 155
// Maximum stress level
#define MAX_STRESS_LEVEL 8
// Default phoneme flags value (0x41 = CONSONANT | PLOSIVE)
#define DEFAULT_PHONEME_FLAGS 65

// Phoneme Index Constants
#define PHONEME_R 23        // 'R*' phoneme
#define PHONEME_L 24        // 'L*' phoneme
#define PHONEME_M 27        // 'M*' phoneme
#define PHONEME_N 28        // 'N*' phoneme
#define PHONEME_DX 30       // 'DX' phoneme (flap)
#define PHONEME_S 32        // 'S*' phoneme
#define PHONEME_SLASH_H 36  // '/H' phoneme
#define PHONEME_SLASH_X 37  // '/X' phoneme
#define PHONEME_Z 38        // 'Z*' phoneme
#define PHONEME_CH 42       // 'CH' phoneme
#define PHONEME_J 44        // 'J*' phoneme
#define PHONEME_UW 53       // 'UW' phoneme
#define PHONEME_D 57        // 'D*' phoneme
#define PHONEME_G 60        // 'G*' phoneme
#define PHONEME_T 69        // 'T*' phoneme
#define PHONEME_K 72        // 'K*' phoneme
#define PHONEME_KX 75       // 'KX' phoneme
#define PHONEME_UL 78       // 'UL' phoneme
#define PHONEME_UM 79       // 'UM' phoneme
#define PHONEME_UN 80       // 'UN' phoneme
#define PHONEME_WX 20       // 'WX' phoneme
#define PHONEME_YX 21       // 'YX' phoneme
#define PHONEME_AX 13       // 'AX' phoneme
#define PHONEME_RX 18       // 'RX' phoneme
#define PHONEME_LX 19       // 'LX' phoneme
#define PHONEME_GX 63       // 'GX' phoneme
#define PHONEME_UX 16       // 'UX' phoneme

// Phoneme Flag Bit Masks
// flags[] array bit masks
#define PHONEME_FLAG_VOWEL          0x80  // bit 7: Vowel or ER sound
#define PHONEME_FLAG_CONSONANT      0x40  // bit 6: Consonant
#define PHONEME_FLAG_DIPHTHONG_YX   0x20  // bit 5: Diphthong ending in IY
#define PHONEME_FLAG_DIPHTHONG      0x10  // bit 4: Diphthong
#define PHONEME_FLAG_NASAL          0x08  // bit 3: Nasal consonant
#define PHONEME_FLAG_VOICED         0x04  // bit 2: Voiced consonant
#define PHONEME_FLAG_STOP_CONSONANT 0x02  // bit 1: Stop consonant
#define PHONEME_FLAG_PLOSIVE        0x01  // bit 0: Plosive

// flags2[] array bit masks
#define PHONEME_FLAG2_PUNCTUATION   0x01  // bit 0: Punctuation
#define PHONEME_FLAG2_ALVEOLAR      0x04  // bit 2: Alveolar consonant
#define PHONEME_FLAG2_NASAL2        0x08  // bit 3: Nasal
#define PHONEME_FLAG2_DIPHTHONG2    0x10  // bit 4: Diphthong
#define PHONEME_FLAG2_FRICATIVE     0x20  // bit 5: Fricative

#ifdef __cplusplus
extern "C" {
#endif

// SAMSONContext - Encapsulates all SAMSON TTS engine state.
typedef struct
{
    // Configuration parameters
    uint8_t speed;
    uint8_t pitch;
    uint8_t mouth;
    uint8_t throat;
    uint8_t singmode;
    uint8_t debug;

    // Input buffer
    char input[SAMSON_MAX_INPUT];

    // Phoneme processing arrays
    uint8_t stress[SAMSON_MAX_INPUT];
    uint8_t phoneme_length[SAMSON_MAX_INPUT];
    uint8_t phoneme_index[SAMSON_MAX_INPUT];

    // Output phoneme arrays
    uint8_t phoneme_index_output[SAMSON_MAX_INPUT];
    uint8_t stress_output[SAMSON_MAX_INPUT];
    uint8_t phoneme_length_output[SAMSON_MAX_INPUT];

    // Rendering state
    uint8_t pitches[SAMSON_RENDER_FRAME_SIZE];
    uint8_t frequency1[SAMSON_RENDER_FRAME_SIZE];
    uint8_t frequency2[SAMSON_RENDER_FRAME_SIZE];
    uint8_t frequency3[SAMSON_RENDER_FRAME_SIZE];
    uint8_t amplitude1[SAMSON_RENDER_FRAME_SIZE];
    uint8_t amplitude2[SAMSON_RENDER_FRAME_SIZE];
    uint8_t amplitude3[SAMSON_RENDER_FRAME_SIZE];
    uint8_t sampled_consonant_flag[SAMSON_RENDER_FRAME_SIZE];

    // Audio output buffer
    uint8_t* buffer;
    int32_t buffer_pos;
    int32_t buffer_capacity; // Current allocation size of buffer, in bytes (grows on demand)
    uint8_t audio_truncated; // Set when the audio buffer hit SAMSON_BUFFER_MAX_SAMPLES or a realloc failed

    // Working variables
    uint8_t sample_flags;
    int32_t frame_counter;
    uint8_t table_index;
    int32_t current_phoneme_position;
    uint8_t default_length;

    // Timing state
    uint8_t wait1;
    uint8_t wait2;
    uint32_t old_timetable_index;

    // Reciter state: holds a copy of the input TEXT (not phonemes).
    char input_temp[SAMSON_MAX_TEXT];
} SAMSON_context;

// Context-based API functions

// Creates a new SAMSON TTS context with default parameters.
// Returns pointer to new SAMSON_context, or NULL if allocation failed.
extern SAMSON_context* SAMSON_create_context();
extern void SAMSON_destroy_context(SAMSON_context* ctx);

extern int SAMSON_main(SAMSON_context* ctx);
extern void SAMSON_set_input(SAMSON_context* ctx, const char* _input);
extern void SAMSON_set_speed(SAMSON_context* ctx, uint8_t _speed);
extern void SAMSON_set_pitch(SAMSON_context* ctx, uint8_t _pitch);
extern void SAMSON_set_mouth(SAMSON_context* ctx, uint8_t _mouth);
extern void SAMSON_set_throat(SAMSON_context* ctx, uint8_t _throat);
extern void SAMSON_set_singmode(SAMSON_context* ctx, uint8_t _enabled);
extern void SAMSON_set_debug(SAMSON_context* ctx, uint8_t _enabled);
extern uint8_t* SAMSON_get_buffer(SAMSON_context* ctx);
extern int SAMSON_get_buffer_length(SAMSON_context* ctx);
extern int SAMSON_get_audio_truncated(SAMSON_context* ctx);

#ifdef __cplusplus
};
#endif

#endif
