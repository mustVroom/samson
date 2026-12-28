// samson.c - Core text-to-speech synthesis implementation for SAMSON TTS engine
//
// Portions borrowed from s-macke/SAM, such debug output and basic structure for compatibility.

#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdbool.h>
#include "debug.h"
#include "samson.h"
#include "render.h"
#include "str.h"

#include "samson.inl"

static void SAMSON_init(SAMSON_context*);
static int SAMSON_parser1(SAMSON_context*);
static void SAMSON_parser2(SAMSON_context*);
static void SAMSON_copy_stress(SAMSON_context*);
static void SAMSON_set_phoneme_length(SAMSON_context*);
static void SAMSON_adjust_lengths(SAMSON_context*);
static void SAMSON_expand_stop_consonants(SAMSON_context*);
static void SAMSON_insert_phoneme(SAMSON_context*, int32_t, uint8_t, uint8_t, uint8_t);
static void SAMSON_insert_breath(SAMSON_context*);
static void SAMSON_prepare_output(SAMSON_context*);
static int SAMSON_handle_syllabic_consonants(SAMSON_context*, int32_t);

// s_flags - Safe read of samson_flags[]
// samson_flags has PHONEME_COUNT entries. END_MARKER (255) is a valid value in
// the phoneme arrays but has no table entry.
// return: the table byte, or 0 (no flags set) for an index past the table.
static uint8_t s_flags(uint8_t phoneme) {
    if (phoneme >= sizeof(samson_flags))
        return 0;
    return samson_flags[phoneme];
}

static inline int s_is_vowel(uint8_t phoneme) {
    return (s_flags(phoneme) & PHONEME_FLAG_VOWEL) != 0;
}

static inline int s_is_consonant(uint8_t phoneme) {
    return (s_flags(phoneme) & PHONEME_FLAG_CONSONANT) != 0;
}

static inline int s_is_plosive(uint8_t phoneme) {
    return (samson_flags[phoneme] & PHONEME_FLAG_PLOSIVE) != 0;
}

static inline int s_is_stop_consonant(uint8_t phoneme) {
    return (samson_flags[phoneme] & PHONEME_FLAG_STOP_CONSONANT) != 0;
}

static inline int s_is_diphthong(uint8_t phoneme) {
    return (samson_flags[phoneme] & PHONEME_FLAG_DIPHTHONG) != 0;
}

static inline int s_is_nasal(uint8_t phoneme) {
    return (samson_flags[phoneme] & PHONEME_FLAG_NASAL) != 0;
}

static inline int s_is_voiced(uint8_t phoneme) {
    return (samson_flags[phoneme] & PHONEME_FLAG_VOICED) != 0;
}

// s_flags2 - Safe read of samson_flags2[]
// samson_flags2 has SAMSON_FLAGS2_COUNT entries, fewer than PHONEME_COUNT.
// return: the table byte, or 0 (no flags set) for an index past the table.
static uint8_t s_flags2(uint8_t phoneme) {
    if (phoneme >= SAMSON_FLAGS2_COUNT)
        return 0;
    return samson_flags2[phoneme];
}

static inline int s_is_fricative(uint8_t phoneme) {
    return (s_flags2(phoneme) & PHONEME_FLAG2_FRICATIVE) != 0;
}

// SAMSON_create_context - Create and initialize a new SAMSON TTS context
// Allocates a new SAMSONContext structure and initializes it with default values.
// return: Pointer to new SAMSONContext, or NULL if allocation failed
SAMSON_context* SAMSON_create_context(void)
{
    SAMSON_context* ctx = (SAMSON_context*)calloc(1, sizeof(SAMSON_context));
    if (!ctx)
        return NULL;

    // Set default parameters
    ctx->speed = DEFAULT_SPEED;
    ctx->pitch = DEFAULT_PITCH;
    ctx->mouth = DEFAULT_MOUTH;
    ctx->throat = DEFAULT_THROAT;
    ctx->singmode = 0;
    ctx->debug = 0;
    ctx->default_length = DEFAULT_BREATH_LENGTH;

    // Initialize timing state
    ctx->wait1 = 7;
    ctx->wait2 = 6;
    ctx->old_timetable_index = 0;

    // Allocate audio buffer at its initial size (30 seconds at 22050 Hz).
    // s_output_array() in render.c grows this on demand, up to SAMSON_BUFFER_MAX_SAMPLES.
    ctx->buffer_capacity = SAMSON_SAMPLE_RATE * SAMSON_BUFFER_DURATION_SECONDS;
    ctx->buffer = malloc(ctx->buffer_capacity);
    if (!ctx->buffer) {
        free(ctx);
        return NULL;
    }
    memset(ctx->buffer, 0, ctx->buffer_capacity);

    // Set safeguard marker
    ctx->phoneme_index[SAMSON_MAX_INPUT - 1] = END_MARKER;

    return ctx;
}

// SAM_DestroyContext - Free a SAMSON TTS context
// Frees all resources associated with the context.
// ctx: Context to destroy (can be NULL)
void SAMSON_destroy_context(SAMSON_context* ctx)
{
    if (ctx)
    {
        if (ctx->buffer)
            free(ctx->buffer);
        ctx->buffer = NULL;
        free(ctx);
    }
}

// SAMSON_set_input - Set the phoneme input string to be synthesized
// Copies the phoneme string into ctx->input (size SAMSON_MAX_INPUT).
// _input: Null-terminated string containing the phoneme string to synthesize
void SAMSON_set_input(SAMSON_context* ctx, const char* _input)
{
    if (ctx == NULL)
        return;
    if (_input == NULL || *_input == 0)
        return;
    assert(SAMSON_MAX_INPUT > 0);
    size_t length = 0;
    length = strnlen_s(_input, SAMSON_MAX_INPUT);
    if (length >= SAMSON_MAX_INPUT) {
        fprintf(stderr, "warning: phoneme input exceeds SAMSON_MAX_INPUT (%d) characters; truncated\n", SAMSON_MAX_INPUT);
        length = SAMSON_MAX_INPUT - 1;
    }
    ctx->input[length] = 0;
    memcpy(ctx->input, _input, length);
}

void SAMSON_set_speed(SAMSON_context* ctx, uint8_t _speed) {
    if (ctx == NULL)
        return;
    ctx->speed = _speed;
}

void SAMSON_set_pitch(SAMSON_context* ctx, uint8_t _pitch) {
    if (ctx == NULL)
        return;
    ctx->pitch = _pitch;
}

void SAMSON_set_mouth(SAMSON_context* ctx, uint8_t _mouth) {
    if (ctx == NULL)
        return;
    ctx->mouth = _mouth;
}

void SAMSON_set_throat(SAMSON_context* ctx, uint8_t _throat) {
    if (ctx == NULL)
        return;
    ctx->throat = _throat;
}

void SAMSON_set_singmode(SAMSON_context* ctx, uint8_t _enabled) {
    if (ctx == NULL)
        return;
    ctx->singmode = _enabled;
}

