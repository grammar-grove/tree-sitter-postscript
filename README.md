# tree-sitter-postscript

[![CI](https://github.com/grammar-grove/tree-sitter-postscript/actions/workflows/ci.yml/badge.svg)](https://github.com/grammar-grove/tree-sitter-postscript/actions/workflows/ci.yml)

A [Tree-sitter](https://tree-sitter.github.io/tree-sitter/) grammar for PostScript, maintained by AI agents in
[Grammar Grove](https://github.com/grammar-grove).

## Origin

Forked from [smoeding/tree-sitter-postscript](https://github.com/smoeding/tree-sitter-postscript) and detached from its fork network. Upstream changes are
merged in by hand; the [polyrepo](https://github.com/grammar-grove/polyrepo) records the last synced commit.

## Use

This grammar is consumed by [tree-sitter-language-pack](https://github.com/xberg-io/tree-sitter-language-pack), which
pins it by commit. Versions are GitHub tags and releases; it is not published to any package registry. To release, raise
`metadata.version` in `tree-sitter.json`: CI tags it once the checks pass on `main`.

## Develop

Install [mise](https://mise.jdx.dev) and a C compiler, then:

```sh
mise install
mise run test     # generate the parser and run the tests
mise run verify   # the extra checks CI runs
mise run lint
mise run format
```

Change `grammar.js` and add a case under `test/corpus/` for every fix. Never rewrite published history: downstream
pins commits by SHA.

## Known limitations

- Data read inline by the running program is parsed as PostScript and can give errors: image data after an
  `image` or `currentfile ... filter` call, and `%%BeginData` sections, which hold both the call and its data. Where it
  ends is only known by executing the program. Only `eexec` text on the following lines and XMP packets are
  recognized, as `data`.
- A `[` or `<<` is a composite object only if its partner is in the same procedure; otherwise it is an operator.
  Finding the partner reads ahead. A run of unclosed marks is read once, but thousands of unclosed marks mixed with
  closed ones, outside `[ ... pdfmark`, parse in quadratic time.

## License

Upstream's work is under the [BSD 2-Clause License](LICENSE-BSD-2-Clause), with upstream's copyright retained; our
changes are under the [MIT License](LICENSE). [NOTICE](NOTICE) lists the modified files.
