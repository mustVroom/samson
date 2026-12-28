// render.c - Audio rendering implementation for SAMSON TTS engine

#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdbool.h>

#include "samson.h"
#include "render.h"
#include "render.inl"
#include "debug.h"

static void s_add_inflection(SAMSON_context*, int32_t, int32_t);
static uint8_t s_scale_formant_frequency(uint8_t, uint8_t);

// Simulate timing of original reference
static const int SAMSON_render_timing_table[5][5] = {
    {162, 167, 167, 127, 128},
    {226, 60, 60, 0, 0},
    {225, 60, 59, 0, 0},
    {200, 0, 0, 54, 55},
    {199, 0, 0, 54, 54}
};

static void s_output_array(SAMSON_context* ctx, int32_t index, const uint8_t input_array[SAMSON_SAMPLES_PER_FRAME])
{
    int32_t k;
    ctx->buffer_pos += SAMSON_render_timing_table[ctx->old_timetable_index][index];
    ctx->old_timetable_index = index;

    int32_t write_pos = ctx->buffer_pos / SAMSON_BUFFER_POSITION_DIVISOR;

    // Grow the buffer on demand when a write would pass its current capacity,
    // up to the hard maximum. Doubling keeps the number of reallocations low.
    if (write_pos + SAMSON_SAMPLES_PER_FRAME > ctx->buffer_capacity
        && ctx->buffer_capacity < SAMSON_BUFFER_MAX_SAMPLES) {
        int32_t new_capacity = ctx->buffer_capacity;
        while (new_capacity < write_pos + SAMSON_SAMPLES_PER_FRAME && new_capacity < SAMSON_BUFFER_MAX_SAMPLES) {
            new_capacity *= 2;
            if (new_capacity > SAMSON_BUFFER_MAX_SAMPLES)
                new_capacity = SAMSON_BUFFER_MAX_SAMPLES;
        }

        uint8_t* new_buffer = realloc(ctx->buffer, new_capacity);
        if (new_buffer != NULL) {
            // Zero the newly grown region; the buffer is zeroed at startup too,
            // so output stays consistent whether or not this path ran.
            memset(new_buffer + ctx->buffer_capacity, 0, new_capacity - ctx->buffer_capacity);
            ctx->buffer = new_buffer;
            ctx->buffer_capacity = new_capacity;
        }
        // If realloc failed, ctx->buffer and buffer_capacity are unchanged (the
        // old block is still valid); the checks below then stop writing.
    }

    // Cap buffer_pos to the current capacity so callers (e.g. SAMSON_get_buffer_length)
    // never report a write position past the actual allocation.
    int32_t max_buffer_pos = ctx->buffer_capacity * SAMSON_BUFFER_POSITION_DIVISOR;
    if (ctx->buffer_pos > max_buffer_pos)
        ctx->buffer_pos = max_buffer_pos;

    write_pos = ctx->buffer_pos / SAMSON_BUFFER_POSITION_DIVISOR;

    if (write_pos + SAMSON_SAMPLES_PER_FRAME > ctx->buffer_capacity) {
        ctx->audio_truncated = 1; // Hit the hard maximum, or realloc failed: stop writing.
        return;
    }

    for (k = 0; k < SAMSON_SAMPLES_PER_FRAME; ++k)
        ctx->buffer[write_pos + k] = input_array[k];
}

static void s_output_value(SAMSON_context* ctx, int32_t index, uint8_t value)
{
    const uint8_t output_array[SAMSON_SAMPLES_PER_FRAME] = { value, value, value, value, value };
    s_output_array(ctx, index, output_array);
}

static uint8_t s_read(SAMSON_context* ctx, uint8_t table_index, int32_t frame_index)
{
    if (frame_index < 0 || frame_index >= SAMSON_RENDER_FRAME_SIZE)
        return 0;

    switch (table_index)
    {
        case SAMSON_FRAME_DATA_PITCH:      return ctx->pitches[frame_index];
        case SAMSON_FRAME_DATA_FREQUENCY1: return ctx->frequency1[frame_index];
        case SAMSON_FRAME_DATA_FREQUENCY2: return ctx->frequency2[frame_index];
        case SAMSON_FRAME_DATA_FREQUENCY3: return ctx->frequency3[frame_index];
        case SAMSON_FRAME_DATA_AMPLITUDE1: return ctx->amplitude1[frame_index];
        case SAMSON_FRAME_DATA_AMPLITUDE2: return ctx->amplitude2[frame_index];
        case SAMSON_FRAME_DATA_AMPLITUDE3: return ctx->amplitude3[frame_index];
        default:
            return 0;
    }
}

