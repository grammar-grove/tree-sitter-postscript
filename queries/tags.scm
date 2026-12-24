; PostScript (`.ps`, `.eps`). `/name {...} def` (optionally `bind def`) defines a procedure and
; `/name value def` a variable; the name is the literal without its slash. Every executed name
; is a call: PostScript does not distinguish operators, procedures and variable lookups.
;
; `@local.scope` and `@local.reference` only anchor the predicates: `tree-sitter tags` rejects private `@_name` captures.

(_
  (literal
    name: (name) @name) @definition.function
  .
  (procedure)
  .
  (operator) @local.scope
  (#eq? @local.scope "def"))

(_
  (literal
    name: (name) @name) @definition.function
  .
  (procedure)
  .
  (operator) @local.reference
  .
  (operator) @local.scope
  (#eq? @local.reference "bind")
  (#eq? @local.scope "def"))

(_
  (literal
    name: (name) @name) @definition.variable
  .
  [
    (numeric)
    (string)
    (array)
    (dictionary)
    (literal)
  ]
  .
  (operator) @local.scope
  (#eq? @local.scope "def"))

(operator) @name @reference.call
