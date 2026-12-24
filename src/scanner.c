/**************************************************************************
 *
 * Copyright (c) 2024, 2025 Stefan Möding
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 **************************************************************************/

#include <stdlib.h>
#include <string.h>

#include "tree_sitter/alloc.h"
#include "tree_sitter/array.h"
#include "tree_sitter/parser.h"

/**
 * The tokens that this scanner will detect. The order must be the same as
 * defined in the 'externals' field in the grammar.
 */

enum TokenType {
    DOCUMENT_STRUCTURE_COMMENT,
    LITERAL_STRING,
    HEXADECIMAL_STRING,
    BASE85_STRING,
    NUMERIC,
    ARRAY_START,
    DICTIONARY_START,
};

/**
 * The state of the scanner to keep track of the level of parentheses when
 * a literal string is scanned.
 */

typedef struct ScannerState {
    int paren_level;
} ScannerState;

/**
 * PostScript white space, including the NUL and Ctrl-D bytes of printer jobs.
 */

static bool is_space(int32_t ch) {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\f' || ch == '\v' || ch == 0 || ch == 4;
}

static bool is_digit(int32_t ch) { return ch >= '0' && ch <= '9'; }

/**
 * Skip over all following white space. Returns whether the next character
 * starts a line; a bare carriage return or a form feed ends one too.
 */

static bool skip_whitespace(TSLexer *lexer) {
    int32_t last = -1;

    while ((!lexer->eof(lexer)) && (is_space(lexer->lookahead))) {
        last = lexer->lookahead;
        lexer->advance(lexer, true);
    }

    // get_column walks back to the start of the line, so ask only for a '%'.
    if (lexer->lookahead != '%')
        return false;

    // A Ctrl-D ahead of the header does not take it off the start of the line.
    return last == '\r' || last == '\n' || last == '\f' || last == 4 || lexer->get_column(lexer) == 0;
}

/**
 * Test for a delimiting character.
 */

static bool isdelimiter(int32_t ch) {
    switch (ch) {
    case '%':
    case '/':
    case '(':
    case ')':
    case '[':
    case ']':
    case '{':
    case '}':
    case '<':
    case '>':
        return true;
    default:
        return is_space(ch);
    }
}

/**
 * Scan a structure comment. The lexer is on a '%' at the start of a line.
 */

static bool document_structure_comment(TSLexer *lexer) {
    bool found_dsc = false;

    lexer->advance(lexer, false);

    if (lexer->lookahead == '!') {
        found_dsc = true;
    } else if (lexer->lookahead == '%') {
        lexer->advance(lexer, false);
        found_dsc = (lexer->lookahead == '+') || (lexer->lookahead == '?') ||
                    (lexer->lookahead >= 'A' && lexer->lookahead <= 'Z');
    }

    // Skip until the end of the line is reached.
    while (found_dsc && (!lexer->eof(lexer)) && (lexer->lookahead != '\r') && (lexer->lookahead != '\n') &&
           (lexer->lookahead != '\f')) {
        lexer->advance(lexer, false);
    }

    return found_dsc;
}

/**
 * Scan for a literal string. Balanced parenthesis are not special in
 * a string so we need to keep track of them. A backslash starts an escape
 * sequence which is handled by the normal grammar.
 */

static bool literal_string(TSLexer *lexer, ScannerState *state) {
    for (bool has_content = false;; has_content = true) {
        // We are done if the end of file is reached
        if (lexer->eof(lexer))
            return false;

        switch (lexer->lookahead) {
        case U'\\':
            return has_content;
            break;

        case U'(':
            state->paren_level++; // balanced parenthesis are allowed in a string
            break;

        case U')':
            if (state->paren_level == 0)
                return has_content;
            state->paren_level--;
            break;

        default:
            break;
        }

        lexer->advance(lexer, false);
    }
}

/**
 * Scan for a hexadecimal string.
 */

static bool hexadecimal_string(TSLexer *lexer) {
    bool has_content = false;

    while ((!lexer->eof(lexer)) && (is_digit(lexer->lookahead) || (lexer->lookahead >= 'a' && lexer->lookahead <= 'f') ||
                                   (lexer->lookahead >= 'A' && lexer->lookahead <= 'F'))) {
        lexer->advance(lexer, false);
        has_content = true;
    }

    return has_content;
}

/**
 * Scan for a Base85/ASCII85 string. The valid code points go from 33 (!) to
 * 117 (u) and also 122 (z) indicating four zeros.
 */

static bool base85_string(TSLexer *lexer) {
    for (bool has_content = false;; has_content = true) {
        // We are done if the end of file is reached
        if (lexer->eof(lexer))
            return false;

        if ((lexer->lookahead != 122) && ((lexer->lookahead < 33) || (lexer->lookahead > 117)))
            return has_content;

        lexer->advance(lexer, false);
    }
}

