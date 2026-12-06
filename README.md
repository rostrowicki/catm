# catm

Terminal Markdown highlighter (`cat` replacement). C++17, No third-party dependencies.

## Build & test

Currently built and tested on Windows (MSVC + Ninja) only; other platforms are untested.

```
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
```

Regenerate goldens: `CATM_UPDATE_GOLDEN=1 build/catm_tests`.

## Usage

```
catm [options] [file ...]      # no file or "-" reads stdin
```

| Option | Meaning |
|---|---|
| `--theme <name>` | default, gruvbox, nord, dracula, catppuccin, solarized-dark, solarized-light |
| `--color auto\|always\|never`, `--no-color` | `NO_COLOR` is honoured; `--no-color` wins |
| `--width <n>` | override width (also `FZF_PREVIEW_COLUMNS`) |
| `--wrap on\|off` | word-wrap paragraphs |
| `--plain-code` | no code frames (implied when stdout is not a TTY) |
| `--icons unicode\|ascii\|none` | banner/callout icons |
| `--help`, `--version` | |

Exit codes: 0 ok, 1 file/IO error (other files still processed), 2 usage error.
Phase 2 options (`--watch`, `--analysis`, `--toc`, `--fold-level`, custom themes) exit 2.

## Recipes

```
rg --files -g '*.md' | fzf --preview 'catm --color always {}'
catm notes.md | less -R
```

## MVP limitations

No indented code blocks, no reference links, front matter only on line 1, callouts limited to NOTE/TIP/IMPORTANT/WARNING/CAUTION.