void SAMSON_set_debug(SAMSON_context* ctx, uint8_t _enabled) {
    if (ctx == NULL)
        return;
    ctx->debug = _enabled;
}

uint8_t* SAMSON_get_buffer(SAMSON_context* ctx) {
    if (ctx == NULL)
        return NULL;
    return ctx->buffer;
}

int SAMSON_get_buffer_length(SAMSON_context* ctx) {
    if (ctx == NULL)
        return 0;
    // Defensive clamp: buffer_pos is capped in s_output_array, but never report
    // more than the actual allocation regardless.
    int32_t max_buffer_pos = ctx->buffer_capacity * SAMSON_BUFFER_POSITION_DIVISOR;
    if (ctx->buffer_pos > max_buffer_pos)
        return max_buffer_pos;
    return ctx->buffer_pos;
}

// Returns non-zero if s_output_array stopped writing early: the audio buffer
// hit SAMSON_BUFFER_MAX_SAMPLES, or a realloc attempt failed.
int SAMSON_get_audio_truncated(SAMSON_context* ctx) {
    if (ctx == NULL)
        return 0;
    return ctx->audio_truncated;
}

// SAMSON_init - Initialize SAMSON TTS engine state
// Prepares the engine for synthesis by:
// 1. Setting mouth and throat parameters
// 2. Clearing the audio output buffer (its current capacity)
// 3. Clearing all phoneme arrays (stress, length, output)
// 4. Setting safeguard marker at position 255 to prevent overflow
static void SAMSON_init(SAMSON_context* ctx)
{
    if (ctx == NULL)
        return; // Context is required for initialization

    // Sync global parameters to context
    SAMSON_render_set_mouth_throat(ctx, ctx->mouth, ctx->throat);

    ctx->buffer_pos = 0;
    ctx->audio_truncated = 0;

    // Clear the audio buffer to ensure no leftover data
    if (ctx->buffer) {
        memset(ctx->buffer, 0, ctx->buffer_capacity);
    }

    memset(ctx->stress, 0, SAMSON_MAX_INPUT);
    memset(ctx->phoneme_length, 0, SAMSON_MAX_INPUT);
    memset(ctx->phoneme_index, 0, SAMSON_MAX_INPUT);
    memset(ctx->phoneme_index_output, 0, SAMSON_MAX_INPUT);
    memset(ctx->stress_output, 0, SAMSON_MAX_INPUT);
    memset(ctx->phoneme_length_output, 0, SAMSON_MAX_INPUT);

    ctx->phoneme_index[SAMSON_MAX_INPUT - 1] = END_MARKER;
}

// SAMSON_main - Main synthesis pipeline
// return: 1 if successful, 0 if parsing failed
int SAMSON_main(SAMSON_context* ctx)
{
    if (ctx == NULL)
        return 0;

    const uint8_t debug = ctx->debug;

    // Initialize engine state and buffers
    SAMSON_init(ctx);

    // Convert phonetic input to phoneme indices
    if (!SAMSON_parser1(ctx)) return 0;

    if (debug)
        SAMSON_debug_print_phonemes(ctx->phoneme_index, ctx->phoneme_length, ctx->stress);
    
    // Apply phonetic transformation rules
    SAMSON_parser2(ctx);
    // Propagate stress to consonants
    SAMSON_copy_stress(ctx);
    // Assign duration based on stress
    SAMSON_set_phoneme_length(ctx);
    // Apply context-dependent length adjustments
    SAMSON_adjust_lengths(ctx);
    // Expand plosive consonants
    SAMSON_expand_stop_consonants(ctx);

    // Validate phoneme indices - mark invalid phonemes
    for (int32_t validationIndex = 0; validationIndex < SAMSON_MAX_INPUT; validationIndex++) {
        uint8_t phonemeValue = ctx->phoneme_index[validationIndex];
        if (phonemeValue > MAX_PHONEME_INDEX) { // phoneme codes 0-80, anything higher is invalid
            ctx->phoneme_index[validationIndex] = END_MARKER;
            break; // error: delete all behind it
        }
    }

    // Add breath pauses for long utterances
    SAMSON_insert_breath(ctx);

    // Append a trailing comma (phoneme 3) AFTER all length/breath processing to
    // prevent audio being cut short, without affecting AdjustLengths() or InsertBreath().
    // Setphoneme_length() has already run so phoneme_length must be set explicitly.
    {
        int lastIdx = 0;
        while (lastIdx < SAMSON_MAX_INPUT - 1 && ctx->phoneme_index[lastIdx] != END_MARKER)
            lastIdx++;
        if (lastIdx > 0 && lastIdx < SAMSON_MAX_INPUT - 2) {
            int checkIdx = lastIdx - 1;
            while (checkIdx >= 0 && ctx->phoneme_index[checkIdx] == 0)
                --checkIdx;
            if (checkIdx >= 0 && (s_flags2(ctx->phoneme_index[checkIdx]) & PHONEME_FLAG2_PUNCTUATION) == 0) {
                ctx->phoneme_index[lastIdx] = 3;          // ',*' comma phoneme
                ctx->phoneme_length[lastIdx] = samson_phoneme_length_table[3]; // assign length manually
                ctx->stress[lastIdx] = 0;
                ctx->phoneme_index[lastIdx + 1] = END_MARKER;
            }
        }
    }

    if (debug) {
        SAMSON_debug_print_phonemes(ctx->phoneme_index, ctx->phoneme_length, ctx->stress);
    }

    // Split into chunks and render audio
    SAMSON_prepare_output(ctx);

    return 1;
}

// SAMSON_prepare_output - Split phoneme stream and render audio chunks
// Processes the phoneme stream and calls the renderer in chunks.
// Handles breath phonemes (PHONEME_BREATH) and zero phonemes (silence).
// Normal phonemes are copied to output arrays and rendered when:
// - A breath phoneme is encountered
// - End of input is reached
static void SAMSON_prepare_output(SAMSON_context* ctx)
{
    uint8_t phonemeValue;
    int inputIndex = 0;
    int32_t outputIndex = 0;

    if (ctx == NULL) {
        return;
    }

    while (inputIndex < SAMSON_MAX_INPUT)
    {
        phonemeValue = ctx->phoneme_index[inputIndex];
        
        if (phonemeValue == END_OF_INPUT)
        {
            ctx->phoneme_index_output[outputIndex] = END_MARKER;
            SAMSON_render(ctx);
            return;
        }
        if (phonemeValue == PHONEME_BREATH)
        {
            ++inputIndex;
            ctx->phoneme_index_output[outputIndex] = END_MARKER;
            SAMSON_render(ctx);
            outputIndex = 0;
            continue;
        }

        if (phonemeValue == 0)
        {
            ++inputIndex;
            continue;
        }

        // Bounds check before writing, so a phoneme write can never land past
        // the array, and one slot always stays free for the END_MARKER above.
        if (outputIndex >= SAMSON_MAX_INPUT - 1) {
            ctx->phoneme_index_output[outputIndex] = END_MARKER;
            SAMSON_render(ctx);
            return;
        }

        ctx->phoneme_index_output[outputIndex] = phonemeValue;
        ctx->phoneme_length_output[outputIndex] = ctx->phoneme_length[inputIndex];
        ctx->stress_output[outputIndex] = ctx->stress[inputIndex];
        ++inputIndex;
        ++outputIndex;
    }
}