/**
 * Consume a run of digits valid in the given base and return its length.
 */

static unsigned digits(TSLexer *lexer, unsigned base) {
    unsigned count = 0;

    for (;; count++) {
        int32_t ch = lexer->lookahead;
        unsigned value;

        if (is_digit(ch))
            value = ch - '0';
        else if (ch >= 'a' && ch <= 'z')
            value = ch - 'a' + 10;
        else if (ch >= 'A' && ch <= 'Z')
            value = ch - 'A' + 10;
        else
            return count;

        if (value >= base)
            return count;

        lexer->advance(lexer, false);
    }
}

static bool at_delimiter(TSLexer *lexer) { return lexer->eof(lexer) || isdelimiter(lexer->lookahead); }

/**
 * Scan for an integer, real or radix number. Anything else is a name, so the
 * number must reach a delimiter.
 */

static bool numeric(TSLexer *lexer) {
    bool has_sign = false;
    unsigned base = 0;
    unsigned count = 0;

    if ((lexer->lookahead == '+') || (lexer->lookahead == '-')) {
        lexer->advance(lexer, false);
        has_sign = true;
    }

    while (is_digit(lexer->lookahead)) {
        if (base <= 36)
            base = (base * 10) + (lexer->lookahead - '0');
        lexer->advance(lexer, false);
        count++;
    }

    if (lexer->lookahead == '#') {
        if (has_sign || (count == 0) || (base < 2) || (base > 36))
            return false;
        lexer->advance(lexer, false);
        return (digits(lexer, base) > 0) && at_delimiter(lexer);
    }

    if (lexer->lookahead == '.') {
        lexer->advance(lexer, false);
        count += digits(lexer, 10);
    }

    if (count == 0)
        return false;

    if ((lexer->lookahead == 'e') || (lexer->lookahead == 'E')) {
        lexer->advance(lexer, false);
        if ((lexer->lookahead == '+') || (lexer->lookahead == '-'))
            lexer->advance(lexer, false);
        if (digits(lexer, 10) == 0)
            return false;
    }

    return at_delimiter(lexer);
}

/**
 * Skip a literal string, the lexer being on its opening parenthesis.
 */

static void skip_string(TSLexer *lexer) {
    unsigned depth = 0;

    while (!lexer->eof(lexer)) {
        int32_t ch = lexer->lookahead;
        lexer->advance(lexer, false);

        if (ch == '\\' && !lexer->eof(lexer))
            lexer->advance(lexer, false);
        else if (ch == '(')
            depth++;
        else if (ch == ')' && --depth == 0)
            return;
    }
}

static void skip_past(TSLexer *lexer, int32_t end) {
    while (!lexer->eof(lexer) && lexer->lookahead != end)
        lexer->advance(lexer, false);
}

/**
 * Consume a name and report whether it is `pdfmark`, which consumes a mark
 * that never gets a closing bracket.
 */

static bool is_pdfmark(TSLexer *lexer) {
    const char *word = "pdfmark";
    unsigned length = 0;
    bool match = true;

    for (; !at_delimiter(lexer); length++) {
        match = match && length < 7 && lexer->lookahead == word[length];
        lexer->advance(lexer, false);
    }

    return match && length == 7;
}

/**
 * Look ahead for the partner of an opening `[` or `<<` within the same
 * procedure. Brackets nest; `{ }` hide what they contain.
 */

static bool has_partner(TSLexer *lexer, bool dictionary) {
    unsigned braces = 0;
    unsigned brackets = 0;
    unsigned dictionaries = 0;

    while (!lexer->eof(lexer)) {
        int32_t ch = lexer->lookahead;

        if (is_space(ch)) {
            lexer->advance(lexer, false);
            continue;
        }

        if (!isdelimiter(ch)) {
            if (is_pdfmark(lexer) && braces == 0 && !dictionary && brackets == 0)
                return false;
            continue;
        }

        if (ch == '(') {
            skip_string(lexer);
            continue;
        }

        lexer->advance(lexer, false);

        switch (ch) {
        case '%':
            while (!lexer->eof(lexer) && lexer->lookahead != '\r' && lexer->lookahead != '\n' &&
                   lexer->lookahead != '\f')
                lexer->advance(lexer, false);
            break;
        case '{':
            braces++;
            break;
        case '}':
            if (braces == 0)
                return false;
            braces--;
            break;
        case '[':
            if (braces == 0)
                brackets++;
            break;
        case ']':
            if (braces > 0)
                break;
            if (brackets > 0)
                brackets--;
            else
                return !dictionary;
            break;
        case '<':
            if (lexer->lookahead == '<') {
                lexer->advance(lexer, false);
                if (braces == 0)
                    dictionaries++;
            } else {
                // A hexadecimal or ASCII85 string, the latter ending in `~>`.
                if (lexer->lookahead == '~') {
                    lexer->advance(lexer, false);
                    skip_past(lexer, '~');
                    if (!lexer->eof(lexer))
                        lexer->advance(lexer, false);
                }
                skip_past(lexer, '>');
                if (!lexer->eof(lexer))
                    lexer->advance(lexer, false);
            }
            break;
        case '>':
            if (lexer->lookahead != '>')
                break;
            lexer->advance(lexer, false);
            if (braces > 0)
                break;
            if (dictionaries > 0)
                dictionaries--;
            else if (dictionary && brackets == 0)
                return true;
            break;
        default:
            break;
        }
    }

    return false;
}