static void s_write(SAMSON_context* ctx, uint8_t table_index, int32_t frame_index, uint8_t value)
{
    if (frame_index < 0 || frame_index >= SAMSON_RENDER_FRAME_SIZE) {
        return;
    }

    switch (table_index)
    {
        case SAMSON_FRAME_DATA_PITCH:      ctx->pitches[frame_index] = value; return;
        case SAMSON_FRAME_DATA_FREQUENCY1: ctx->frequency1[frame_index] = value; return;
        case SAMSON_FRAME_DATA_FREQUENCY2: ctx->frequency2[frame_index] = value; return;
        case SAMSON_FRAME_DATA_FREQUENCY3: ctx->frequency3[frame_index] = value; return;
        case SAMSON_FRAME_DATA_AMPLITUDE1: ctx->amplitude1[frame_index] = value; return;
        case SAMSON_FRAME_DATA_AMPLITUDE2: ctx->amplitude2[frame_index] = value; return;
        case SAMSON_FRAME_DATA_AMPLITUDE3: ctx->amplitude3[frame_index] = value; return;
        default:
            printf("Error writing to tables: invalid index %d\n", table_index);
    }
}



// RenderSample - Render a sampled sound from the sampleTable
//
// Phoneme   Sample Start   Sample End
// 32: S*    15             255
// 33: SH    257            511
// 34: F*    559            767
// 35: TH    583            767
// 36: /H    903            1023
// 37: /X    1135           1279
// 38: Z*    84             119
// 39: ZH    340            375
// 40: V*    596            639
// 41: DH    596            631
// 42: CH
// 43: **    399            511
// 44: J*
// 45: **    257            276
// 46: **
// 66: P*
// 67: **    743            767
// 68: **
// 69: T*
// 70: **    231            255
// 71: **
//
// The SampledPhonemesTable[] holds flags indicating if a phoneme is
// voiced or not. If the upper 5 bits are zero, the sample is voiced.
//
// Samples in the sampleTable are compressed, with bits being converted to
// bytes from high bit to low, as follows:
//
//   unvoiced 0 bit   -> X
//   unvoiced 1 bit   -> 5
//
//   voiced 0 bit     -> 6
//   voiced 1 bit     -> 24
//
// Where X is a value from the table:
//
//   { 0x18, 0x1A, 0x17, 0x17, 0x17 };
//
// The index into this table is determined by masking off the lower
// 3 bits from the SampledPhonemesTable:
//
//        index = (SampledPhonemesTable[i] & 7) - 1;
//
// For voices samples, samples are interleaved between voiced output.
//
// (The above description borrowed from s-macke/SAM)

static void s_render_sample(SAMSON_context* ctx, uint8_t* sample_ptr, int32_t phoneme_position)
{
    int32_t temp;
    uint8_t sample_index;
    uint8_t sample;
    uint8_t output;
    uint8_t decode_index;
    uint8_t voiced_flags;
    uint8_t phase_counter;
    uint8_t sample_decode_value;

    // current phoneme's index
    ctx->current_phoneme_position = phoneme_position;

    // Low three bits select the decode table entry below. Zero has no entry
    // (it would underflow decode_index), so bail out before the table read.
    if ((ctx->sample_flags & 7) == 0)
        return;

    // mask low three bits and subtract 1 get value to
    // convert 0 bits on unvoiced samples.
    decode_index = ctx->sample_flags & 7;
    decode_index = decode_index - 1;

    // determine which offset to use from table { 0x18, 0x1A, 0x17, 0x17, 0x17 }
    // T, S, Z                0          0x18
    // CH, J, SH, ZH          1          0x1A
    // P, F*, V, TH, DH       2          0x17
    // /H                     3          0x17
    // /X                     4          0x17
    // (The above comment borrowed from s-macke/SAM)

    // get value from the table
    assert(decode_index < 5);
    sample_decode_value = SAMSON_render_sample_decode_table[decode_index];
    ctx->table_index = decode_index;

    voiced_flags = ctx->sample_flags & 248;
    if (voiced_flags == 0)
    {
        // voiced phoneme: Z*, ZH, V*, DH
        phase_counter = ctx->pitches[phoneme_position] >> 4;

        phase_counter = ~phase_counter;
        sample_index = *sample_ptr;

        do
        {
            uint8_t counter = SAMSON_BITS_PER_SAMPLE;

            sample = SAMSON_render_sample_table[ctx->table_index * SAMSON_FIXED_POINT_MULTIPLIER + sample_index];

            do
            {
                temp = sample;
                sample = sample << 1;
                if ((temp & 128) != 0)
                {
                    output = SAMSON_VOICED_SAMPLE_HIGH;
                    s_output_value(ctx, 3, (output & 0xf) * 16);
                }
                else
                {
                    output = SAMSON_VOICED_SAMPLE_LOW;
                    s_output_value(ctx, 4, (output & 0xf) * 16);
                }

                --counter;
            } while (counter != 0);

            ++sample_index;

            ++phase_counter;
        } while (phase_counter != 0);

        ctx->frame_counter = 1;
        *sample_ptr = sample_index;
        return;
    }

    sample_index = ~voiced_flags;

    do
    {
        uint8_t counter = SAMSON_BITS_PER_SAMPLE;

        sample = SAMSON_render_sample_table[ctx->table_index * SAMSON_FIXED_POINT_MULTIPLIER + sample_index];

        do
        {
            temp = sample;
            sample = sample << 1;

            if ((temp & 128) == 0)
            {
                output = sample_decode_value;
                s_output_value(ctx, 1, (output & 0x0f) * 16);
                if (output != 0)
                {
                    --counter;
                    continue;
                }
            }

            s_output_value(ctx, 2, SAMSON_UNVOICED_SAMPLE_HIGH * 16);

            --counter;
        } while (counter != 0);

        ++sample_index;
    } while (sample_index != 0);

    ctx->frame_counter = 1;
    return;
}



