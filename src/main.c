// SAMSON TTS Engine Command-Line Interface
//
// CLI frontend adapted/borrowed from s-macke/SAM

#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#include <stdint.h>

#include "samson.h"
#include "reciter.h"
#include "render.h"

#include "str.h"


#ifdef USESDL3
#include <SDL3/SDL.h>
#include <SDL3/SDL_audio.h>
#endif

static int32_t debug = 0;

void WriteWav(char* filename, uint8_t* buffer, int32_t bufferlength)
{
    FILE* file = fopen(filename, "wb");
    if (file == NULL) {
        return;
    }

    // RIFF header
    fwrite("RIFF", 4, 1, file);
    uint32_t filesize = (uint32_t)bufferlength + 12 + 16 + 8 - 8;
    fwrite(&filesize, 4, 1, file);
    fwrite("WAVE", 4, 1, file);

    // Format chunk
    fwrite("fmt ", 4, 1, file);
    uint32_t fmtlength = 16;
    fwrite(&fmtlength, 4, 1, file);
    uint16_t format = 1; // PCM
    fwrite(&format, 2, 1, file);
    uint16_t channels = 1;
    fwrite(&channels, 2, 1, file);
    uint32_t samplerate = 22050;
    fwrite(&samplerate, 4, 1, file);
    fwrite(&samplerate, 4, 1, file); // bytes/second
    uint16_t blockalign = 1;
    fwrite(&blockalign, 2, 1, file);
    uint16_t bitspersample = 8;
    fwrite(&bitspersample, 2, 1, file);

    // Data chunk
    fwrite("data", 4, 1, file);
    fwrite(&bufferlength, 4, 1, file);
    size_t written = fwrite(buffer, 1, (size_t)bufferlength, file);

    int closeFailed = fclose(file);
    if (written != (size_t)bufferlength || closeFailed != 0) {
        fprintf(stderr, "error: failed to write wav file '%s' (disk full or I/O error)\n", filename);
    }
}

void PrintUsage()
{
    printf("usage: samson [options] Word1 Word2 ....\n");
    printf("options\n");
    printf("    -phonetic         enters phonetic mode. (see below)\n");
    printf("    -pitch number        set pitch value (default=64)\n");
    printf("    -speed number        set speed value (default=72)\n");
    printf("    -throat number        set throat value (default=128)\n");
    printf("    -mouth number        set mouth value (default=128)\n");
    printf("    -wav filename        output to wav instead of libsdl\n");
    printf("    -sing            special treatment of pitch\n");
    printf("    -debug            print additional debug messages\n");
    printf("\n");

    printf("     VOWELS                            VOICED CONSONANTS    \n");
    printf("IY           f(ee)t                    R        red        \n");
    printf("IH           p(i)n                     L        allow        \n");
    printf("EH           beg                       W        away        \n");
    printf("AE           Sam                       W        whale        \n");
    printf("AA           pot                       Y        you        \n");
    printf("AH           b(u)dget                  M        Sam        \n");
    printf("AO           t(al)k                    N        man        \n");
    printf("OH           cone                      NX       so(ng)        \n");
    printf("UH           book                      B        bad        \n");
    printf("UX           l(oo)t                    D        dog        \n");
    printf("ER           bird                      G        again        \n");
    printf("AX           gall(o)n                  J        judge        \n");
    printf("IX           dig(i)t                   Z        zoo        \n");
    printf("                       ZH       plea(s)ure    \n");
    printf("   DIPHTHONGS                          V        seven        \n");
    printf("EY           m(a)de                    DH       (th)en        \n");
    printf("AY           h(igh)                        \n");
    printf("OY           boy                        \n");
    printf("AW           h(ow)                     UNVOICED CONSONANTS    \n");
    printf("OW           slow                      S         Sam        \n");
    printf("UW           crew                      Sh        fish        \n");
    printf("                                       F         fish        \n");
    printf("                                       TH        thin        \n");
    printf(" SPECIAL PHONEMES                      P         poke        \n");
    printf("UL           sett(le) (=AXL)           T         talk        \n");
    printf("UM           astron(omy) (=AXM)        K         cake        \n");
    printf("UN           functi(on) (=AXN)         CH        speech        \n");
    printf("Q            kitt-en (glottal stop)    /H        a(h)ead    \n");
}

#ifdef USESDL3

int32_t pos = 0;

void MixAudio(void* unused, uint8_t* stream, int32_t len)
{
    int32_t bufferpos = GetBufferLength();
    uint8_t* buffer = (uint8_t*)GetBuffer();
    int32_t i;
    if (pos >= bufferpos) {
        return;
    }
    if ((bufferpos - pos) < len) {
        len = (bufferpos - pos);
    }
    for (i = 0; i < len; i++) {
        stream[i] = buffer[pos];
        pos++;
    }
}