// SAMSON_insert_breath - Insert breath pauses into phoneme stream
// Inserts breath phonemes (PHONEME_BREATH) to prevent running out of breath.
// Tracks accumulated frame length and inserts breaths when:
// 1. Frame accumulation exceeds BREATH_THRESHOLD (232 frames)
// 2. At punctuation marks (natural pause points)
// 3. At silence/space positions in long words
static void SAMSON_insert_breath(SAMSON_context* ctx)
{
    int lastVowelPos;
    int frameAccum;
    int index; // variable Y
    
    lastVowelPos = END_OF_INPUT;
    frameAccum = 0;
    int currentPos = 0;
    
    while (1) {
        // Bounds check
        if (currentPos >= SAMSON_MAX_INPUT - 1) {
            return;
        }
        
        index = ctx->phoneme_index[currentPos];
        
        if (index == END_OF_INPUT) {
            return;
        }
        if (index == PHONEME_BREATH) { // Skip existing breath phonemes
            currentPos++;
            continue;
        }
        
        // Bounds check before accessing phoneme_length
        if (currentPos >= SAMSON_MAX_INPUT) {
            return;
        }
        
        frameAccum += ctx->phoneme_length[currentPos];

        if (frameAccum < BREATH_THRESHOLD) {
            if (index != PHONEME_BREATH) { // s_flags2() is bounds-safe, so no table-size guard is needed here
                uint8_t flagValue = s_flags2(index) & PHONEME_FLAG2_PUNCTUATION;
                if (flagValue != 0) {
                    currentPos++;
                    frameAccum = 0;
                    SAMSON_insert_phoneme(ctx, currentPos, PHONEME_BREATH, ctx->default_length, 0);
                    currentPos++;
                    currentPos++;
                    continue;
                }
            }
            if (index == 0) lastVowelPos = currentPos;
            currentPos++;
            continue;
        }
        // frameAccum >= BREATH_THRESHOLD: need to insert a breath
        if (lastVowelPos != END_OF_INPUT) {
            // Normal case: insert breath at last space/silence position
            ctx->phoneme_index[lastVowelPos] = PHONEME_GLOTTAL_STOP; // 'Q*' glottal stop
            ctx->phoneme_length[lastVowelPos] = DEFAULT_BREATH_LENGTH;
            ctx->stress[lastVowelPos] = 0;
            lastVowelPos++;
            frameAccum = 0;
            SAMSON_insert_phoneme(ctx, lastVowelPos, PHONEME_BREATH, ctx->default_length, 0);
            lastVowelPos++;
            currentPos = lastVowelPos;
            lastVowelPos = END_OF_INPUT; // reset for next segment
        }
        else {
            // Long word case: no space/silence found, insert breath at current position
            // This handles words without spaces (e.g. very long compound words)
            // Without this, the frame arrays (256 bytes) overflow causing truncated output
            frameAccum = 0;
            SAMSON_insert_phoneme(ctx, currentPos, PHONEME_BREATH, ctx->default_length, 0);
            currentPos++;
            currentPos++;
        }
    }
}

// SAMSON_copy_stress - Propagate stress from stressed vowels to preceding consonants
// Implements a phonetic rule where stress is copied backward from a stressed
// vowel to the preceding consonant, if certain conditions are met.
static void SAMSON_copy_stress(SAMSON_context* ctx)
{
    // Iterate through phoneme array until END_OF_INPUT marker
    for (int32_t pos = 0; pos < SAMSON_MAX_INPUT - 1 && ctx->phoneme_index[pos] != END_OF_INPUT; ++pos) {  // Changed from uint8_t to int32_t
        uint8_t currentphoneme_index = ctx->phoneme_index[pos];

        // Skip if not a consonant (bit 6 not set)
        if (!s_is_consonant(currentphoneme_index)) {
            continue;
        }

        uint8_t nextphoneme_index = ctx->phoneme_index[pos + 1];

        // Skip if next phoneme is end marker or not a vowel (bit 7 not set)
        if (nextphoneme_index == END_OF_INPUT) {
            continue;
        }
        else if (!s_is_vowel(nextphoneme_index)) {
            continue;
        }

        uint8_t nextStressValue = ctx->stress[pos + 1];

        // Skip if next phoneme has no stress or has high bit set
        if (nextStressValue == 0) {
            continue;
        }

        if ((nextStressValue & 128) != 0) {
            continue;
        }

        // Copy stress value + 1 from next phoneme to current
        ctx->stress[pos] = nextStressValue + 1;
    }
}

// SAMSON_insert_phoneme - Insert a phoneme into the phoneme array
// Inserts a new phoneme at the specified position by shifting all
// subsequent phonemes one position forward.
// position: Array index where phoneme should be inserted
// phonemeIdx: Phoneme code (0-80)
// length: Duration in frames
// stressValue: Stress level (0-8)
static void SAMSON_insert_phoneme(SAMSON_context* ctx, int32_t position, uint8_t phonemeIdx, uint8_t length, uint8_t stressValue)
{
    int i;
    if (position >= PHONEME_SAFEGUARD_POS)
        return;

    for (i = PHONEME_ARRAY_BOUNDARY; i >= position; --i)
    {
        ctx->phoneme_index[i + 1] = ctx->phoneme_index[i];
        ctx->phoneme_length[i + 1] = ctx->phoneme_length[i];
        ctx->stress[i + 1] = ctx->stress[i];
    }

    ctx->phoneme_index[position] = phonemeIdx;
    ctx->phoneme_length[position] = length;
    ctx->stress[position] = stressValue;
    return;
}