// RENDER THE PHONEMES IN THE LIST
//
// The phoneme list is converted into sound through the steps:
//
// 1. Copy each phoneme <length> number of times into the frames list,
//    where each frame represents 10 milliseconds of sound.
//
// 2. Determine the transitions lengths between phonemes, and linearly
//    interpolate the values across the frames.
//
// 3. Offset the pitches by the fundamental frequency.
//
// 4. Render the each frame.
//
// (The above description borrowed from s-macke/SAM)

void SAMSON_render(SAMSON_context* ctx)
{
    const uint8_t debug = ctx->debug;

    uint8_t phase1 = 0;
    uint8_t phase2 = 0;
    int32_t phase3 = 0;
    uint8_t sample_position = 0;
    uint8_t glottal_pulse = 0;
    uint8_t interpolate_frames = 0;
    int32_t speed_counter = 0;
    int32_t frame_count = 0;
    int32_t frame_index;
    uint8_t phoneme_index;
    int32_t i;

    if (ctx->phoneme_index_output[0] == END_OF_INPUT)
        return; // no data

    frame_index = 0;
    ctx->frame_counter = 0;


    // CREATE FRAMES
    //
    // The length parameter in the list corresponds to the number of frames
    // to expand the phoneme to. Each frame represents 10 milliseconds of time.
    // So a phoneme with a length of 7 = 7 frames = 70 milliseconds duration.
    //
    // The parameters are copied from the phoneme to the frame verbatim.
	//
    // (The above description borrowed from s-macke/SAM)

    // Main rendering loop
    do
    {
        if (ctx->frame_counter >= SAMSON_MAX_INPUT)
		    break;

        phoneme_index = ctx->phoneme_index_output[ctx->frame_counter];

        if (phoneme_index == END_MARKER)
            break;

        if (phoneme_index >= SAMSON_PHONEME_DATA_SIZE && phoneme_index != END_OF_INPUT && phoneme_index != PHONEME_BREATH) {
            if (debug) printf("Invalid phoneme index %d at position %d, skipping\n", phoneme_index, ctx->frame_counter);
            ctx->frame_counter++;
            continue;
        }

        if (phoneme_index == SAMSON_PHONEME_PERIOD)
        {
            // falling inflection
            if (frame_index > 0) {
                frame_count = 1;
                s_add_inflection(ctx, frame_count, frame_index);
            }
        }
        else if (phoneme_index == SAMSON_PHONEME_QUESTION)
        {
            // rising inflection
            if (frame_index > 0) {
                frame_count = -1;
                s_add_inflection(ctx, frame_count, frame_index);
            }
        }

        // adjust by stress (more = higher)
        phase1 = SAMSON_render_stress_pitch_adjust[ctx->stress_output[ctx->frame_counter] + 1];

        // get number of frames to write
        phase2 = ctx->phoneme_length_output[ctx->frame_counter];

        do
        {
            if (frame_index >= SAMSON_RENDER_FRAME_SIZE) {
                phase2 = 0; // Force exit from inner loop
                break;
            }

            ctx->frequency1[frame_index] = SAMSON_render_freq1_data[phoneme_index];  // F1 frequency
            ctx->frequency2[frame_index] = SAMSON_render_freq2_data[phoneme_index];  // F2 frequency
            ctx->frequency3[frame_index] = SAMSON_render_freq3_data[phoneme_index];  // F3 frequency
            ctx->amplitude1[frame_index] = SAMSON_render_ampl1_data[phoneme_index];  // F1 amplitude
            ctx->amplitude2[frame_index] = SAMSON_render_ampl2_data[phoneme_index];  // F2 amplitude
            ctx->amplitude3[frame_index] = SAMSON_render_ampl3_data[phoneme_index];  // F3 amplitude
            ctx->sampled_consonant_flag[frame_index] = SAMSON_render_sampled_consonant_flags[phoneme_index];
            ctx->pitches[frame_index] = ctx->pitch + phase1;
            frame_index++;
            phase2--;
        } while (phase2 != 0);

        if (frame_index >= SAMSON_RENDER_FRAME_SIZE)
            break;

        ctx->frame_counter++;
    } while (ctx->frame_counter < SAMSON_MAX_INPUT);

    // CREATE TRANSITIONS
    //
    // Linear transitions are now created to smoothly connect the
    // end of one sustained portion of a phoneme to the following
    // phoneme.
    //
    // To do this, three tables are used:
    //
    //  Table         Purpose
    //  =========     ==================================================
    //  blendRank     Determines which phoneme's blend values are used.
    //
    //  blendOut      The number of frames at the end of the phoneme that
    //                will be used to transition to the following phoneme.
    //
    //  blendIn       The number of frames of the following phoneme that
    //                will be used to transition into that phoneme.
    //
    // In creating a transition between two phonemes, the phoneme
    // with the HIGHEST rank is used. Phonemes are ranked on how much
    // their identity is based on their transitions. For example,
    // vowels are and diphthongs are identified by their sustained portion,
    // rather than the transitions, so they are given low values. In contrast,
    // stop consonants (P, B, T, K) and glides (Y, L) are almost entirely
    // defined by their transitions, and are given high rank values.
    //
    // Here are the rankings used by SAM:
    //
    //     Rank    Type                         Phonemes
    //     2       All vowels                   IY, IH, etc.
    //     5       Diphthong endings            YX, WX, ER
    //     8       Terminal liquid consonants   LX, WX, YX, N, NX
    //     9       Liquid consonants            L, RX, W
    //     10      Glide                        R, OH
    //     11      Glide                        WH
    //     18      Voiceless fricatives         S, SH, F, TH
    //     20      Voiced fricatives            Z, ZH, V, DH
    //     23      Plosives, stop consonants    P, T, K, KX, DX, CH
    //     26      Stop consonants              J, GX, B, D, G
    //     27-29   Stop consonants (internal)   **
    //     30      Unvoiced consonants          /H, /X and Q*
    //     160     Nasal                        M
    //
    // To determine how many frames to use, the two phonemes are
    // compared using the blendRank[] table. The phoneme with the
    // higher rank is selected. In case of a tie, a blend of each is used:
    //
    //      if blendRank[phoneme1] ==  blendRank[phomneme2]
    //          // use lengths from each phoneme
    //          outBlendFrames = outBlend[phoneme1]
    //          inBlendFrames = outBlend[phoneme2]
    //      else if blendRank[phoneme1] > blendRank[phoneme2]
    //          // use lengths from first phoneme
    //          outBlendFrames = outBlendLength[phoneme1]
    //          inBlendFrames = inBlendLength[phoneme1]
    //      else
    //          // use lengths from the second phoneme
    //          // note that in and out are SWAPPED!
    //          outBlendFrames = inBlendLength[phoneme2]
    //          inBlendFrames = outBlendLength[phoneme2]
    //
    // Blend lengths can't be less than zero.
    //
    // Transitions are assumed to be symetrical, so if the transition
    // values for the second phoneme are used, the inBlendLength and
    // outBlendLength values are SWAPPED.
    //
    // For most of the parameters, SAM (SAMSON) interpolates over the range of the last
    // outBlendFrames-1 and the first inBlendFrames.
    //
    // The exception to this is the Pitch[] parameter, which is interpolates the
    // pitch from the CENTER of the current phoneme to the CENTER of the next
    // phoneme.
    //
    // Here are two examples. First, For example, consider the word "SUN" (S AH N)
    //
    //    Phoneme   Duration    BlendWeight    OutBlendFrames    InBlendFrames
    //    S         2           18             1                 3
    //    AH        8           2              4                 4
    //    N         7           8              1                 2
    //
    // The formant transitions for the output frames are calculated as follows:
    //
    //     flags ampl1 freq1 ampl2 freq2 ampl3 freq3 pitch
    //    ------------------------------------------------
    // S
    //    241     0     6     0    73     0    99    61   Use S (weight 18) for transition instead of AH (weight 2)
    //    241     0     6     0    73     0    99    61   <-- (OutBlendFrames-1) = (1-1) = 0 frames
    // AH
    //      0     2    10     2    66     0    96    59 * <-- InBlendFrames = 3 frames
    //      0     4    14     3    59     0    93    57 *
    //      0     8    18     5    52     0    90    55 *
    //      0    15    22     9    44     1    87    53
    //      0    15    22     9    44     1    87    53
    //      0    15    22     9    44     1    87    53   Use N (weight 8) for transition instead of AH (weight 2).
    //      0    15    22     9    44     1    87    53   Since N is second phoneme, reverse the IN and OUT values.
    //      0    11    17     8    47     1    98    56 * <-- (InBlendFrames-1) = (2-1) = 1 frames
    // N
    //      0     8    12     6    50     1   109    58 * <-- OutBlendFrames = 1
    //      0     5     6     5    54     0   121    61
    //      0     5     6     5    54     0   121    61
    //      0     5     6     5    54     0   121    61
    //      0     5     6     5    54     0   121    61
    //      0     5     6     5    54     0   121    61
    //      0     5     6     5    54     0   121    61
    //
    // Now, consider the reverse "NUS" (N AH S):
    //
    //     flags ampl1 freq1 ampl2 freq2 ampl3 freq3 pitch
    //    ------------------------------------------------
    // N
    //     0     5     6     5    54     0   121    61
    //     0     5     6     5    54     0   121    61
    //     0     5     6     5    54     0   121    61
    //     0     5     6     5    54     0   121    61
    //     0     5     6     5    54     0   121    61
    //     0     5     6     5    54     0   121    61   Use N (weight 8) for transition instead of AH (weight 2)
    //     0     5     6     5    54     0   121    61   <-- (OutBlendFrames-1) = (1-1) = 0 frames
    // AH
    //     0     8    11     6    51     0   110    59 * <-- InBlendFrames = 2
    //     0    11    16     8    48     0    99    56 *
    //     0    15    22     9    44     1    87    53   Use S (weight 18) for transition instead of AH (weight 2)
    //     0    15    22     9    44     1    87    53   Since S is second phoneme, reverse the IN and OUT values.
    //     0     9    18     5    51     1    90    55 * <-- (InBlendFrames-1) = (3-1) = 2
    //     0     4    14     3    58     1    93    57 *
    // S
    //   241     2    10     2    65     1    96    59 * <-- OutBlendFrames = 1
    //   241     0     6     0    73     0    99    61
	//
	// (The above description borrowed from s-macke/SAM)

    frame_index = 0;
    ctx->frame_counter = 0;
    ctx->current_phoneme_position = 0;
    phoneme_index = 0;
    while (1)
    {
        uint8_t current_phoneme_index = ctx->phoneme_index_output[phoneme_index];
        uint8_t next_phoneme_index = ctx->phoneme_index_output[phoneme_index + 1];
        ++phoneme_index;

        if (next_phoneme_index == END_OF_INPUT)
            break;

        // check phoneme ranking
        uint8_t next_rank = SAMSON_render_blend_rank[next_phoneme_index];
        uint8_t current_rank = SAMSON_render_blend_rank[current_phoneme_index];

        // lower rank is stronger
        if (current_rank == next_rank)
        {
            // equal rank, so we use out blend lengths
            phase1 = SAMSON_render_out_blend_length[current_phoneme_index];
            phase2 = SAMSON_render_out_blend_length[next_phoneme_index];
        }
        else
        {
            if (current_rank < next_rank)
            {
                // first one is stronger
                phase1 = SAMSON_render_in_blend_length[next_phoneme_index];
                phase2 = SAMSON_render_out_blend_length[next_phoneme_index];
            }
            else
            {
                // second one is stronger
                // (swapped on purpose)
                phase1 = SAMSON_render_out_blend_length[current_phoneme_index];
                phase2 = SAMSON_render_in_blend_length[current_phoneme_index];
            }
        }

        int32_t transition_start = ctx->current_phoneme_position + ctx->phoneme_length_output[ctx->frame_counter];
        ctx->current_phoneme_position = transition_start;
        int32_t transition_end = transition_start + phase2;

        speed_counter = transition_end;
        ctx->table_index = SAMSON_FRAME_DATA_PITCH;
        phase3 = ctx->current_phoneme_position - phase1;
        uint8_t total_transition = phase1 + phase2;
        glottal_pulse = total_transition;

        phoneme_index = total_transition;
        phoneme_index -= 2;
        if ((phoneme_index & 128) == 0)
        {
            do
            {
                interpolate_frames = glottal_pulse;

                // for interpolation
                int8_t increment;
                uint8_t remainder;
                uint8_t deltaSign;

                if (ctx->table_index == SAMSON_FRAME_DATA_PITCH)
                {
                    // pitch is interpolated from middle-to-middle of phonemes

                    uint8_t halfWidthCurrent, halfWidthNext;
                    // frame_counter + 1 can reach SAMSON_MAX_INPUT; stay in bounds.
                    int32_t nextFrame = ctx->frame_counter + 1;
                    uint8_t nextLength = (nextFrame < SAMSON_MAX_INPUT) ? ctx->phoneme_length_output[nextFrame] : 0;
                    halfWidthCurrent = ctx->phoneme_length_output[ctx->frame_counter] >> 1;
                    halfWidthNext = nextLength >> 1;
                    interpolate_frames = halfWidthCurrent + halfWidthNext;
                    if (interpolate_frames == 0)
                    {
                        // Both adjacent phonemes are too short to interpolate. Skip this
                        // table instead of dividing by zero.
                        ++ctx->table_index;
                        continue;
                    }
                    halfWidthNext += ctx->current_phoneme_position;
                    halfWidthCurrent = ctx->current_phoneme_position - halfWidthCurrent;
                    uint8_t target = s_read(ctx, ctx->table_index, halfWidthNext);

                    int8_t delta = (int8_t)(target - s_read(ctx, ctx->table_index, halfWidthCurrent));
                    increment = delta / interpolate_frames;
                    remainder = abs(delta) % interpolate_frames;
                    deltaSign = delta & 128;
                }
                else
                {
                    uint8_t target = s_read(ctx, ctx->table_index, speed_counter);
                    int8_t delta = (int8_t)(target - s_read(ctx, ctx->table_index, phase3));
                    increment = delta / interpolate_frames;
                    remainder = abs(delta) % interpolate_frames;
                    deltaSign = delta & 128;
                }

                phoneme_index = interpolate_frames;
                int32_t interpPos = phase3;
                uint8_t counter = 0;
                while (1)
                {
                    uint8_t interpValue = s_read(ctx, ctx->table_index, interpPos) + increment;

                    frame_count = interpValue;
                    interpPos++;
                    phoneme_index--;
                    if (phoneme_index == 0) break;

                    counter += remainder;
                    if (counter >= interpolate_frames)
                    {
                        counter -= interpolate_frames;
                        if (deltaSign == 0) // note: masked with & 128 earlier
                        {
                            if (frame_count != 0)
                                ++frame_count;
                        }
                        else
                            --frame_count;
                    }
                    s_write(ctx, ctx->table_index, interpPos, frame_count);
                }

                ++ctx->table_index;
            } while (ctx->table_index != SAMSON_FRAME_DATA_COUNT);
        }
        ctx->frame_counter++;
        phoneme_index = ctx->frame_counter;
    }

    // add the length of this phoneme
    frame_count = ctx->current_phoneme_position + ctx->phoneme_length_output[ctx->frame_counter];


    // Pitch contour:
    // Subtract half of F1 frequency from pitch creating a contour.
    // This adds variety, and without this pitch would be monotone.

    if (!ctx->singmode)  // no pitch adjustment in sing mode
    {
        // pitches/frequency1 hold SAMSON_RENDER_FRAME_SIZE entries; clamp frame_count
        // defensively in case it ever exceeds that size.
        int32_t pitch_contour_limit = frame_count < SAMSON_RENDER_FRAME_SIZE ? frame_count : SAMSON_RENDER_FRAME_SIZE;
        for (i = 0; i < pitch_contour_limit; ++i)
            ctx->pitches[i] -= (ctx->frequency1[i] >> 1);
    }

    uint8_t formant1Phase = 0;
    uint8_t formant2Phase = 0;
    uint8_t formant3Phase = 0;
    ctx->current_phoneme_position = 0;
    speed_counter = SAMSON_STANDARD_SPEED;

    // scale amplitude from linear to decibel scale
    for (i = frame_count - 1; i >= 0; --i)
    {
        uint8_t amp1 = ctx->amplitude1[i];
        uint8_t amp2 = ctx->amplitude2[i];
        uint8_t amp3 = ctx->amplitude3[i];

        // Table has 17 entries (raw amplitude is 0-15); mask since the transition
        // interpolator above can write unconstrained uint8_t values here.
        ctx->amplitude1[i] = SAMSON_render_amplitude_rescale[amp1 & 0x0f];
        ctx->amplitude2[i] = SAMSON_render_amplitude_rescale[amp2 & 0x0f];
        ctx->amplitude3[i] = SAMSON_render_amplitude_rescale[amp3 & 0x0f];
    }

    int32_t phoneme_position = 0;
    uint8_t pitch = ctx->pitches[0];
    ctx->frame_counter = pitch;
    frame_index = pitch;
    glottal_pulse = pitch - (pitch >> 2);

    if (debug)
    {
        SAMSON_debug_print_output(ctx->sampled_consonant_flag, ctx->frequency1, ctx->frequency2, ctx->frequency3, ctx->amplitude1, ctx->amplitude2, ctx->amplitude3, ctx->pitches);
    }

    // PROCESS THE FRAMES
    //
    // In traditional vocal synthesis, the glottal pulse drives filters, which
    // are attenuated to the frequencies of the formants.
    //
    // SAM (SAMSON) generates these formants directly with sin and rectangular waves.
    // To simulate them being driven by the glottal pulse, the waveforms are
    // reset at the beginning of each glottal pulse.
    //
    // (The above description borrowed from s-macke/SAM)

    while (1)
    {
        if (phoneme_position >= SAMSON_RENDER_FRAME_SIZE)
            return;

        uint8_t sampleFlags = ctx->sampled_consonant_flag[phoneme_position];
        ctx->sample_flags = sampleFlags;

        // voiced or unvoiced
        uint8_t unvoicedFlags = sampleFlags & 248;
        if (unvoicedFlags != 0)
        {
            s_render_sample(ctx, &sample_position, phoneme_position);
            phoneme_position += 2;
            frame_count -= 2;
        }
        else
        {
            // glottal pulse and formants
            uint8_t frame_samples[SAMSON_SAMPLES_PER_FRAME];
            uint32_t fp_phase1 = formant1Phase * SAMSON_FIXED_POINT_MULTIPLIER;
            uint32_t fp_phase2 = formant2Phase * SAMSON_FIXED_POINT_MULTIPLIER;
            uint32_t fp_phase3 = formant3Phase * SAMSON_FIXED_POINT_MULTIPLIER;

            // loop-invariants
            uint32_t freq1_increment = ctx->frequency1[phoneme_position] * SAMSON_FIXED_POINT_MULTIPLIER / SAMSON_FREQUENCY_DIVISOR;
            uint32_t freq2_increment = ctx->frequency2[phoneme_position] * SAMSON_FIXED_POINT_MULTIPLIER / SAMSON_FREQUENCY_DIVISOR;
            uint32_t freq3_increment = ctx->frequency3[phoneme_position] * SAMSON_FIXED_POINT_MULTIPLIER / SAMSON_FREQUENCY_DIVISOR;

            int k;
            for (k = 0; k < SAMSON_SAMPLES_PER_FRAME; ++k)
            {
                int8_t sin_phase1 = (int8_t)SAMSON_render_sinus[0xff & (fp_phase1 >> 8)];
                int8_t sin_phase2 = (int8_t)SAMSON_render_sinus[0xff & (fp_phase2 >> 8)];
                int8_t rect_phase3 = (int8_t)SAMSON_render_rectangle[0xff & (fp_phase3 >> 8)];
                int sin1 = sin_phase1 * ((uint8_t)ctx->amplitude1[phoneme_position] & 0x0f);
                int sin2 = sin_phase2 * ((uint8_t)ctx->amplitude2[phoneme_position] & 0x0f);
                int rect = rect_phase3 * ((uint8_t)ctx->amplitude3[phoneme_position] & 0x0f);
                int combined = sin1 + sin2 + rect;
                combined /= SAMSON_AUDIO_MIX_DIVISOR;
                combined += SAMSON_AUDIO_UNSIGNED_OFFSET; // from signed to unsigned
                frame_samples[k] = combined;
                fp_phase1 += freq1_increment;
                fp_phase2 += freq2_increment;
                fp_phase3 += freq3_increment;
            }
            s_output_array(ctx, 0, frame_samples);
            --speed_counter;
            if (speed_counter == 0)
            {
                ++phoneme_position;
                --frame_count;
            }
        }

        if (frame_count == 0)
            return;
        if (speed_counter == 0)
            speed_counter = ctx->speed;

        --ctx->frame_counter; // remaining length of the glottal pulse

        if (ctx->frame_counter == 0)
        {
            // glottal pulse finished, continue to next one
            pitch = ctx->pitches[phoneme_position];
            ctx->frame_counter = pitch;
            pitch = pitch - (pitch >> 2);
            glottal_pulse = pitch;

            // reset wave generators
            formant1Phase = 0;
            formant2Phase = 0;
            formant3Phase = 0;
            continue;
        }

        --glottal_pulse;

        if ((glottal_pulse != 0) || (ctx->sample_flags == 0))
        {
			// reset phases to match pulse
            formant1Phase += ctx->frequency1[phoneme_position];
            formant2Phase += ctx->frequency2[phoneme_position];
            formant3Phase += ctx->frequency3[phoneme_position];
            continue;
        }

        s_render_sample(ctx, &sample_position, phoneme_position);

        // After rendering sample, fetch the next glottal pulse length
        pitch = ctx->pitches[phoneme_position];
        ctx->frame_counter = pitch;
        pitch = pitch - (pitch >> 2);
        glottal_pulse = pitch;

        // reset the formant wave generators to keep them in sync with the glottal pulse
        formant1Phase = 0;
        formant2Phase = 0;
        formant3Phase = 0;
    }
}


