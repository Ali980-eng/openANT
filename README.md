# openANT

![projectLogo](logo.jpg)

openANT is a small C++ interpreter for the ANT language. Programs operate on
8-bit memory cells and a stack, and can be entered interactively or loaded
from a file.

## Requirements

- MinGW-w64 g++ and GNU Make (the commands below use `mingw32-make`).
- The `openCF` headers; `antv2` also uses the `openETL` headers.

The current `Makefile` contains machine-specific include paths. If your
repositories are in different locations, update the `-I` paths in the
Makefile before building.

## Build

Run these commands from the repository root:

```powershell
mingw32-make compile-std  # Build antv2
mingw32-make compile-v1   # Build antv1
mingw32-make compile-all  # Build both versions
```

The executables are written under `bin`. On Windows, MinGW may append `.exe`
to their names.

## Run

Start the interactive interpreter:

```powershell
.\bin\antv2.exe
```

Run a source file:

```powershell
.\bin\antv2.exe --run .\example\hello_world.ant
```

The interactive prompt accepts ANT commands. Its built-in commands are
`clear` (reset memory and the pointer), `ccc` (reset the command counter), and
`exit`.

## ANT v2 syntax

Each source line is executed as a command line. The v2 interpreter supports:

| Syntax | Description |
| --- | --- |
| `>` / `<` | Move the data pointer right / left. |
| `+` / `-` | Increment / decrement the current cell (range 0–255). |
| `[n]` | Set the pointer to cell `n`. |
| `=n`, `&n`, `|n` | Assign a value, apply bitwise AND, or apply bitwise OR. |
| `!` | Logical NOT of the current cell. |
| `.` / `*` | Print the current cell as a character / decimal number. |
| `,` | Read input into the current cell. |
| `` `n` `` / `@` | Push a value onto the stack / pop the stack. |
| `.s`, `*s`, `,s` | Print the stack top as a character / number, or read into the stack. |
| `'c'`, `"text"` | Store a character or string starting at the current cell. |
| `$comment$` | Comment; the text between `$` markers is ignored. |
| `;` | Ignore the rest of the current line. |
| `%` | Print memory, stack, and pointer information. |
| `:label`, `j label` | Define a label at the start of a line / jump to it. |
| `? condition ~ then : else` | Run a conditional branch; the `else` branch is optional. |

Conditions can compare the current cell with a number using `==`, `=`, `!=`,
`<`, `>`, `<=`, or `>=`. An empty condition means nonzero; `!` means zero.
Prefix a condition with `s` to test the stack top.

## Tests

Build v2, then run the feature tests:

```powershell
mingw32-make compile-std
.\run_tests.ps1 -Ant .\bin\antv2.exe
```

The test runner compares the interpreter output for `features.ant` with
`features.expected`.

## Clean build outputs

```powershell
mingw32-make clean
```