void OutputSound()
{
    int32_t bufferpos = GetBufferLength();
    bufferpos /= 50;
    SDL_AudioSpec fmt;

    fmt.freq = 22050;
    fmt.format = SDL_AUDIO_U8;
    fmt.channels = 1;
    fmt.samples = 2048;
    fmt.callback = MixAudio;
    fmt.userdata = NULL;

    SDL_AudioDeviceID device = SDL_OpenAudioDevice(NULL, 0, &fmt, NULL, 0);
    if (!device) {
        printf("Unable to open audio device: %s\n", SDL_GetError());
        exit(1);
    }

    SDL_PauseAudioDevice(device, 0);

    while (pos < bufferpos) {
        SDL_Delay(100);
    }

    SDL_CloseAudioDevice(device);
}

#else

void OutputSound() {}

#endif

int32_t main(int32_t argc, char** argv)
{
    int32_t i;
    int32_t phonetic = 0;

    int32_t set_singmode = -1;
    int32_t set_pitch = -1;
    int32_t set_speed = -1;
    int32_t set_mouth = -1;
    int32_t set_throat = -1;

    char* wavfilename = NULL;
    // text holds the words assembled from argv, before text-to-phoneme conversion.
    char text[SAMSON_MAX_TEXT];
    // phonemes holds the phoneme string: the reciter's output in text mode, or
    // the user-supplied phonetic notation directly in -phonetic mode.
    char phonemes[SAMSON_MAX_INPUT];

    for (i = 0; i < SAMSON_MAX_TEXT; i++) {
        text[i] = 0;
    }
    for (i = 0; i < SAMSON_MAX_INPUT; i++) {
        phonemes[i] = 0;
    }

    if (argc <= 1) {
        PrintUsage();
        return 1;
    }

    // Tracks how many characters we intended to append into text, so a
    // difference from the actual assembled length means words were dropped.
    size_t desired_text_len = 0;

    i = 1;
    while (i < argc) {
        if (argv[i][0] != '-') {
            desired_text_len += strlen(argv[i]) + 1;  // word plus one separating space
            strncat_s(text, sizeof(text), argv[i], _TRUNCATE);
            strncat_s(text, sizeof(text), " ", _TRUNCATE);
        }
        else {
            if (strcmp(&argv[i][1], "wav") == 0) {
                // Options with a value need one more argument.
                if (i + 1 >= argc) {
                    PrintUsage();
                    return 1;
                }
                wavfilename = argv[i + 1];
                i++;
            }
            else if (strcmp(&argv[i][1], "sing") == 0) {
                set_singmode = 1;
            }
            else if (strcmp(&argv[i][1], "phonetic") == 0) {
                phonetic = 1;
            }
            else if (strcmp(&argv[i][1], "debug") == 0) {
                debug = 1;
            }
            else if (strcmp(&argv[i][1], "pitch") == 0) {
                if (i + 1 >= argc) {
                    PrintUsage();
                    return 1;
                }
                set_pitch = atoi(argv[i + 1]);
                i++;
            }
            else if (strcmp(&argv[i][1], "speed") == 0) {
                if (i + 1 >= argc) {
                    PrintUsage();
                    return 1;
                }
                set_speed = atoi(argv[i + 1]);
                i++;
            }
            else if (strcmp(&argv[i][1], "mouth") == 0) {
                if (i + 1 >= argc) {
                    PrintUsage();
                    return 1;
                }
                set_mouth = atoi(argv[i + 1]);
                i++;
            }
            else if (strcmp(&argv[i][1], "throat") == 0) {
                if (i + 1 >= argc) {
                    PrintUsage();
                    return 1;
                }
                set_throat = atoi(argv[i + 1]);
                i++;
            }
            else {
                PrintUsage();
                return 1;
            }
        }
        i++;
    } // while

    // A shorter assembled length than intended means words were dropped.
    size_t actual_text_len = strnlen_s(text, sizeof(text));
    if (actual_text_len < desired_text_len) {
        fprintf(stderr, "warning: input text exceeds SAMSON_MAX_TEXT (%d) characters; %zu characters dropped\n",
                SAMSON_MAX_TEXT, desired_text_len - actual_text_len);
    }

    // Convert text to uppercase
    for (i = 0; text[i] != 0; i++) {
        text[i] = (char)toupper((unsigned char)text[i]);
    }

    if (debug) {
        if (phonetic) {
            printf("phonetic input: %s\n", text);
        }
        else {
            printf("text input: %s\n", text);
        }
    }

    if (!phonetic) {
        // Ensure there's room for the "[" marker
        size_t current_len = strlen(text);
        if (debug) {
            printf("text input: %s\n", text);
            printf("Input length before '[': %zu\n", current_len);
            printf("First 50 chars of input buffer (hex): ");
            for (size_t j = 0; j < 50 && j < current_len; j++) {
                printf("%02X ", (unsigned char)text[j]);
            }
            printf("\n");
        }
        if (current_len < SAMSON_MAX_TEXT - 2) {
            strncat_s(text, sizeof(text), "[", _TRUNCATE);
        } else {
            // Truncate to make room for "[" marker
            text[SAMSON_MAX_TEXT - 3] = 0;
            strcat_s(text, sizeof(text), "[");
        }
        if (debug) {
            size_t len = strlen(text);
            printf("Input length after '[': %zu\n", len);
            printf("Last 5 chars: ");
            // Start at 0 when the input is shorter than 5 bytes.
            for (size_t j = (len > 5) ? len - 5 : 0; j < len; j++) {
                printf("%02X ", (unsigned char)text[j]);
            }
            printf("\n");
        }
        // Create temporary context for text-to-phoneme conversion
        SAMSON_context* tempCtx = SAMSON_create_context();
        if (!tempCtx) {
            return 1;
        }
        if (debug) {
            SAMSON_set_debug(tempCtx, 1);
        }

        int reciter_rc = SAMSON_reciter_text_to_phonemes(tempCtx, (const uint8_t*)text, (uint8_t*)phonemes, sizeof(phonemes));
        if (!reciter_rc) {
            SAMSON_destroy_context(tempCtx);
            return 1;
        }
        if (reciter_rc == 2) {
            fprintf(stderr, "warning: phoneme output exceeds SAMSON_MAX_INPUT (%d) characters; speech was shortened\n",
                    SAMSON_MAX_INPUT);
        }

        SAMSON_destroy_context(tempCtx);

        if (debug) {
            printf("After TextToPhonemes, first 100 chars of phoneme buffer (hex): ");
            for (int j = 0; j < 100 && j < SAMSON_MAX_INPUT; j++) {
                printf("%02X ", (unsigned char)phonemes[j]);
                if ((j + 1) % 20 == 0) printf("\n");
            }
            printf("\n");
        }

        if (debug) {
            printf("phonetic input: %s\n", phonemes);
            printf("phonetic input (hex): ");
            for (int j = 0; j < 20 && phonemes[j] != 0; j++) {
                printf("%02X ", (unsigned char)phonemes[j]);
            }
            printf("\n");
        }
    }
    else {
        // -phonetic mode: the user's phonetic notation goes straight into
        // phonemes, bounded to SAMSON_MAX_INPUT.
        strncat_s(phonemes, sizeof(phonemes), text, _TRUNCATE);
        strncat_s(phonemes, sizeof(phonemes), "\x9b", _TRUNCATE);
    }

#ifdef USESDL3
    if (SDL_Initialize(NULL) < 0) {
        printf("Unable to initialize SDL: %s\n", SDL_GetError());
        exit(1);
    }
    atexit(SDL_Cleanup);
#endif

    SAMSON_context* ctx = SAMSON_create_context();
    if (!ctx) {
        return 1;
    }

    if (debug) {
        SAMSON_set_debug(ctx, 1);
    }

    SAMSON_set_input(ctx, phonemes);

    if (set_singmode > 0) {
        SAMSON_set_singmode(ctx, set_singmode);
    }
    if (set_pitch >= 0) {
        SAMSON_set_pitch(ctx, set_pitch);
    }
    if (set_speed >= 0) {
        SAMSON_set_speed(ctx, set_speed);
    }
    if (set_mouth >= 0) {
        SAMSON_set_mouth(ctx, set_mouth);
    }
    if (set_throat >= 0) {
        SAMSON_set_throat(ctx, set_throat);
    }

    if (!SAMSON_main(ctx)) {
        SAMSON_destroy_context(ctx);
        PrintUsage();
        return 1;
    }

    int32_t buffer_length = SAMSON_get_buffer_length(ctx);

    if (SAMSON_get_audio_truncated(ctx)) {
        fprintf(stderr, "warning: audio output exceeds SAMSON_BUFFER_MAX_SAMPLES (%d seconds); speech was cut short\n",
                SAMSON_BUFFER_MAX_SAMPLES / SAMSON_SAMPLE_RATE);
    }

    if (wavfilename != NULL) {
        if (buffer_length > 0) {
            WriteWav(wavfilename, SAMSON_get_buffer(ctx), buffer_length / 50);
        }
    }
    else {
        OutputSound();
    }

    SAMSON_destroy_context(ctx);

    return 0;
}
