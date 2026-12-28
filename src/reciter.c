// reciter.c - Text-to-phoneme conversion implementation for SAMSON TTS engine
//
// Naval Research Laboratory (NRL) algorithm for English text-to-phoneme translation.
// Table data for NRL is in reciter.inl file, with the data being partially borrowed
// from s-macke/SAM, who reverse engineered the original tables from the SAM.

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "samson.h"
#include "reciter.h"
#include "reciter.inl"
#include "debug.h"

// Reads one byte of input_temp (the text copy). Returns 0 when the index is
// outside the buffer.
static uint8_t temp_at(const SAMSON_context* ctx, int32_t i)
{
    if (i < 0 || i >= SAMSON_MAX_TEXT)
        return 0;
    return (uint8_t)ctx->input_temp[i];
}

// Looks up the character flags for one byte. Masks off the high bit, which rule
// bytes use as a terminator. Returns 0 when the masked value has no table entry.
static uint8_t char_flags_of(uint8_t value)
{
    uint8_t masked = value & CHAR_FLAG_MASK;
    if (masked >= sizeof(SAMSON_reciter_char_flags))
        return 0;
    return SAMSON_reciter_char_flags[masked];
}

// Gets character flags for the previous character
// ctx: SAMSON context containing input_temp
// rightContextPos: Current position in input
// newPos: Pointer to store the new position (rightContextPos - 1)
// return: Character flags for the previous character
uint8_t SAMSON_reciter_get_prev_char_flags(SAMSON_context* ctx, int32_t rightContextPos, int32_t* newPos)
{
    int32_t prevPos = rightContextPos - 1;
    if (prevPos < 0 || prevPos >= SAMSON_MAX_TEXT)
    {
        *newPos = prevPos;
        return 0;
    }
    uint8_t character = temp_at(ctx, prevPos);
    *newPos = prevPos;
    return char_flags_of(character);
}

// Gets character flags for the next character
// ctx: SAMSON context containing input_temp
// leftContextPos: Current position in input
// newPos: Pointer to store the new position (leftContextPos + 1)
// return: Character flags for the next character
uint8_t SAMSON_reciter_get_next_char_flags(SAMSON_context* ctx, int32_t leftContextPos, int32_t* newPos)
{
    int32_t nextPos = leftContextPos + 1;
    if (nextPos < 0 || nextPos >= SAMSON_MAX_TEXT) {
        *newPos = nextPos;
        return 0;
    }
    uint8_t character = temp_at(ctx, nextPos);
    *newPos = nextPos;
    return char_flags_of(character);
}

uint8_t SAMSON_reciter_get_rule(const uint8_t* rulesArray, size_t rulesLength, uint16_t ruleAddress, uint8_t offset)
{
    size_t index = (size_t)ruleAddress + offset;
    if (index >= rulesLength)
        return 0;
    return rulesArray[index];
}