/**
 * The public interface used by the tree-sitter parser
 */

void *tree_sitter_postscript_external_scanner_create() {
    ScannerState *state = ts_malloc(sizeof(ScannerState));

    if (state) {
        state->paren_level = 0;
    }

    return state;
}

void tree_sitter_postscript_external_scanner_destroy(void *payload) {
    ScannerState *state = (ScannerState *)payload;

    if (state) {
        ts_free(state);
    }
}

unsigned tree_sitter_postscript_external_scanner_serialize(void *payload, char *buffer) {
    ScannerState *state = (ScannerState *)payload;
    unsigned length = 0; // total size of the serialized data in bytes
    unsigned objsiz;     // size of the current object to serialize

    // Serialize the scanner state. To prevent serialization of each struct
    // item we also include the bogus pointer to the array contents. The
    // pointer will be reset when the object is deserialized (see below).
    objsiz = sizeof(*state);
    memcpy(buffer, payload, objsiz);
    buffer += objsiz;
    length += objsiz;

    return length;
}

void tree_sitter_postscript_external_scanner_deserialize(void *payload, const char *buffer,
                                                         unsigned length) {
    ScannerState *state = (ScannerState *)payload;
    unsigned objsiz; // size of the current object to deserialize

    // Initialize the structure since the deserialization function will
    // sometimes also be called with length set to zero.
    state->paren_level = 0;

    // Deserialize the scanner state.
    if (length >= sizeof(ScannerState)) {
        objsiz = sizeof(ScannerState);
        memcpy(payload, buffer, objsiz);
        buffer += objsiz;
        length -= objsiz;
    }
}

bool tree_sitter_postscript_external_scanner_scan(void *payload, TSLexer *lexer,
                                                  const bool *valid_symbols) {
    ScannerState *state = (ScannerState *)payload;

    // White space and '%' are content inside a literal string. During error
    // recovery every token is valid, and a string cannot be told apart.
    if (valid_symbols[LITERAL_STRING] && !valid_symbols[NUMERIC]) {
        lexer->result_symbol = LITERAL_STRING;
        return literal_string(lexer, state);
    }

    bool line_start = skip_whitespace(lexer);

    if (lexer->eof(lexer))
        return false;

    // A comment that is not a structure comment is left to the internal lexer.
    if (lexer->lookahead == '%') {
        lexer->result_symbol = DOCUMENT_STRUCTURE_COMMENT;
        return line_start && valid_symbols[DOCUMENT_STRUCTURE_COMMENT] && document_structure_comment(lexer);
    }

    // Without a partner the mark is left to the internal lexer, as an operator.
    if (lexer->lookahead == '[' && valid_symbols[ARRAY_START]) {
        lexer->advance(lexer, false);
        lexer->mark_end(lexer);
        lexer->result_symbol = ARRAY_START;
        return has_partner(lexer, false);
    }

    if (lexer->lookahead == '<' && valid_symbols[DICTIONARY_START]) {
        lexer->advance(lexer, false);
        if (lexer->lookahead != '<')
            return false;
        lexer->advance(lexer, false);
        lexer->mark_end(lexer);
        lexer->result_symbol = DICTIONARY_START;
        return has_partner(lexer, true);
    }

    if (valid_symbols[HEXADECIMAL_STRING] && !valid_symbols[NUMERIC]) {
        lexer->result_symbol = HEXADECIMAL_STRING;
        return hexadecimal_string(lexer);
    }

    if (valid_symbols[BASE85_STRING] && !valid_symbols[NUMERIC]) {
        lexer->result_symbol = BASE85_STRING;
        return base85_string(lexer);
    }

    if (valid_symbols[NUMERIC]) {
        lexer->result_symbol = NUMERIC;
        return numeric(lexer);
    }

    return false;
}
