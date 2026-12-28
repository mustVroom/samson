// render.h - Audio rendering API for SAMSON TTS engine

#ifndef SAMSON_RENDER_H
#define SAMSON_RENDER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Frame data array types
// Enum for indexing different frame data arrays in a clean, zero-based manner.
// These replace the magic numbers 168-174 used in the original code.
typedef enum {
    SAMSON_FRAME_DATA_PITCH = 0,       // Pitch values
    SAMSON_FRAME_DATA_FREQUENCY1 = 1,  // Formant 1 frequency
    SAMSON_FRAME_DATA_FREQUENCY2 = 2,  // Formant 2 frequency
    SAMSON_FRAME_DATA_FREQUENCY3 = 3,  // Formant 3 frequency
    SAMSON_FRAME_DATA_AMPLITUDE1 = 4,  // Formant 1 amplitude
    SAMSON_FRAME_DATA_AMPLITUDE2 = 5,  // Formant 2 amplitude
    SAMSON_FRAME_DATA_AMPLITUDE3 = 6,  // Formant 3 amplitude
    SAMSON_FRAME_DATA_COUNT = 7
} SAMSON_FRAME_DATA_TYPE;


// Rendering Constants

// Invalid pitch marker value
#define SAMSON_INVALID_PITCH_VALUE 127

// Number of frames to look back when adding inflection
#define SAMSON_INFLECTION_FRAME_LOOKBACK 30

// Audio output value for voiced samples when bit is set
#define SAMSON_VOICED_SAMPLE_HIGH 26

// Audio output value for voiced samples when bit is clear
#define SAMSON_VOICED_SAMPLE_LOW 6

// Audio output value for unvoiced samples when bit is set
#define SAMSON_UNVOICED_SAMPLE_HIGH 5

// Default speed value for speech synthesis
#define SAMSON_STANDARD_SPEED 72

// Used in fixed-point arithmetic for waveform generation
#define SAMSON_FIXED_POINT_MULTIPLIER 256

// Divisor for combining formant waveforms
#define SAMSON_AUDIO_MIX_DIVISOR 32

// Offset to convert signed audio samples to unsigned
#define SAMSON_AUDIO_UNSIGNED_OFFSET 128

// Factor for frequency calculations in waveform generation
#define SAMSON_FREQUENCY_DIVISOR 4

// Divisor for calculating buffer write position
#define SAMSON_BUFFER_POSITION_DIVISOR 50

// Number of audio samples generated per frame
#define SAMSON_SAMPLES_PER_FRAME 5

// Number of bits to process per sample byte
#define SAMSON_BITS_PER_SAMPLE 8

// Phoneme index for period punctuation
#define SAMSON_PHONEME_PERIOD 1

// Phoneme index for question mark punctuation (2 in original code)
#define SAMSON_PHONEME_QUESTION 2

// Standard sample rate for SAMSON TTS audio generation (22050 Hz)
#define SAMSON_SAMPLE_RATE 22050

// Initial duration of audio buffer (30 seconds). The buffer grows on demand
// past this; it is not the maximum. See SAMSON_BUFFER_MAX_SAMPLES.
#define SAMSON_BUFFER_DURATION_SECONDS 30

// Hard cap on buffer growth: fifteen minutes of audio. Stops a runaway input
// from exhausting memory; writing past this point is dropped, not resized.
#define SAMSON_BUFFER_MAX_SAMPLES (SAMSON_SAMPLE_RATE * 900)

// Renders the synthesized speech to audio
// ctx: SAMSON context containing all state
void SAMSON_render(SAMSON_context *ctx);

// Sets mouth and throat parameters for rendering
// ctx: SAMSON context containing all state
// mouth: Mouth shape parameter (0-255)
// throat: Throat shape parameter (0-255)
void SAMSON_render_set_mouth_throat(SAMSON_context *ctx, uint8_t mouth, uint8_t throat);

#ifdef __cplusplus
};
#endif

#endif