// SAMSON_parser1 - Convert phonetic input to phoneme indices
// Converts the phonetic input string (e.g., "HEH4LOW") into an array
// of phoneme indices that reference the phoneme tables.
// return: 1 if successful, 0 if error
static int SAMSON_parser1(SAMSON_context* ctx)
{
    int32_t i;
    uint8_t sign1;
    uint8_t sign2;
    int32_t position = 0;  // ML: Changed from uint8_t to int to prevent overflow with long words
    int32_t inputIndex = 0;  // Changed from uint8_t to int32_t to handle long inputs

    // CLEAR THE STRESS TABLE
    for (i = 0; i < SAMSON_MAX_INPUT; i++)
        ctx->stress[i] = 0;

    while (1) {
        if (inputIndex >= SAMSON_MAX_INPUT) {
            ctx->phoneme_index[position] = END_MARKER;
            return 0;
        }
        
        sign1 = ctx->input[inputIndex];
        if (sign1 == INPUT_END_MARKER) {
            // ML: Bounds check - ensure we don't exceed array bounds
            if (position >= SAMSON_MAX_INPUT - 1) position = SAMSON_MAX_INPUT - 2;
            ctx->phoneme_index[position] = END_MARKER;
            return 1;
        }

        inputIndex++;
        if (inputIndex >= SAMSON_MAX_INPUT) {
            ctx->phoneme_index[position] = END_MARKER;
            return 1;
        }
        sign2 = ctx->input[inputIndex];

        // Search for two-char match (replace pos41095)
        int32_t found = 0;
        for (uint8_t phonemeTableIndex = 0; phonemeTableIndex < PHONEME_COUNT; phonemeTableIndex++) {
            uint8_t tableChar1 = samson_sign_input_table1[phonemeTableIndex];
            if (tableChar1 == sign1) {
                uint8_t tableChar2 = samson_sign_input_table2[phonemeTableIndex];
                if ((tableChar2 != '*') && (tableChar2 == sign2)) {
                    // ML: Bounds check before writing
                    if (position < SAMSON_MAX_INPUT - 1) {
                        ctx->phoneme_index[position] = phonemeTableIndex;
                        position++;
                    }
                    inputIndex++;
                    found = 1;
                    break;
                }
            }
        }

        // Search for single-char match (replace pos41134)
        if (!found) {
            for (uint8_t phonemeTableIndex = 0; phonemeTableIndex < PHONEME_COUNT; phonemeTableIndex++) {
                if (samson_sign_input_table2[phonemeTableIndex] == '*') {
                    if (samson_sign_input_table1[phonemeTableIndex] == sign1) {
                        // ML: Bounds check before writing
                        if (position < SAMSON_MAX_INPUT - 1) {
                            ctx->phoneme_index[position] = phonemeTableIndex;
                            position++;
                        }
                        found = 1;
                        break;
                    }
                }
            }
        }

        if (!found) {
            uint8_t stressIndex = MAX_STRESS_LEVEL;

            while ((sign1 != samson_stress_input_table[stressIndex]) && (stressIndex > 0)) {
                stressIndex--;
            }

            if (stressIndex == 0) {
                if (ctx->debug) {
                    printf("ERROR: Unrecognized character in input: 0x%02X ('%c') at position %d\n", 
                           sign1, (sign1 >= 32 && sign1 < 127) ? sign1 : '?', inputIndex - 1);
                }
                return 0;
            }
            // ML: Bounds check before writing stress
            if (position > 0 && position < SAMSON_MAX_INPUT) {
                ctx->stress[position - 1] = stressIndex;
            }
        }
    }
}

// SAMSON_set_phoneme_length - Set phoneme durations based on stress
// Assigns duration values to each phoneme based on whether
// the phoneme is stressed or unstressed.
static void SAMSON_set_phoneme_length(SAMSON_context* ctx)
{
    int32_t position = 0;
    while (position < SAMSON_MAX_INPUT && ctx->phoneme_index[position] != END_OF_INPUT) {
        uint8_t stressValue = ctx->stress[position];
        if ((stressValue == 0) || ((stressValue & 128) != 0)) {
            ctx->phoneme_length[position] = samson_phoneme_length_table[ctx->phoneme_index[position]];
        }
        else {
            ctx->phoneme_length[position] = samson_phoneme_stressed_length_table[ctx->phoneme_index[position]];
        }
        position++;
    }
}

// SAMSON_expand_stop_consonants - Expand stop consonants into multiple phonemes
// Stop consonants (plosives) consist of three phases:
// 1. Closure phase (airflow blocked)
// 2. Hold phase (pressure builds)
// 3. Release phase (burst of air)
// This function expands single stop consonant phonemes into a sequence
// of three phonemes representing these phases.
static void SAMSON_expand_stop_consonants(SAMSON_context* ctx)
{
    int32_t pos = 0;  // Changed from uint8_t to int32_t

    while (pos < SAMSON_MAX_INPUT && ctx->phoneme_index[pos] != END_OF_INPUT)
    {
        uint8_t index = ctx->phoneme_index[pos];
        if (!s_is_stop_consonant(index))
        {
            ++pos;
            continue;
        }
        else if (!s_is_plosive(index))
        {
            SAMSON_insert_phoneme(ctx, pos + 1, index + 1, samson_phoneme_length_table[index + 1], ctx->stress[pos]);
            SAMSON_insert_phoneme(ctx, pos + 2, index + 2, samson_phoneme_length_table[index + 2], ctx->stress[pos]);
            pos += 3;
            continue;
        }

        // Look ahead to find next non-zero phoneme
        int32_t lookAheadPos = pos;  // Changed from uint8_t to int32_t
        uint8_t nextPhoneme = END_OF_INPUT;
        do {
            lookAheadPos++;
            if (lookAheadPos >= SAMSON_MAX_INPUT) break;
            nextPhoneme = ctx->phoneme_index[lookAheadPos];
        } while (nextPhoneme == 0);

        if (nextPhoneme != END_OF_INPUT) {
            if (s_is_nasal(nextPhoneme)) {
                ++pos;
                continue;
            }
            if ((nextPhoneme == PHONEME_SLASH_H) || (nextPhoneme == PHONEME_SLASH_X)) {
                ++pos;
                continue;
            } // '/H' '/X'
        }

        SAMSON_insert_phoneme(ctx, pos + 1, index + 1, samson_phoneme_length_table[index + 1], ctx->stress[pos]);
        SAMSON_insert_phoneme(ctx, pos + 2, index + 2, samson_phoneme_length_table[index + 2], ctx->stress[pos]);
        pos += 3;
    };
}

// SAMSON_handle_syllabic_consonants - Convert syllabic consonants to AX + consonant
// Handles the transformation of syllabic consonants (UL, UM, UN) into
// a schwa (AX) followed by the consonant (L, M, N).
// pos: Current position in phoneme array
// return: 1 if transformation was applied, 0 otherwise
static int SAMSON_handle_syllabic_consonants(SAMSON_context* ctx, int32_t pos)
{
    const uint8_t debug = ctx->debug;
    uint8_t phonemeValue = ctx->phoneme_index[pos];
    uint8_t stressValue = ctx->stress[pos];
    uint8_t replacementPhoneme;

    if (phonemeValue == PHONEME_UL) { // 'UL'
        replacementPhoneme = PHONEME_L; // 'L'
        if (debug) printf("RULE: UL -> AX L\n");
        ctx->phoneme_index[pos] = PHONEME_AX; // 'AX'
        SAMSON_insert_phoneme(ctx, pos + 1, replacementPhoneme, ctx->default_length, stressValue);
        return 1;
    }
    else if (phonemeValue == PHONEME_UM) { // 'UM'
        replacementPhoneme = PHONEME_M; // 'M'
        if (debug) printf("RULE: UM -> AX M\n");
        ctx->phoneme_index[pos] = PHONEME_AX; // 'AX'
        SAMSON_insert_phoneme(ctx, pos + 1, replacementPhoneme, ctx->default_length, stressValue);
        return 1;
    }
    else if (phonemeValue == PHONEME_UN) { // 'UN'
        replacementPhoneme = PHONEME_N; // 'N'
        if (debug) printf("RULE: UN -> AX N\n");
        ctx->phoneme_index[pos] = PHONEME_AX; // 'AX'
        SAMSON_insert_phoneme(ctx, pos + 1, replacementPhoneme, ctx->default_length, stressValue);
        return 1;
    }

    return 0;
}