// Create a rising or falling inflection 30 frames prior to index X.
// A rising inflection is used for questions, and a falling inflection is used for statements.
//
// (The above description borrowed from s-macke/SAM)

void s_add_inflection(SAMSON_context* ctx, int32_t frame_count, int32_t punctuation_frame_position)
{
    int32_t frame_index;
    uint8_t pitch_value;
    int32_t punctuation_position;

    // store the location of the punctuation
    ctx->current_phoneme_position = punctuation_frame_position;
    punctuation_position = punctuation_frame_position;

    // backup 30 frames
    frame_index = (punctuation_position >= SAMSON_INFLECTION_FRAME_LOOKBACK) ? (punctuation_position - SAMSON_INFLECTION_FRAME_LOOKBACK) : 0;

    // Skip over any invalid pitch values (127)
    while (frame_index < punctuation_position && frame_index < SAMSON_RENDER_FRAME_SIZE && ctx->pitches[frame_index] == SAMSON_INVALID_PITCH_VALUE)
        ++frame_index;

    // If we couldn't find a valid pitch value, don't apply inflection
    if (frame_index >= punctuation_position || frame_index >= SAMSON_RENDER_FRAME_SIZE)
        return;

    pitch_value = ctx->pitches[frame_index];

    while (frame_index < ctx->current_phoneme_position && frame_index < SAMSON_RENDER_FRAME_SIZE)
    {
        pitch_value += frame_count;  // inflection direction

        ctx->pitches[frame_index] = pitch_value;

        ++frame_index;

        if (frame_index >= ctx->current_phoneme_position)
            return;

        if (frame_index >= SAMSON_RENDER_FRAME_SIZE)
            return;
    }
}