// Check if the right context of a rule matches.
// Returns the updated rightContextPos on success, or -1 on failure.
static int32_t SAMSON_reciter_check_right_context(SAMSON_context* ctx, const uint8_t* rulesArray, size_t rulesLength, uint16_t ruleAddress, uint8_t openParenPos, int32_t rightContextPos)
{
    uint8_t currentRule;
    uint8_t ruleOffset;
    uint8_t ruleChar;
    uint8_t charFlagsValue;
    int32_t newPos;
    
    // Hard stop only, not a real limit: ruleOffset (used here as openParenPos) is a
    // uint8_t (256 values) and rightContextPos is clamped to SAMSON_MAX_TEXT by
    // temp_at, so this pair of states is finite. Valid input matches or fails within
    // a handful of steps; this bound exists only to catch a future regression.
    const int32_t MAX_CONTEXT_STEPS = ((int32_t)UINT8_MAX + 1) * SAMSON_MAX_TEXT;
    int32_t loop_count = 0;

    while (1) {
        loop_count++;
        if (loop_count > MAX_CONTEXT_STEPS) {
            if (ctx->debug) printf("RECITER: right context match exceeded step bound\n");
            return -1;
        }

        openParenPos--;
        ruleOffset = openParenPos;
        ruleChar = SAMSON_reciter_get_rule(rulesArray, rulesLength, ruleAddress, ruleOffset);
        currentRule = ruleChar;

        // If high bit is set, we're done with right context
        if ((ruleChar & CHAR_FLAG_HIGH_BIT) != 0) {
            return rightContextPos;  // Success
        }

        uint8_t charTypeFlag = char_flags_of(ruleChar) & CHAR_FLAG_HIGH_BIT;
        if (charTypeFlag == 0) {
            // Special character matching
            if (currentRule == ' ') {
                // match_space_right
                charFlagsValue = SAMSON_reciter_get_prev_char_flags(ctx, rightContextPos, &newPos);
                if ((charFlagsValue & CHAR_FLAG_HIGH_BIT) != 0) return -1;  // Failed
                rightContextPos = newPos;
                continue;
            }
            if (currentRule == '#') {
                // match_vowel_right
                charFlagsValue = SAMSON_reciter_get_prev_char_flags(ctx, rightContextPos, &newPos);
                if ((charFlagsValue & CHAR_FLAG_VOWEL) != 0) {
                    rightContextPos = newPos;
                    continue;
                }
                return -1;  // Failed
            }
            if (currentRule == '.') {
                // match_voiced_consonant_right
                charFlagsValue = SAMSON_reciter_get_prev_char_flags(ctx, rightContextPos, &newPos);
                if ((charFlagsValue & CHAR_FLAG_VOICED) == 0) return -1;  // Failed
                rightContextPos = newPos;
                continue;
            }
            if (currentRule == '&') {
                // match_diphthong_right
                charFlagsValue = SAMSON_reciter_get_prev_char_flags(ctx, rightContextPos, &newPos);
                if ((charFlagsValue & CHAR_FLAG_DIPHTHONG) != 0) {
                    rightContextPos = newPos;
                    continue;
                }
                uint8_t prevChar = temp_at(ctx, newPos);
                if (prevChar != 'H') return -1;  // Failed (not 'H')
                newPos--;
                prevChar = temp_at(ctx, newPos);
                if ((prevChar == 'C') || (prevChar == 'S')) {  // 'C' or 'S'
                    rightContextPos = newPos;
                    continue;
                }
                return -1;  // Failed
            }
            if (currentRule == '@') {
                // match_consonant_right
                charFlagsValue = SAMSON_reciter_get_prev_char_flags(ctx, rightContextPos, &newPos);
                if ((charFlagsValue & CHAR_FLAG_CONSONANT) != 0) {
                    rightContextPos = newPos;
                    continue;
                }
                uint8_t prevChar = temp_at(ctx, newPos);
                if (prevChar != 'H') return -1;  // Failed (not 'H')
                newPos--;
                prevChar = temp_at(ctx, newPos);
                if ((prevChar != 'T') && (prevChar != 'C') && (prevChar != 'S')) return -1;  // Failed (not 'T', 'C', or 'S')
                rightContextPos = newPos;
                continue;
            }
            if (currentRule == '^') {
                // match_unvoiced_consonant_right
                charFlagsValue = SAMSON_reciter_get_prev_char_flags(ctx, rightContextPos, &newPos);
                if ((charFlagsValue & CHAR_FLAG_UNVOICED) == 0) return -1;  // Failed
                rightContextPos = newPos;
                continue;
            }
            if (currentRule == '+') {
                // match_front_vowel_right
                int32_t prevPos = rightContextPos - 1;
                uint8_t prevChar = temp_at(ctx, prevPos);
                if ((prevChar == 'E') || (prevChar == 'I') || (prevChar == 'Y')) {
                    rightContextPos = prevPos;
                    continue;
                }
                return -1;  // Failed
            }
            if (currentRule == ':') {
                // match_consonant_loop_right
                charFlagsValue = SAMSON_reciter_get_prev_char_flags(ctx, rightContextPos, &newPos);
                if ((charFlagsValue & CHAR_FLAG_UNVOICED) == 0) {
                    // Continue checking right context
                    continue;
                }
                rightContextPos = newPos;
                // Loop back to match more consonants
                openParenPos++;  // Undo the decrement to check this position again
                continue;
            }
            // Unknown special character
            return -1;  // Error
        }

        // Regular character matching
        int32_t prevPos = rightContextPos - 1;
        uint8_t prevChar = temp_at(ctx, prevPos);
        if (prevChar != currentRule) return -1;  // Failed
        rightContextPos = prevPos;
    }
}