// SAMSON_should_soften_TD - Checks if T or D phoneme should be softened to DX
// T or D following a vowel or ER and preceding a pause should become DX (flap)
// currentPos: Current phoneme position being processed
// Returns: 1 if should soften to DX, 0 otherwise
static inline int SAMSON_should_soften_TD(SAMSON_context* ctx, int32_t currentPos)
{
    // No previous phoneme at position 0, so the rule cannot apply.
    if (currentPos == 0) {
        return 0;
    }

    // Check if preceded by vowel or ER (PHONEME_FLAG_VOWEL set)
    if (!s_is_vowel(ctx->phoneme_index[currentPos - 1])) {
        return 0;
    }

    int32_t checkPos = currentPos + 1;
    uint8_t nextPhoneme = ctx->phoneme_index[checkPos];

    if (nextPhoneme != 0) {
        // If next phoneme is not a vowel/ER, don't soften
        if (!s_is_vowel(nextPhoneme)) {
            return 0;
        }
        // If next phoneme is stressed, don't soften
        if (ctx->stress[checkPos] != 0) {
            return 0;
        }
        // Soften to DX
        return 1;
    }
    else {
        // Next phoneme is 0 (pause), check the one after
        uint8_t lookaheadPhoneme = ctx->phoneme_index[checkPos + 1];
        uint8_t lookaheadFlags;
        if (lookaheadPhoneme == END_MARKER)
            lookaheadFlags = DEFAULT_PHONEME_FLAGS & PHONEME_FLAG_VOWEL;  // Default flags for end marker
        else
            lookaheadFlags = samson_flags[lookaheadPhoneme] & PHONEME_FLAG_VOWEL;

        // Soften if lookahead is vowel/ER
        return (lookaheadFlags != 0) ? 1 : 0;
    }
}

