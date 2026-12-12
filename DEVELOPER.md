# Developer Guide

This guide covers local development for `ntzsh`, the native Windows Z-Shell
implementation in C.

## Prerequisites

* A supported 64-bit Windows system: Windows 10, Windows 11, or Windows
  Server.
* LLVM Clang available as `clang.exe` on `PATH` or installed at
  `C:\Program Files\LLVM\bin\clang.exe`.
* Windows system SDK headers and libraries supplied with Visual Studio Build
  Tools (run from a VS Developer Prompt, or let `build.ps1` auto-detect
  `vcvars64.bat` via `vswhere.exe`).
* A terminal with virtual-terminal processing support for interactive use.

No package-manager bootstrap or runtime dependency installation is required.

## Repository Layout

| Path | Purpose |
| --- | --- |
| `src/core/` | Shell lifecycle, interactive line editor, command execution, jobs, modules, and self-tests. |
| `src/ast/` | Structured shell constructs, function storage, local scopes, and script execution. |
| `src/batch/` | Native `.bat` and `.cmd` parsing and execution. |
| `src/bsd/` | Integrated BSD/POSIX-style utilities and their central dispatcher. |
| `src/cmd/` | Native Windows CMD-compatible builtins and file/process operations. |
| `src/io/` | Redirection parsing, CRT file-descriptor switching, and Win32 handles. |
| `src/math/` | Arithmetic and expression evaluation. |
| `src/path/` | Win32/POSIX path conversion, normalization, config lookup, and temporary files. |
| `installer/` | Install and uninstall scripts plus documentation bundled with releases. |
| `release/` | Packaged installer artifacts. |

See [ARCHITECTURE.md](ARCHITECTURE.md) for component boundaries and execution
flow.

## Build

Run the root build script from a Command Prompt or PowerShell:

```cmd
build.bat
```

PowerShell can invoke the script directly as well:

```powershell
.\build.ps1
```

The scripts compile every C translation unit listed in the build command and
link the result as `bin\zsh.exe`. The compiler flags enable `-O2` optimization,
warnings, `src` as the include root, an 8 MiB stack, and the required Windows
libraries.

There is also a `build.sh` script for a Unix-like shell hosted on Windows.
Use one of the root build scripts rather than compiling an individual source
file: `src\core\zsh.c` depends on the other translation units.

## Verify a Change

After building, run the internal regression suite:

```cmd
bin\zsh.exe --self-test
```

The same suite is available from an interactive shell:

```zsh
self-test
```

A successful run exits with status zero. The suite currently covers arithmetic,
paths, regular expressions, hashes, JSON processing, stream utilities, process
monitoring, security invariants, shell state, pipelines, AST quoting,
function-scope restoration, quote/compound-parser isolation, and redirection
rollback.

Run the complete local audit, including the deterministic parser fuzz smoke and
Clang Static Analyzer pass, with:

```powershell
.\tools\audit.ps1
```

Also run focused manual checks for the behavior changed:

```cmd
bin\zsh.exe --version
bin\zsh.exe -c "echo hello"
```

For a parser or execution change, test command strings, script files, and
`.bat` or `.cmd` files because those enter through different execution paths.

## Add a Regression Test

Self-tests are defined in `src/core/self_test.c`:

1. Add a focused `static bool test_name(...)` function.
2. Use the existing capture helpers when a command's output or exit code must be
   asserted.
3. Register the test in the `g_tests` array under the appropriate category.
4. Rebuild and run `bin\zsh.exe --self-test`.
5. Run `python .\tests\fuzz_smoke.py .\bin\zsh.exe` for parser or execution
   changes and `.\tools\audit.ps1` before submitting.

Keep tests deterministic. Use the existing temporary-file helpers, avoid
dependencies on user configuration, and restore shell state changed by the
test.

## Add or Modify a Builtin

### Core shell builtin

Core shell commands are recognized and dispatched in `src/core/zsh.c`. Add the
function to the declaration section, update `is_builtin`, and add the matching
dispatch branch. If the command depends on persistent state, determine whether
that state belongs in `Shell`, a manager, or a subsystem-specific structure.

### CMD-compatible builtin

Add the prototype to `src/cmd/cmd_builtins.h`, implement it in the relevant
`src/cmd/` file, and register it in the CMD name table and dispatcher.

### BSD/POSIX-style builtin

Add the prototype to `src/bsd/bsd_builtins.h`, implement it in the most relevant
`src/bsd/` translation unit, and update both the command-name table and
`dispatch_bsd_builtin` in `src/bsd/bsd_sys.c`.

For any builtin addition, also update the relevant user documentation and
completion source where command names are enumerated.

## Modify the Parser or Execution Pipeline

Keep the parsing stages separated:

1. Compound shell constructs are handled by `src/ast/ast.c`.
2. Plain lines are split into sequences and pipelines in `src/core/zsh.c`.
3. A single command is expanded, tokenized, alias-resolved, and redirection
   metadata is extracted.
4. Dispatch selects a user function, builtin, or external process.

Do not bypass redirection restoration or pipeline handle cleanup when changing
dispatch. Add self-tests for quoting boundaries, pipe status, function scope, or
redirection rollback when those semantics are affected.

## Debugging

Build a debug executable by replacing `-O2` with `-O0 -g` in a local compiler
invocation that includes the same source list and libraries as the root build
scripts.

Useful checks:

```cmd
bin\zsh.exe -c "echo %PATH%"
bin\zsh.exe -c "pwd; env"
bin\zsh.exe --self-test
```

When debugging Windows process behavior, distinguish:

* `Shell` state maintained by `ntzsh`;
* Win32 process and handle state;
* CRT file descriptors used by in-process builtins;
* inherited Win32 handles used by external commands and pipelines.

## Contribution Checklist

* Preserve zero runtime dependencies and the single-binary model.
* Keep the Windows and POSIX path conversion boundary explicit.
* Match existing C formatting and naming in the subsystem being changed.
* Initialize and free owned resources on every error path.
* Restore CRT streams after redirection and close Win32 handles after process
  use.
* Add or update focused regression coverage.
* Build with all translation units and run the self-tests.
* Update [README.md](README.md), [USER_GUIDE.md](USER_GUIDE.md), or
  [command_reference.md](command_reference.md) when user-visible behavior
  changes.