// SAM (SAMSON) voice can be altered by changing the frequencies of the
// mouth formant (F1) and the throat formant (F2). Only the voiced
// phonemes (5-29 and 48-53) are altered.
//
// (The above description borrowed from s-macke/SAM)

void SAMSON_render_set_mouth_throat(SAMSON_context* ctx, uint8_t mouth, uint8_t throat)
{
    uint8_t initial_frequency;
    uint8_t new_frequency = 0;

    // tables borrowed from s-macke/SAM:

    // mouth formants (F1) 5..29
    const uint8_t mouth_formants_5_29[30] = {
        0, 0, 0, 0, 0, 10,
        14, 19, 24, 27, 23, 21, 16, 20, 14, 18, 14, 18, 18,
        16, 13, 15, 11, 18, 14, 11, 9, 6, 6, 6 };

    // throat formants (F2) 5..29
    const uint8_t throat_formants_5_29[30] = {
        255, 255,
        255, 255, 255, 84, 73, 67, 63, 40, 44, 31, 37, 45, 73, 49,
        36, 30, 51, 37, 29, 69, 24, 50, 30, 24, 83, 46, 54, 86 };

    // there must be no zeros in these 2 tables
    // formant 1 frequencies (mouth) 48..53
    uint8_t mouth_formants48_53[6] = { 19, 27, 21, 27, 18, 13 };
    // formant 2 frequencies (throat) 48..53
    uint8_t throat_formants_48_53[6] = { 72, 39, 31, 43, 30, 34 };

    uint8_t pos;

    assert(SAMSON_PHONEME_DATA_SIZE == sizeof(SAMSON_render_freq1_data));
    assert(SAMSON_PHONEME_DATA_SIZE == sizeof(SAMSON_render_freq2_data));
    assert(SAMSON_PHONEME_DATA_SIZE == sizeof(SAMSON_render_freq3_data));
    assert(SAMSON_PHONEME_DATA_SIZE == sizeof(SAMSON_render_ampl1_data));
    assert(SAMSON_PHONEME_DATA_SIZE == sizeof(SAMSON_render_ampl2_data));
    assert(SAMSON_PHONEME_DATA_SIZE == sizeof(SAMSON_render_ampl3_data));
    memcpy(ctx->frequency1, SAMSON_render_freq1_data, SAMSON_PHONEME_DATA_SIZE);
    memcpy(ctx->frequency2, SAMSON_render_freq2_data, SAMSON_PHONEME_DATA_SIZE);
    memcpy(ctx->frequency3, SAMSON_render_freq3_data, SAMSON_PHONEME_DATA_SIZE);
    memcpy(ctx->amplitude1, SAMSON_render_ampl1_data, SAMSON_PHONEME_DATA_SIZE);
    memcpy(ctx->amplitude2, SAMSON_render_ampl2_data, SAMSON_PHONEME_DATA_SIZE);
    memcpy(ctx->amplitude3, SAMSON_render_ampl3_data, SAMSON_PHONEME_DATA_SIZE);
    memcpy(ctx->sampled_consonant_flag, SAMSON_render_sampled_consonant_flags, SAMSON_PHONEME_DATA_SIZE);

    // recalculate formant frequencies 5..29 for the mouth (F1) and throat (F2)
    pos = 5;
    while (pos != 30)
    {
        initial_frequency = mouth_formants_5_29[pos];
        if (initial_frequency != 0) new_frequency = s_scale_formant_frequency(mouth, initial_frequency);
        ctx->frequency1[pos] = new_frequency;

        initial_frequency = throat_formants_5_29[pos];
        if (initial_frequency != 0) new_frequency = s_scale_formant_frequency(throat, initial_frequency);
        ctx->frequency2[pos] = new_frequency;
        ++pos;
    }

    // recalculate formant frequencies 48..53
    pos = 48;
    uint8_t table_index = 0;
    while (pos != 54)
    {
        // F1 (mouth formant)
        initial_frequency = mouth_formants48_53[table_index];
        new_frequency = s_scale_formant_frequency(mouth, initial_frequency);
        ctx->frequency1[pos] = new_frequency;

        // F2 (throat formant)
        initial_frequency = throat_formants_48_53[table_index];
        new_frequency = s_scale_formant_frequency(throat, initial_frequency);
        ctx->frequency2[pos] = new_frequency;
        ++table_index;
        ++pos;
    }
}

uint8_t s_scale_formant_frequency(uint8_t multiplier, uint8_t multiplicand)
{
    uint16_t p = (uint16_t)multiplier * (uint16_t)multiplicand;
    return (uint8_t)(((p >> 8) << 1));
}