// SAMSON_parser2 - Apply phonetic transformation rules
// This is the second parsing pass that applies numerous phonetic rules
// to transform the phoneme sequence into a more natural-sounding form.
static void SAMSON_parser2(SAMSON_context* ctx)
{
    const uint8_t debug = ctx->debug;

    if (debug) printf("Parser2\n");
    int32_t pos = 0;  // Changed from uint8_t to int32_t
    uint8_t stressValue = 0;

    while (1) {
        if (pos >= SAMSON_MAX_INPUT) {
            return;
        }
        
        int32_t currentPos = pos;  // Changed from uint8_t to int32_t
        uint8_t phonemeValue = ctx->phoneme_index[pos];

        if (debug && phonemeValue != END_OF_INPUT)
            printf("%d: %c%c\n", currentPos, samson_sign_input_table1[phonemeValue], samson_sign_input_table2[phonemeValue]);

        if (phonemeValue == 0) {
            ++pos;
            continue;
        }

        if (phonemeValue == END_OF_INPUT) return;

        uint8_t phoneme_index = phonemeValue;

        if (s_is_diphthong(phonemeValue))
        {
            stressValue = ctx->stress[pos];
            uint8_t flagValue = samson_flags[phoneme_index] & PHONEME_FLAG_DIPHTHONG_YX;
            uint8_t insertPhoneme = (flagValue == 0) ? PHONEME_WX : PHONEME_YX;    // 'WX' = 20 'YX' = 21
            if (debug) if (insertPhoneme == PHONEME_WX) printf("RULE: insert WX following diphtong NOT ending in IY sound\n");
            if (debug) if (insertPhoneme == PHONEME_YX) printf("RULE: insert YX following diphtong ending in IY sound\n");
            SAMSON_insert_phoneme(ctx, pos + 1, insertPhoneme, ctx->default_length, stressValue);
            currentPos = pos;
            // Inline check_uw_phoneme and fall-through:
            phonemeValue = ctx->phoneme_index[currentPos];
            if (phonemeValue == PHONEME_UW) // 'UW'
            {
                // At position 0 there is no previous phoneme, so no alveolar context.
                uint8_t prevPhoneme = currentPos > 0 ? ctx->phoneme_index[currentPos - 1] : 0;
                uint8_t prevFlags = s_flags2(prevPhoneme) & PHONEME_FLAG2_ALVEOLAR;
                if (prevFlags == 0) {
                    ++pos;
                    continue;
                }
                if (debug) printf("RULE: <ALVEOLAR> UW -> <ALVEOLAR> UX\n");
                ctx->phoneme_index[currentPos] = PHONEME_UX;
                ++pos;
                continue;
            }
            // Fall through to duplicate UW check (will not match since phonemeValue != PHONEME_UW)
            // Fall through to CH check
            if (phonemeValue == PHONEME_CH) // 'CH'
            {
                if (debug) printf("CH -> CH CH+1\n");
                SAMSON_insert_phoneme(ctx, currentPos + 1, phonemeValue + 1, ctx->default_length, ctx->stress[currentPos]);
                ++pos;
                continue;
            }
            // Fall through to J check
            if (phonemeValue == PHONEME_J) // 'J'
            {
                if (debug) printf("J -> J J+1\n");
                SAMSON_insert_phoneme(ctx, currentPos + 1, phonemeValue + 1, ctx->default_length, ctx->stress[currentPos]);
                ++pos;
                continue;
            }
            // Fall through to T/D softening check
            if ((phonemeValue == PHONEME_T) || (phonemeValue == PHONEME_D)) // 'T' or 'D'
            {
                if (SAMSON_should_soften_TD(ctx, currentPos)) {
                    if (debug) printf("RULE: Soften T or D following vowel or ER and preceding a pause -> DX\n");
                    ctx->phoneme_index[pos] = PHONEME_DX; // 'DX'
                }
            }
            ++pos;
            continue;
        }
        else {
            // Handle syllabic consonants (UL, UM, UN)
            if (SAMSON_handle_syllabic_consonants(ctx, currentPos)) {
                ++pos;
                continue;
            }
        }

        phoneme_index = phonemeValue;
        uint8_t vowelFlags = samson_flags[phonemeValue] & PHONEME_FLAG_VOWEL;
        if (vowelFlags != 0) {
            uint8_t currentStress = ctx->stress[currentPos];
            if (currentStress != 0) {
                int32_t checkPos = currentPos + 1;  // Changed from uint8_t to int32_t
                uint8_t nextPhoneme = ctx->phoneme_index[checkPos];
                if (nextPhoneme == 0) {
                    checkPos++;
                    uint8_t lookaheadPhoneme = ctx->phoneme_index[checkPos];
                    uint8_t lookaheadFlags;
                    if (lookaheadPhoneme == END_OF_INPUT)
                        lookaheadFlags = DEFAULT_PHONEME_FLAGS & PHONEME_FLAG_VOWEL;
                    else
                        lookaheadFlags = samson_flags[lookaheadPhoneme] & PHONEME_FLAG_VOWEL;
                    if (lookaheadFlags != 0) {
                        uint8_t lookaheadStress = ctx->stress[checkPos];
                        if (lookaheadStress != 0) {
                            if (debug) printf("RULE: Insert glottal stop between two stressed vowels with space between them\n");
                            SAMSON_insert_phoneme(ctx, checkPos, PHONEME_GLOTTAL_STOP, ctx->default_length, 0);
                            ++pos;
                            continue;
                        }
                    }
                }
            }
        }

        currentPos = pos;
        phonemeValue = ctx->phoneme_index[pos];
        if (phonemeValue == PHONEME_R && pos > 0) // 'R'
        {
            uint8_t prevPhoneme = ctx->phoneme_index[pos - 1];
            if (prevPhoneme == PHONEME_T)
            {
                if (debug) printf("RULE: T R -> CH R\n");
                ctx->phoneme_index[pos - 1] = PHONEME_CH;
                // Don't insert CH+1 here - just continue
                ++pos;
                continue;
            }

            if (prevPhoneme == PHONEME_D)
            {
                ctx->phoneme_index[pos - 1] = PHONEME_J;
                if (debug) printf("RULE: D R -> J R\n");
                // Don't insert J+1 here - just continue
                ++pos;
                continue;
            }

            uint8_t prevFlags = samson_flags[prevPhoneme] & PHONEME_FLAG_VOWEL;
            if (prevFlags != 0) {
                if (debug) printf("RULE: R -> RX\n");
                ctx->phoneme_index[pos] = PHONEME_RX; // 'RX'
            }
            ++pos;
            continue;
        }
        if (phonemeValue == PHONEME_L) // 'L'
        {
            if (pos > 0 && (samson_flags[ctx->phoneme_index[pos - 1]] & PHONEME_FLAG_VOWEL) == 0) {
                ++pos;
                continue;
            }
            if (debug) printf("RULE: <VOWEL> L -> <VOWEL> LX\n");
            ctx->phoneme_index[currentPos] = PHONEME_LX; // 'LX'
            ++pos;
            continue;
        }

        if (phonemeValue == PHONEME_S) // 'S's
        {
            if (pos > 0 && ctx->phoneme_index[pos - 1] != PHONEME_G) {
                ++pos;
                continue;
            }
            if (debug) printf("RULE: G S -> G Z\n");
            ctx->phoneme_index[pos] = PHONEME_Z; // 'Z'
            ++pos;
            continue;
        }

        if (phonemeValue == PHONEME_K) // 'K'
        {
            uint8_t nextPhoneme = ctx->phoneme_index[pos + 1];
            if (nextPhoneme == END_OF_INPUT) ctx->phoneme_index[pos] = PHONEME_KX;
            else {
                uint8_t nextFlags = samson_flags[nextPhoneme] & PHONEME_FLAG_DIPHTHONG_YX;
                if (debug) if (nextFlags == 0) printf("RULE: K <VOWEL OR DIPHTONG NOT ENDING WITH IY> -> KX <VOWEL OR DIPHTONG NOT ENDING WITH IY>\n");
                if (nextFlags == 0) ctx->phoneme_index[pos] = PHONEME_KX; // 'KX'
            }
        }
        else if (phonemeValue == PHONEME_G) // 'G'
        {
            uint8_t nextPhoneme = ctx->phoneme_index[pos + 1];
            if (nextPhoneme == END_OF_INPUT) {
                ++pos;
                continue;
            }
            else if ((samson_flags[nextPhoneme] & PHONEME_FLAG_DIPHTHONG_YX) != 0) {
                ++pos;
                continue;
            }
            if (debug) printf("RULE: G <VOWEL OR DIPHTONG NOT ENDING WITH IY> -> GX <VOWEL OR DIPHTONG NOT ENDING WITH IY>\n");
            ctx->phoneme_index[pos] = PHONEME_GX; // 'GX'
            ++pos;
            continue;
        }

        phoneme_index = ctx->phoneme_index[pos];
        uint8_t plosiveFlags = samson_flags[phoneme_index] & PHONEME_FLAG_PLOSIVE;
        if (plosiveFlags == 0)
        {
            // Not a plosive - check UW phoneme and fall through
            phonemeValue = ctx->phoneme_index[currentPos];
            if (phonemeValue == PHONEME_UW) { // 'UW'
                uint8_t prevFlags = 0, prevPhoneme;
                if (currentPos > 0)
                {
                    prevPhoneme = ctx->phoneme_index[currentPos - 1];
                    prevFlags = s_flags2(prevPhoneme) & PHONEME_FLAG2_ALVEOLAR;
                }
                if (prevFlags == 0) {
                    ++pos;
                    continue;
                }
                if (debug) printf("RULE: <ALVEOLAR> UW -> <ALVEOLAR> UX\n");
                ctx->phoneme_index[currentPos] = PHONEME_UX;
                ++pos;
                continue;
            }
            // Fall through to duplicate UW check (will not match since phonemeValue != PHONEME_UW)
            // Fall through to CH check
            if (phonemeValue == PHONEME_CH) { // 'CH'
                if (debug) printf("CH -> CH CH+1\n");
                SAMSON_insert_phoneme(ctx, currentPos + 1, phonemeValue + 1, ctx->default_length, ctx->stress[currentPos]);
                ++pos;
                continue;
            }
            // Fall through to J check
            if (phonemeValue == PHONEME_J) { // 'J'
                if (debug) printf("J -> J J+1\n");
                SAMSON_insert_phoneme(ctx, currentPos + 1, phonemeValue + 1, ctx->default_length, ctx->stress[currentPos]);
                ++pos;
                continue;
            }
            // Fall through to T/D softening check
            if ((phonemeValue == PHONEME_T) || (phonemeValue == PHONEME_D)) {  // 'T' or 'D'
                if (SAMSON_should_soften_TD(ctx, currentPos)) {
                    if (debug) printf("RULE: Soften T or D following vowel or ER and preceding a pause -> DX\n");
                    ctx->phoneme_index[pos] = PHONEME_DX; // 'DX'
                }
            }
            ++pos;
            continue;
        }
        else
        {
            // Plosive - check if preceded by 'S'
            uint8_t prevPhoneme = pos > 0 ? ctx->phoneme_index[pos - 1] : 0;
            if (prevPhoneme != PHONEME_S) {
                // Not preceded by S - inline check_t_d_softening:
                uint8_t checkPhoneme = phoneme_index;
                if ((checkPhoneme == PHONEME_T) || (checkPhoneme == PHONEME_D)) {  // 'T' or 'D'
                    if (SAMSON_should_soften_TD(ctx, currentPos)) {
                        if (debug) printf("RULE: Soften T or D following vowel or ER and preceding a pause -> DX\n");
                        ctx->phoneme_index[pos] = PHONEME_DX; // 'DX'
                    }
                }
                ++pos;
                continue;
            }
            if (debug) printf("RULE: S* %c%c -> S* %c%c\n", samson_sign_input_table1[phoneme_index], samson_sign_input_table2[phoneme_index], samson_sign_input_table1[phoneme_index - PLOSIVE_DEVOICING_OFFSET], samson_sign_input_table2[phoneme_index - PLOSIVE_DEVOICING_OFFSET]);
            ctx->phoneme_index[pos] = phoneme_index - PLOSIVE_DEVOICING_OFFSET;
            ++pos;
            continue;
        }
    }
}

