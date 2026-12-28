// debug.c - Debug output functions implementation for SAMSON TTS engine
//
// Debug formatting borrowed from s-macke/SAM

#include <stdio.h>
#include <stdint.h>
#include "samson.h"
#include "reciter.h"
#include "debug.h"

// samson.inl
extern uint8_t samson_sign_input_table1[];
extern uint8_t samson_sign_input_table2[];

void SAMSON_debug_print_phonemes(const uint8_t* phonemeindex, const uint8_t* phonemeLength, const uint8_t* stress)
{
    int32_t i = 0;
    printf("===========================================\n");
    printf("Internal Phoneme presentation:\n\n");
    printf(" idx    phoneme  length  stress\n");
    printf("------------------------------\n");

    while ((i < 255) && (phonemeindex[i] != 255))
    {
        if (phonemeindex[i] < 81)
        {
            printf(" %3i      %c%c      %3i       %i\n",
                phonemeindex[i],
                samson_sign_input_table1[phonemeindex[i]],
                samson_sign_input_table2[phonemeindex[i]],
                phonemeLength[i],
                stress[i]);
        }
        else
        {
            printf(" %3i      ??      %3i       %i\n",
                phonemeindex[i],
                phonemeLength[i],
                stress[i]);
        }
        i++;
    }
    printf("===========================================\n");
    printf("\n");
}

void SAMSON_debug_print_output(
    const uint8_t* flag,
    const uint8_t* f1,
    const uint8_t* f2,
    const uint8_t* f3,
    const uint8_t* a1,
    const uint8_t* a2,
    const uint8_t* a3,
    const uint8_t* p)
{
    printf("===========================================\n");
    printf("Final data for speech output:\n\n");
    int32_t i = 0;
    printf(" flags ampl1 freq1 ampl2 freq2 ampl3 freq3 pitch\n");
    printf("------------------------------------------------\n");
    while (i < 255)
    {
        printf("%5i %5i %5i %5i %5i %5i %5i %5i\n",
            flag[i], a1[i], f1[i],
            a2[i], f2[i], a3[i],
            f3[i], p[i]);
        i++;
    }
    printf("===========================================\n");
}

void SAMSON_debug_print_rule(const uint8_t* rulesArray, size_t rulesLength, int32_t offset)
{
    int32_t i = 1;
    uint8_t ruleByte = 0;
    printf("Applying rule: ");
    do
    {
        ruleByte = SAMSON_reciter_get_rule(rulesArray, rulesLength, (uint16_t)offset, (uint8_t)i);
        if (ruleByte == 0)
            break;  // past the end of the table
        if ((ruleByte & 127) == '=')
            printf(" -> ");
        else
            printf("%c", ruleByte & 127);
        i++;
    } while ((ruleByte & 128) == 0 && i < 256);  // offset is a byte, so stop before it wraps
    printf("\n");
}