// Check if the left context of a rule matches.
// Returns the updated leftContextPos on success, or -1 on failure.
static int32_t SAMSON_reciter_check_left_context(SAMSON_context* ctx, const uint8_t* rulesArray, size_t rulesLength, uint16_t ruleAddress, uint8_t closeParenPos, uint8_t equalsPos, int32_t leftContextPos)
{
    uint8_t currentRule;
    uint8_t ruleOffset;
    uint8_t ruleChar;
    uint8_t charFlagsValue;
    int32_t newPos;
    
    // Hard stop only, not a real limit: closeParenPos is a uint8_t (256 values) and
    // leftContextPos is clamped to SAMSON_MAX_TEXT by temp_at, so this pair of
    // states is finite. Valid input matches or fails within a handful of steps;
    // this bound exists only to catch a future regression.
    const int32_t MAX_CONTEXT_STEPS = ((int32_t)UINT8_MAX + 1) * SAMSON_MAX_TEXT;
    int32_t loop_count = 0;

    while (1) {
        loop_count++;
        if (loop_count > MAX_CONTEXT_STEPS) {
            if (ctx->debug) printf("RECITER: left context match exceeded step bound\n");
            return -1;
        }

        ruleOffset = closeParenPos + 1;

        // Check if we've reached the '=' sign
        if (ruleOffset == equalsPos) {
            return leftContextPos;  // Success - done with left context
        }

        closeParenPos = ruleOffset;
        ruleChar = SAMSON_reciter_get_rule(rulesArray, rulesLength, ruleAddress, ruleOffset);
        currentRule = ruleChar;
        uint8_t charTypeFlag = char_flags_of(ruleChar) & CHAR_FLAG_HIGH_BIT;

        if (charTypeFlag == 0) {
            // Special character matching
            if (currentRule == ' ') {
                // match_space_left
                charFlagsValue = SAMSON_reciter_get_next_char_flags(ctx, leftContextPos, &newPos);
                if ((charFlagsValue & CHAR_FLAG_HIGH_BIT) != 0) return -1;  // Failed
                leftContextPos = newPos;
                continue;
            }
            if (currentRule == '#') {
                // match_vowel_left
                charFlagsValue = SAMSON_reciter_get_next_char_flags(ctx, leftContextPos, &newPos);
                if ((charFlagsValue & CHAR_FLAG_VOWEL) != 0) {
                    leftContextPos = newPos;
                    continue;
                }
                return -1;  // Failed
            }
            if (currentRule == '.') {
                // match_voiced_consonant_left
                charFlagsValue = SAMSON_reciter_get_next_char_flags(ctx, leftContextPos, &newPos);
                if ((charFlagsValue & CHAR_FLAG_VOICED) == 0) return -1;  // Failed
                leftContextPos = newPos;
                continue;
            }
            if (currentRule == '&') {
                // match_diphthong_left
                charFlagsValue = SAMSON_reciter_get_next_char_flags(ctx, leftContextPos, &newPos);
                if ((charFlagsValue & CHAR_FLAG_DIPHTHONG) != 0) {
                    leftContextPos = newPos;
                    continue;
                }
                uint8_t nextChar = temp_at(ctx, newPos);
                if (nextChar != CHAR_H) return -1;  // Failed (not 'H')
                newPos++;
                nextChar = temp_at(ctx, newPos);
                if ((nextChar == CHAR_C) || (nextChar == CHAR_S)) {  // 'C' or 'S'
                    leftContextPos = newPos;
                    continue;
                }
                return -1;  // Failed
            }
            if (currentRule == '@') {
                // match_consonant_left
                charFlagsValue = SAMSON_reciter_get_next_char_flags(ctx, leftContextPos, &newPos);
                if ((charFlagsValue & CHAR_FLAG_CONSONANT) != 0) {
                    leftContextPos = newPos;
                    continue;
                }
                uint8_t nextChar = temp_at(ctx, newPos);
                if (nextChar != CHAR_H) return -1;  // Failed (not 'H')
                newPos++;
                nextChar = temp_at(ctx, newPos);
                if ((nextChar != CHAR_T) && (nextChar != CHAR_C) && (nextChar != CHAR_S)) return -1;  // Failed (not 'T', 'C', or 'S')
                leftContextPos = newPos;
                continue;
            }
            if (currentRule == '^') {
                // match_unvoiced_consonant_left
                charFlagsValue = SAMSON_reciter_get_next_char_flags(ctx, leftContextPos, &newPos);
                if ((charFlagsValue & CHAR_FLAG_UNVOICED) == 0) return -1;  // Failed
                leftContextPos = newPos;
                continue;
            }
            if (currentRule == '+') {
                // match_front_vowel_left
                int32_t nextPos = leftContextPos + 1;
                uint8_t nextChar = temp_at(ctx, nextPos);
                if ((nextChar == CHAR_E) || (nextChar == CHAR_I) || (nextChar == CHAR_Y)) {  // 'E', 'I', or 'Y'
                    leftContextPos = nextPos;
                    continue;
                }
                return -1;  // Failed
            }
            if (currentRule == ':') {
                // match_consonant_loop_left
                // leftContextPos advances by 1 each pass; get_next_char_flags returns
                // 0 once it leaves the SAMSON_MAX_TEXT buffer, which forces the break
                // below. So SAMSON_MAX_TEXT passes is a real, reachable-proof bound.
                int32_t inner_loop_count = 0;
                while (1) {
                    inner_loop_count++;
                    if (inner_loop_count > SAMSON_MAX_TEXT) {
                        if (ctx->debug) printf("RECITER: left context ':' loop exceeded buffer bound\n");
                        return -1;
                    }
                    charFlagsValue = SAMSON_reciter_get_next_char_flags(ctx, leftContextPos, &newPos);
                    if ((charFlagsValue & CHAR_FLAG_UNVOICED) == 0) break;  // Exit inner loop, continue outer loop
                    leftContextPos = newPos;
                }
                continue;
            }
            if (currentRule == '%') {
                // match_percent - complex suffix matching
                int32_t checkPos = leftContextPos + 1;
                uint8_t checkChar = temp_at(ctx, checkPos);

                if (checkChar != 'E') {
                    // check_ing_suffix
                    if (checkChar != CHAR_I) return -1;  // Not 'I'
                    checkPos++;
                    checkChar = temp_at(ctx, checkPos);
                    if (checkChar != CHAR_N) return -1;  // Not 'N'
                    checkPos++;
                    checkChar = temp_at(ctx, checkPos);
                    if (checkChar == CHAR_G) {  // 'G'
                        leftContextPos = checkPos;
                        continue;
                    }
                    return -1;  // Failed
                }

                // We have 'E'
                checkPos++;
                uint8_t lookaheadChar = temp_at(ctx, checkPos);
                checkPos--;
                uint8_t lookaheadFlags = char_flags_of(lookaheadChar) & CHAR_FLAG_HIGH_BIT;
                if (lookaheadFlags == 0) {
                    // advance_left_e
                    leftContextPos = checkPos;
                    continue;
                }

                checkPos++;
                checkChar = temp_at(ctx, checkPos);
                if (checkChar != 'R') {
                    // check_e_suffix
                    if ((checkChar == CHAR_S) || (checkChar == CHAR_D)) {  // 'S' or 'D'
                        leftContextPos = checkPos;
                        continue;
                    }
                    if (checkChar != CHAR_L) {  // Not 'L'
                        // check_ful_suffix
                        if (checkChar != CHAR_F) return -1;  // Not 'F'
                        checkPos++;
                        checkChar = temp_at(ctx, checkPos);
                        if (checkChar != CHAR_U) return -1;  // Not 'U'
                        checkPos++;
                        checkChar = temp_at(ctx, checkPos);
                        if (checkChar == CHAR_L) {  // 'L'
                            leftContextPos = checkPos;
                            continue;
                        }
                        return -1;  // Failed
                    }
                    // We have 'L'
                    checkPos++;
                    checkChar = temp_at(ctx, checkPos);
                    if (checkChar != CHAR_Y) return -1;  // Not 'Y'
                    leftContextPos = checkPos;
                    continue;
                }
                // We have 'R'
                leftContextPos = checkPos;
                continue;
            }
            // Unknown special character
            return -1;  // Error
        }

        // Regular character matching
        int32_t nextPos = leftContextPos + 1;
        uint8_t nextChar = temp_at(ctx, nextPos);
        if (nextChar != currentRule) return -1;  // Failed
        leftContextPos = nextPos;
    }
}

