# openANT

![projectLogo](logo.jpg)

openANT is a small C++ interpreter for the ANT language. Programs operate on
8-bit memory cells and a stack, and can be entered interactively or loaded
from a file.

## Requirements

- MinGW-w64 g++ and GNU Make (the commands below use `mingw32-make`).
- The `openCF` headers; `antv2` also uses the `openETL` headers.

The `Makefile` defaults to the include folders configured in `.vscode`:
`C:/GitHub/openCF/include` and `C:/GitHub/openETL/include`. Override these
paths if the repositories are located elsewhere.

## Build

Run these commands from the repository root:

```powershell
mingw32-make compile-v1   # Build antv1
mingw32-make compile-v2   # Build antv2
mingw32-make compile-v3   # Build antv3
mingw32-make compile-std  # Backward-compatible alias for antv2
mingw32-make compile-all  # Build all versions
```

The executables are written under `bin`. On Windows, MinGW may append `.exe`
to their names. Only v2 requires the openETL include directory.

To use different local library paths, override the include variables:

```powershell
mingw32-make compile-all OPENCF_INCLUDE=C:/path/to/openCF/include OPENETL_INCLUDE=C:/path/to/openETL/include
```

## Run

Start the interactive interpreter:

```powershell
.\bin\antv2.exe
```

The `ant.ps1` launcher builds the selected version and starts either its
interactive prompt or a source file:

```powershell
.\ant.ps1 -v1 -file .\example\hello_world.ant
.\ant.ps1 -v2 -file .\features.ant
.\ant.ps1 -v3 -file .\example\antv3_control_flow.ant
.\ant.ps1 -v3
```

GNU Make and the required include directories must be available to the
launcher. Version flags are mutually exclusive.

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

## ANT v3

ANT v3 is a separate register-and-memory interpreter. Build it with MinGW-w64
and the openCF include directory (adjust the include path if openCF is located
elsewhere):

```powershell
g++ -std=c++20 -IC:/GitHub/openCF/include src/antv3.cpp -o bin/antv3.exe
```

Run a source file or start the interactive prompt:

```powershell
.\bin\antv3.exe --run .\example\antv3_control_flow.ant
.\bin\antv3.exe --cli
```

### Registers, memory, and expressions

- `R1`-`R8` are unsigned 8-bit registers; `R9`-`R16` are 16-bit,
  `R17`-`R32` are 32-bit, and `R33`-`R64` are 64-bit. Register writes keep
  the low bits that fit the register width.
- `I1`-`I8` hold byte addresses. Memory is byte-addressed, grows on access,
  and is limited to 1 MiB. For example, `[I1]` reads memory at the address
  stored in `I1`.
- Assignments support `=`, `+=`, `-=`, `*=`, `/=`, `%=`, `&=`, `|=`, `` `=``,
  `^=`, `~=`, `<<=`, and `>>=`. `R1.0` and `[0].7` read or write individual
  bits. Writes to memory keep the low byte.
- Expressions support integer literals (decimal and `0x` hexadecimal),
  character literals, registers, memory reads, parentheses, arithmetic,
  comparisons, logical and bitwise operators, and shifts. `^` is
  right-associative exponentiation; backtick is bitwise XOR.
- A string assignment such as `[100]="ANT"` stores consecutive bytes without
  a terminating zero. Array literals pack numbers and quoted strings in
  order: `[110]={65,"BC",68}`.

### Control flow and calls

Labels are case-insensitive identifiers followed by `:`. `? condition ~
statement : statement` selects one inline statement; the else branch is
optional. `(label)` jumps to a label. Brace loops use
`{condition ~ label : label}`. Calls include `@print`, `@println`, `@input`,
`@clear`, `@exit`, and the label-jump helpers `@jump`, `@jump_if`,
`@jump_else_if`, `@jump_else`, `@jump_if_else`, and `@loop`.

Comments are `;` to end-of-line, `;* ... *;` blocks, and paired `$...$`
comments. See the [ANT v3 examples](./example) and
[regression tests](./tests/antv3_core.ant).

The current interpreter does not yet implement procedure declarations,
typed local variables, hashing via `#`, or the comma bit-instruction syntax
listed in the initial language sketch.

## Tests

Build v2, then run the v2 feature tests:

```powershell
mingw32-make compile-std
.\run_tests.ps1 -Ant .\bin\antv2.exe
```

The test runner compares the interpreter output for `features.ant` with
`features.expected`.

Build v3, then run its regression suite:

```powershell
mingw32-make compile-v3
.\tests\run_antv3_tests.ps1 -Ant .\bin\antv3.exe
```

## Clean build outputs

```powershell
mingw32-make clean
```
