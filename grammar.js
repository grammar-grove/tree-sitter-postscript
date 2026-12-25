/**************************************************************************
 *
 * Copyright (c) 2024 Stefan Möding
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
 */

module.exports = grammar({
  name: "postscript",

  // ~keep NUL and Ctrl-D are job-control bytes that surround many printer files.
  extras: ($) => [$.comment, $.job_control, /[\s\x00\x04]/],

  externals: ($) => [
    $.document_structure_comment,
    $.literal_string,
    $.hexadecimal_string,
    $.base85_string,
    $.numeric,
    $._array_start,
    $._dictionary_start,
    $._unpaired_mark,
    $._eexec_data,
    $.data,
  ],

  rules: {
    document: ($) => repeat(choice($.document_structure_comment, $._element)),

    _element: ($) =>
      choice(
        $.string,
        $.numeric,
        $.array,
        $.procedure,
        $.dictionary,
        $.operator,
        alias($._mark, $.operator),
        $.literal,
        $._eexec,
        $.data,
      ),

    // ~keep What follows `eexec` in a Type 1 font is encrypted and is not PostScript text.
    _eexec: ($) => prec.right(seq(alias("eexec", $.operator), optional(alias($._eexec_data, $.data)))),

    // ~keep `[`, `]`, `<<` and `>>` are ordinary operators: `{ [ } bind`, `{ ] } forall` and
    // ~keep `[ ... pdfmark` are legal. The scanner looks ahead for the partner: a balanced pair is a
    // ~keep composite object, a lone mark an operator. A closing mark always closes the open composite.
    array: ($) => seq(alias($._array_start, "["), repeat($._element), "]"),
    procedure: ($) => seq("{", repeat($._element), "}"),
    dictionary: ($) => seq(alias($._dictionary_start, "<<"), repeat($._element), ">>"),

    _mark: ($) => prec(-1, choice("[", "]", "<<", ">>", $._unpaired_mark)),

    // ~keep A name is any run of regular characters: everything but white space and delimiters.
    operator: (_) => /[^ \t\r\n\f\x00\x04()<>\[\]{}\/%]+/,
    // ~keep Modified by tree-sitter-language-pack (see NOTICE): upstream lexed the
    // ~keep literal as one token; the `name` child is the name without its leading slash.
    literal: ($) =>
      seq(
        /\/\/?/,
        optional(field("name", alias(token.immediate(prec(1, /[^ \t\r\n\f\x00\x04()<>\[\]{}\/%]+/)), $.name))),
      ),

    string: ($) =>
      choice(
        seq("(", repeat(choice($.literal_string, $.escape_sequence)), ")"),
        seq("<", repeat($.hexadecimal_string), ">"),
        seq("<~", repeat($.base85_string), "~>"),
      ),

    escape_sequence: (_) => choice(/\\[0-9]{1,3}/, /\\[^0-9]/),

    comment: (_) => /%[^\r\n\f]*/,

    // ~keep The PJL wrapper of a printer job: the universal exit sequence and the commands that follow it.
    job_control: (_) => /\x1b%-12345X([ \t\r\n]*@PJL[^\r\n]*)*/,
  },
});