// Appends one phoneme byte to the caller's out buffer, which holds out_size bytes.
// Keeps one byte free for the end marker. Returns 0 when the buffer is full.
static int emit_output(uint8_t* out, size_t out_size, int32_t* outputPos, uint8_t value)
{
    if (out_size < 2)
        return 0;
    int32_t pos = *outputPos + 1;
    if (pos < 0 || (size_t)pos >= out_size - 1)
        return 0;
    out[pos] = value;
    *outputPos = pos;
    return 1;
}

// Writes the end marker after the last output byte. emit_output keeps room for it.
static void emit_end_marker(uint8_t* out, size_t out_size, int32_t outputPos)
{
    int32_t pos = outputPos + 1;
    if (pos >= 0 && (size_t)pos < out_size)
        out[pos] = PHONEME_OUTPUT_START;
}

int SAMSON_reciter_text_to_phonemes(SAMSON_context* ctx, const uint8_t* text, uint8_t* out, size_t out_size)
{
    const uint8_t debug = ctx->debug;

    int32_t outputPos;
    uint8_t currentRule;
    int32_t leftContextPos;
    int32_t rightContextPos;
    int32_t inputPos;
    int32_t ruleBase;
    uint16_t ruleAddress;         // offset into current rules array
    const uint8_t* currentRules;  // pointer to current rules array (rules or rules2)
    size_t currentRulesLength;    // size of the current rules array in bytes

    uint8_t equalsPos;            // position of '=' or current character
    uint8_t closeParenPos;        // position of ')'
    uint8_t openParenPos;         // position of '('

    ctx->input_temp[0] = CHAR_SPACE;

    // Make a copy of text, normalizing characters, into ctx->input_temp.
    int32_t tempIndex = 1;
    int32_t srcIndex = 0;

    // Copy until we hit the end marker or reach the text buffer limit
    while (srcIndex < SAMSON_MAX_TEXT - 1 && text[srcIndex] != 0 && text[srcIndex] != INPUT_END_MARKER)
    {
        uint8_t charValue = text[srcIndex] & CHAR_FLAG_MASK;
        if (charValue >= CHAR_THRESHOLD_HIGH) charValue = charValue & CHAR_MASK_HIGH;
        else if (charValue >= CHAR_THRESHOLD_MID) charValue = charValue & CHAR_MASK_MID;

        ctx->input_temp[tempIndex] = charValue;
        tempIndex++;
        srcIndex++;
    }

    // Ensure we have the end marker
    if (tempIndex < SAMSON_MAX_TEXT) {
        ctx->input_temp[tempIndex] = RECITER_END_MARKER;
    }
    ruleBase = INITIAL_RULE_BASE;

    // Main processing
    while (1)
    {
        outputPos = -1;  // Will increment to 0 on first output

        // Character processing
        while (1)
        {
            ruleBase++;
            if (ruleBase >= SAMSON_MAX_TEXT) {
                // ruleBase increases by at least 1 every pass, so this is the real
                // bound: the whole text buffer was scanned without a '[' terminator.
                if (debug) printf("RECITER: reached end of input buffer without terminator\n");
                return 0;
            }
            uint8_t currentChar = temp_at(ctx, ruleBase);

            // Check for '[' FIRST, before any other processing
            if (currentChar == '[')
            {
                emit_end_marker(out, out_size, outputPos);
                return 1;
            }

            equalsPos = currentChar;

            // Check for '.' not followed by a number
            if (currentChar == '.') {
                uint8_t nextChar = temp_at(ctx, ruleBase + 1);
                uint8_t nextCharFlags = char_flags_of(nextChar) & CHAR_FLAG_NUMERIC;
                if (nextCharFlags == 0) {
                    if (!emit_output(out, out_size, &outputPos, '.')) {
                        emit_end_marker(out, out_size, outputPos);
                        return 2;  // success, but phoneme output truncated
                    }
                    continue;
                }
            }

            // Get character flags
            uint8_t charFlagsValue = char_flags_of(currentChar);
            currentRule = charFlagsValue;

            // Check if this is a ruleset2 character
            if ((charFlagsValue & CHAR_FLAG_RULESET2) != 0)
            {
                currentRules = SAMSON_reciter_replacement_rules;
                currentRulesLength = sizeof(SAMSON_reciter_replacement_rules);
                ruleAddress = 0;
                // Continue to find_next_rule logic below
            }
            else if (charFlagsValue == 0) {
                // No rule for this character - output space
                ctx->input_temp[ruleBase] = ' ';
                if (!emit_output(out, out_size, &outputPos, CHAR_SPACE)) {
                    // buffer_full
                    emit_end_marker(out, out_size, outputPos);
                    return 2;  // success, but phoneme output truncated
                }
                continue;
            }
            else {
                if ((currentRule & CHAR_FLAG_HIGH_BIT) == 0)
                {
                    if (debug) printf("RECITER: char flags entry missing high bit\n");
                    return 0;
                }

                uint8_t charOffset = equalsPos - 'A';
                currentRules = SAMSON_reciter_context_rules;
                currentRulesLength = sizeof(SAMSON_reciter_context_rules);
                ruleAddress = SAMSON_reciter_context_rules_offsets[charOffset];
            }

            int ruleMatched = 0;

            // ruleAddress advances on every attempt below and the search now stops at
            // the end of the rules table, so the table length is the real bound on
            // how many rules can be tried; no separate attempt counter is needed.
            while (!ruleMatched) {
                uint8_t ruleOffset = 0;
                uint8_t rule;
                do
                {
                    ruleAddress += 1;
                    if (ruleAddress >= currentRulesLength) {
                        // Ran off the end of the rules table: no matching rule exists.
                        if (debug) printf("RECITER: no rule found before end of rules table\n");
                        return 0;
                    }
                    rule = SAMSON_reciter_get_rule(currentRules, currentRulesLength, ruleAddress, ruleOffset);
                } while ((rule & CHAR_FLAG_HIGH_BIT) == 0);
                ruleOffset++;

                // Find '('. ruleOffset is a uint8_t that increases every pass, so
                // "> 250" is a real bound, not an arbitrary cap. A read past
                // currentRulesLength returns 0 from SAMSON_reciter_get_rule (never
                // '('), so it just keeps advancing ruleOffset until this bound trips.
                while (1)
                {
                    if (ruleOffset > 250) {
                        if (debug) printf("RECITER: no '(' found in rule\n");
                        return 0;
                    }
                    rule = SAMSON_reciter_get_rule(currentRules, currentRulesLength, ruleAddress, ruleOffset);
                    if (rule == '(') break;
                    ruleOffset++;
                    if (ruleOffset == 0) {  // Wrapped around
                        if (debug) printf("RECITER: ruleOffset wrapped searching for '('\n");
                        return 0;
                    }
                }
                openParenPos = ruleOffset;

                // Find ')'. Same reasoning as above: a read past the table end
                // returns 0 (never ')'), so ruleOffset > 250 is what terminates it.
                do
                {
                    if (ruleOffset > 250) {
                        if (debug) printf("RECITER: no ')' found in rule\n");
                        return 0;
                    }
                    ruleOffset++;
                    if (ruleOffset == 0) {  // Wrapped around
                        if (debug) printf("RECITER: ruleOffset wrapped searching for ')'\n");
                        return 0;
                    }
                    rule = SAMSON_reciter_get_rule(currentRules, currentRulesLength, ruleAddress, ruleOffset);
                } while (rule != ')');
                closeParenPos = ruleOffset;

                // Find '='. Same reasoning: a read past the table end returns 0
                // (never '='), so ruleOffset > 250 is what terminates it.
                do
                {
                    if (ruleOffset > 250) {
                        if (debug) printf("RECITER: no '=' found in rule\n");
                        return 0;
                    }
                    ruleOffset++;
                    if (ruleOffset == 0) {  // Wrapped around
                        if (debug) printf("RECITER: ruleOffset wrapped searching for '='\n");
                        return 0;
                    }
                    rule = SAMSON_reciter_get_rule(currentRules, currentRulesLength, ruleAddress, ruleOffset);
                    rule = rule & CHAR_FLAG_MASK;
                } while (rule != '=');
                equalsPos = ruleOffset;

                inputPos = ruleBase;

                ruleOffset = openParenPos;
                ruleOffset++;
                int bracketMatched = 1;

                while (1)
                {
                    currentRule = temp_at(ctx, inputPos);
                    uint8_t ruleChar = SAMSON_reciter_get_rule(currentRules, currentRulesLength, ruleAddress, ruleOffset);
                    if (ruleChar != currentRule) {
                        bracketMatched = 0;
                        break;  // Try next rule
                    }
                    ruleOffset++;
                    if (ruleOffset == closeParenPos) break;
                    inputPos++;
                }

                if (!bracketMatched) {
                    continue;  // Try next rule
                }

                rightContextPos = ruleBase;

                rightContextPos = SAMSON_reciter_check_right_context(ctx, currentRules, currentRulesLength, ruleAddress, openParenPos, rightContextPos);
                if (rightContextPos == -1) {
                    continue;  // Try next rule
                }

                leftContextPos = inputPos;

                leftContextPos = SAMSON_reciter_check_left_context(ctx, currentRules, currentRulesLength, ruleAddress, closeParenPos, equalsPos, leftContextPos);
                if (leftContextPos == -1) {
                    continue;  // Try next rule
                }

                // Math on both contexts -> output
                ruleMatched = 1;

                ruleOffset = equalsPos;
                ruleBase = inputPos;

                if (debug)
                    SAMSON_debug_print_rule(currentRules, currentRulesLength, ruleAddress);

                while (1)
                {
                    uint8_t rule = SAMSON_reciter_get_rule(currentRules, currentRulesLength, ruleAddress, ruleOffset);
                    currentRule = rule;
                    uint8_t outputChar = rule & CHAR_FLAG_MASK;
                    if (outputChar != '=')
                    {
                        if (!emit_output(out, out_size, &outputPos, outputChar)) {
                            emit_end_marker(out, out_size, outputPos);
                            return 2;  // success, but phoneme output truncated
                        }
                    }

                    if ((currentRule & CHAR_FLAG_HIGH_BIT) == 0)
                    {
                        ruleOffset++;
                    }
                    else
                    {
                        break;  // Done with this rule
                    }
                }
            }
        }
    }

    return 0;  // Not expected to reach this
}