// Length adjustment macros
#define LENGTH_MULTIPLY_1_5_ADD_1(x) (((x) >> 1) + (x) + 1)     // *1.5+1
#define LENGTH_MULTIPLY_1_25_ADD_1(x) (((x) >> 2) + (x) + 1)    // *1.25+1
#define LENGTH_DIVIDE_8(x) ((x) >> 3)                           // /8
#define LENGTH_HALVE_ADD_1(x) (((x) >> 1) + 1)                  // *0.5+1

// Clamps a phoneme length computed in int to the uint8_t storage range,
// so a rule that overshoots saturates at 255 instead of wrapping.
static uint8_t s_clamp_length(int value)
{
    if (value < 1) return 1;
    if (value > 255) return 255;
    return (uint8_t)value;
}

// SAMSON_adjust_lengths - Apply phonetic rules to adjust phoneme durations
// Implements numerous phonetic rules that adjust phoneme durations based on context.
// Major rules:
// 1. Lengthen fricatives/voiced consonants before punctuation by 1.5x
// 2. Shorten vowels before RX/LX followed by consonant by 1
// 3. Shorten vowels before unvoiced plosives by 1/8
// 4. Lengthen vowels before voiced consonants by 1/4 + 1
// 5. Set nasal + stop consonant to fixed lengths (5, 6)
// 6. Shorten consecutive stop consonants to 1/2 + 1
// 7. Shorten diphthongs after liquid consonants by 2
static void SAMSON_adjust_lengths(SAMSON_context* ctx)
{
    const uint8_t debug = ctx->debug;
    int32_t currentPos = 0;  // Changed from uint8_t to int32_t
    uint8_t index;

    int32_t loopIndex = 0;  // Changed from uint8_t to int32_t
    while (1) {
        if (currentPos >= SAMSON_MAX_INPUT || loopIndex >= SAMSON_MAX_INPUT) {
            return;
        }
        index = ctx->phoneme_index[currentPos];
        if (index == END_OF_INPUT) break;
        if ((s_flags2(index) & PHONEME_FLAG2_PUNCTUATION) == 0) {
            ++currentPos;
            continue;
        }
        loopIndex = currentPos;
        // Replace pos48644 with backward scan loop
        if (currentPos > 0)
        {
            do {
                --currentPos;
                if (currentPos == 0) break;
                index = ctx->phoneme_index[currentPos];
            } while (index != END_OF_INPUT && (samson_flags[index] & PHONEME_FLAG_VOWEL) == 0);
        }
        do {
            index = ctx->phoneme_index[currentPos];
            if (index != END_OF_INPUT)
                if (((s_flags2(index) & PHONEME_FLAG2_FRICATIVE) == 0) || ((samson_flags[index] & PHONEME_FLAG_VOICED) != 0)) {
                    int length = ctx->phoneme_length[currentPos];
                    length = LENGTH_MULTIPLY_1_5_ADD_1(length);
                    if (debug) printf("RULE: Lengthen <FRICATIVE> or <VOICED> between <VOWEL> and <PUNCTUATION> by 1.5\n");
                    if (debug) printf("PRE\n");
                    if (debug) printf("phoneme %d (%c%c) length %d\n", currentPos, samson_sign_input_table1[ctx->phoneme_index[currentPos]], samson_sign_input_table2[ctx->phoneme_index[currentPos]], ctx->phoneme_length[currentPos]);
                    ctx->phoneme_length[currentPos] = s_clamp_length(length);
                    if (debug) printf("POST\n");
                    if (debug) printf("phoneme %d (%c%c) length %d\n", currentPos, samson_sign_input_table1[ctx->phoneme_index[currentPos]], samson_sign_input_table2[ctx->phoneme_index[currentPos]], ctx->phoneme_length[currentPos]);
                }
            currentPos++;
        } while (currentPos != loopIndex && currentPos < SAMSON_MAX_INPUT);
        currentPos++;
    }

    loopIndex = 0;
    while (1) {
        if (loopIndex >= SAMSON_MAX_INPUT) return;
        currentPos = loopIndex;
        index = ctx->phoneme_index[currentPos];
        if (index == END_OF_INPUT) return;

        uint8_t vowelFlags = samson_flags[index] & PHONEME_FLAG_VOWEL;
        if (vowelFlags != 0) {
            currentPos++;
            index = ctx->phoneme_index[currentPos];

            // Skip vowel-plosive rule if next phoneme is END_MARKER
            // This prevents incorrect length reduction for vowels at end of input
            if (index == END_MARKER) {
                loopIndex++;
                continue;
            }

            uint8_t nextFlags = samson_flags[index];

            if ((nextFlags & PHONEME_FLAG_CONSONANT) == 0) {
                if ((index == PHONEME_RX) || (index == PHONEME_LX)) {
                    currentPos++;
                    index = ctx->phoneme_index[currentPos];
                    if (s_is_consonant(index)) {
                        if (debug) printf("RULE: <VOWEL> <RX | LX> <CONSONANT> - decrease length by 1\n");
                        if (debug) printf("PRE\n");
                        if (debug) printf("phoneme %d (%c%c) length %d\n", loopIndex, samson_sign_input_table1[ctx->phoneme_index[loopIndex]], samson_sign_input_table2[ctx->phoneme_index[loopIndex]], ctx->phoneme_length[loopIndex]);
                        ctx->phoneme_length[loopIndex] = s_clamp_length((int)ctx->phoneme_length[loopIndex] - 1);
                        if (debug) printf("POST\n");
                        if (debug) printf("phoneme %d (%c%c) length %d\n", loopIndex, samson_sign_input_table1[ctx->phoneme_index[loopIndex]], samson_sign_input_table2[ctx->phoneme_index[loopIndex]], ctx->phoneme_length[loopIndex]);
                    }
                    loopIndex++;
                    continue;
                }
                loopIndex++;
                continue;
            }

            if ((nextFlags & PHONEME_FLAG_VOICED) == 0) {
                if ((nextFlags & PHONEME_FLAG_PLOSIVE) == 0) {
                    loopIndex++;
                    continue;
                }

                currentPos--;
                if (debug) printf("RULE: <VOWEL> <UNVOICED PLOSIVE> - decrease vowel by 1/8th\n");
                if (debug) printf("PRE\n");
                if (debug) printf("phoneme %d (%c%c) length %d\n", currentPos, samson_sign_input_table1[ctx->phoneme_index[currentPos]], samson_sign_input_table2[ctx->phoneme_index[currentPos]], ctx->phoneme_length[currentPos]);
                uint8_t reduction = LENGTH_DIVIDE_8(ctx->phoneme_length[currentPos]);
                ctx->phoneme_length[currentPos] -= reduction;
                if (debug) printf("POST\n");
                if (debug) printf("phoneme %d (%c%c) length %d\n", currentPos, samson_sign_input_table1[ctx->phoneme_index[currentPos]], samson_sign_input_table2[ctx->phoneme_index[currentPos]], ctx->phoneme_length[currentPos]);

                loopIndex++;
                continue;
            }

            if (debug) printf("RULE: <VOWEL> <VOICED CONSONANT> - increase vowel by 1/2 + 1\n");
            if (debug) printf("PRE\n");
            if (debug) printf("phoneme %d (%c%c) length %d\n", currentPos - 1, samson_sign_input_table1[ctx->phoneme_index[currentPos - 1]], samson_sign_input_table2[ctx->phoneme_index[currentPos - 1]], ctx->phoneme_length[currentPos - 1]);
            int length = ctx->phoneme_length[currentPos - 1];
            ctx->phoneme_length[currentPos - 1] = s_clamp_length(LENGTH_MULTIPLY_1_25_ADD_1(length)); // 5/4*length + 1
            if (debug) printf("POST\n");
            if (debug) printf("phoneme %d (%c%c) length %d\n", currentPos - 1, samson_sign_input_table1[ctx->phoneme_index[currentPos - 1]], samson_sign_input_table2[ctx->phoneme_index[currentPos - 1]], ctx->phoneme_length[currentPos - 1]);

            loopIndex++;
            continue;
        }

        if ((s_flags2(index) & PHONEME_FLAG2_NASAL2) != 0) {
            currentPos++;
            index = ctx->phoneme_index[currentPos];

            uint8_t stopFlags;
            if (index == END_MARKER)
                stopFlags = DEFAULT_PHONEME_FLAGS & PHONEME_FLAG_STOP_CONSONANT;
            else
                stopFlags = samson_flags[index] & PHONEME_FLAG_STOP_CONSONANT;

            if (stopFlags != 0) {
                if (debug) printf("RULE: <NASAL> <STOP CONSONANT> - set nasal = 5, consonant = 6\n");
                if (debug) printf("POST\n");
                if (debug) printf("phoneme %d (%c%c) length %d\n", currentPos, samson_sign_input_table1[ctx->phoneme_index[currentPos]], samson_sign_input_table2[ctx->phoneme_index[currentPos]], ctx->phoneme_length[currentPos]);
                if (debug) printf("phoneme %d (%c%c) length %d\n", currentPos - 1, samson_sign_input_table1[ctx->phoneme_index[currentPos - 1]], samson_sign_input_table2[ctx->phoneme_index[currentPos - 1]], ctx->phoneme_length[currentPos - 1]);

                ctx->phoneme_length[currentPos] = STOP_AFTER_NASAL_LENGTH;
                ctx->phoneme_length[currentPos - 1] = NASAL_BEFORE_STOP_LENGTH;

                if (debug) printf("POST\n");
                if (debug) printf("phoneme %d (%c%c) length %d\n", currentPos, samson_sign_input_table1[ctx->phoneme_index[currentPos]], samson_sign_input_table2[ctx->phoneme_index[currentPos]], ctx->phoneme_length[currentPos]);
                if (debug) printf("phoneme %d (%c%c) length %d\n", currentPos - 1, samson_sign_input_table1[ctx->phoneme_index[currentPos - 1]], samson_sign_input_table2[ctx->phoneme_index[currentPos - 1]], ctx->phoneme_length[currentPos - 1]);
            }
            loopIndex++;
            continue;
        }

        if ((samson_flags[index] & PHONEME_FLAG_STOP_CONSONANT) != 0) {
            do {
                if (currentPos >= SAMSON_MAX_INPUT - 1) break;
                currentPos++;
                index = ctx->phoneme_index[currentPos];
            } while (index == 0);

            if (index == END_MARKER) {
                if ((DEFAULT_PHONEME_FLAGS & PHONEME_FLAG_STOP_CONSONANT) == 0) {
                    loopIndex++;
                    continue;
                }
            }
            else if ((samson_flags[index] & PHONEME_FLAG_STOP_CONSONANT) == 0) {
                loopIndex++;
                continue;
            }

            if (debug) printf("RULE: <UNVOICED STOP CONSONANT> {optional silence} <STOP CONSONANT> - shorten both to 1/2 + 1\n");
            if (debug) printf("PRE\n");
            if (debug) printf("phoneme %d (%c%c) length %d\n", currentPos, samson_sign_input_table1[ctx->phoneme_index[currentPos]], samson_sign_input_table2[ctx->phoneme_index[currentPos]], ctx->phoneme_length[currentPos]);
            if (debug) printf("phoneme %d (%c%c) length %d\n", currentPos - 1, samson_sign_input_table1[ctx->phoneme_index[currentPos - 1]], samson_sign_input_table2[ctx->phoneme_index[currentPos - 1]], ctx->phoneme_length[currentPos - 1]);
            int debugPos = currentPos;
            ctx->phoneme_length[currentPos] = LENGTH_HALVE_ADD_1(ctx->phoneme_length[currentPos]);
            currentPos = loopIndex;
            ctx->phoneme_length[loopIndex] = LENGTH_HALVE_ADD_1(ctx->phoneme_length[loopIndex]);

            if (debug) printf("POST\n");
            if (debug) printf("phoneme %d (%c%c) length %d\n", debugPos, samson_sign_input_table1[ctx->phoneme_index[debugPos]], samson_sign_input_table2[ctx->phoneme_index[debugPos]], ctx->phoneme_length[debugPos]);
            if (debug) printf("phoneme %d (%c%c) length %d\n", debugPos - 1, samson_sign_input_table1[ctx->phoneme_index[debugPos - 1]], samson_sign_input_table2[ctx->phoneme_index[debugPos - 1]], ctx->phoneme_length[debugPos - 1]);

            loopIndex++;
            continue;
        }

        if (currentPos > 0 && (s_flags2(index) & PHONEME_FLAG2_DIPHTHONG2) != 0) {
            index = ctx->phoneme_index[currentPos - 1];
            if (index < sizeof(samson_flags) && (samson_flags[index] & PHONEME_FLAG_STOP_CONSONANT) != 0)
            {
                if (debug) printf("RULE: <LIQUID CONSONANT> <DIPHTONG> - decrease by 2\n");
                if (debug) printf("PRE\n");
                if (debug) printf("phoneme %d (%c%c) length %d\n", currentPos, samson_sign_input_table1[ctx->phoneme_index[currentPos]], samson_sign_input_table2[ctx->phoneme_index[currentPos]], ctx->phoneme_length[currentPos]);
                ctx->phoneme_length[currentPos] = s_clamp_length((int)ctx->phoneme_length[currentPos] - 2);
                if (debug) printf("POST\n");
                if (debug) printf("phoneme %d (%c%c) length %d\n", currentPos, samson_sign_input_table1[ctx->phoneme_index[currentPos]], samson_sign_input_table2[ctx->phoneme_index[currentPos]], ctx->phoneme_length[currentPos]);
            }
        }

        loopIndex++;
        continue;
    }
}
