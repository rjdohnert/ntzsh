# Architecture

## Overview

`ntzsh` is a native, single-binary Windows shell implemented in C. It combines
Zsh-style interactive behavior and scripting, BSD/POSIX-style utilities,
CMD-compatible commands, and a native batch engine. The runtime links directly
against Windows APIs and has no separately deployed runtime dependency.

The architecture is intentionally compilation-monolithic: subsystems are split
into focused translation units, but the build links them into one `zsh.exe`
process.

```mermaid
flowchart TD
    CLI["Command line arguments"] --> Main["main"]
    Main --> ShellCreate["Shell object and managers"]
    ShellCreate --> Config["zsh.ini and zsh.history"]
    Main --> Interactive["Interactive line editor"]
    Main --> Script["-c or shell script"]
    Main --> Batch["Batch file entry"]
    Interactive --> ExecuteLine["execute_line"]
    Script --> ExecuteLine
    ExecuteLine --> AST["AST/script engine"]
    ExecuteLine --> Pipeline["Sequence and pipeline splitter"]
    Pipeline --> Single["Single-command executor"]
    Batch --> BatchEngine["Batch engine"]
    AST --> Single
    BatchEngine --> Single
    Single --> Dispatch["Function or builtin dispatch"]
    Single --> External["Win32 external process"]
    Dispatch --> Core["Core builtins"]
    Dispatch --> BSD["BSD builtins"]
    Dispatch --> CMD["CMD builtins"]
```

## Architectural Constraints

* Produce one executable and keep runtime dependencies native to Windows.
* Represent Unix-like and Windows paths at subsystem boundaries without
  requiring a POSIX emulation DLL.
* Run builtins in-process while preserving their standard input, output, and
  error behavior inside pipelines.
* Launch external commands through Win32 and map their handles, exit codes, and
  lifecycle into shell job state.
* Keep interactive terminal features optional around the same execution core
  used for scripts and one-shot commands.

## Entry and Shell Lifecycle

`src/core/zsh.c` owns program entry and the central `Shell` object:

1. `main` enables virtual-terminal output and UTF-8 console output.
2. `Shell_Create` allocates `Shell` and attaches its `IShell` virtual-function
   table.
3. `Shell.init` captures the current directory, creates the default runtime
   state, loads `zsh.ini`, and loads `zsh.history`.
4. Startup dispatch chooses one mode: `--self-test`, `-c`, a shell script, a
   batch script, Windows Terminal relaunch, or an interactive/noninteractive
   input loop.
5. `Shell.destroy` runs the exit trap, unloads dynamic modules, destroys
   managers and function tables, and releases job state.

`Shell` is the state-sharing boundary. It contains:

* current and previous working directories;
* prompt, option, keymap, undo, completion, and directory-stack state;
* alias, history, registry, job, and loaded-module managers;
* user-function and local-scope tables;
* exit, return, break, and continue state;
* traps, command timing, `pipestatus`, and script arguments.

## Input and Interactive Editor

Interactive input is implemented in `src/core/zsh.c`. The editor provides
syntax highlighting, completion, history navigation and expansion,
autosuggestions, keymaps, auto-closing delimiters, undo snapshots, bracketed
paste, multiline continuation, and terminal redraw.

The editor calls the same `IShell.execute_line` entry point as `-c`, source
files, and noninteractive input. Terminal presentation therefore does not own
command semantics.

## Command Execution

### Line level

`shell_execute_line_impl`:

1. Copies and trims the input.
2. Records history and updates the console title.
3. Routes compound or multiline syntax to `ast_execute_script`.
4. Otherwise splits top-level semicolon and background operators while
   respecting quotes and parenthesis depth.
5. Routes each slice to foreground or background pipeline execution.

### Pipeline level

`shell_execute_pipeline` separates unquoted `|` operators into stages. It
creates inheritable Win32 pipes, executes each stage, waits for external
processes, and records per-stage status in `Shell.pipestatus`. In-process
builtins temporarily receive duplicated CRT streams so they can participate in
the same pipeline as external programs.

### Single-command level

`shell_execute_single_command_with_io_internal` performs:

1. Subshell environment isolation for parenthesized commands.
2. Redirection preprocessing.
3. Variable, arithmetic, glob, command, and parameter expansion.
4. Argument tokenization.
5. Scalar or array assignment handling.
6. Alias expansion.
7. Redirection extraction.
8. Optional command correction.
9. Function, builtin, auto-cd, or external-process dispatch.

Dispatch preference is significant: user functions and registered builtins are
resolved before external executables.

### External processes

External commands are adapted to Win32 at the process boundary. `CreateProcess`
receives the constructed command line and inherited handles supplied by the
redirection and pipeline layers. Foreground execution waits for the child and
uses its process exit code. Background execution registers process information
with `JobManager`.

## Parsing and Script Semantics

`src/ast/ast.c` represents compound syntax with `ASTNode` and linked
`UserFunc` entries. Supported node types include commands, conditionals,
`for`, `while`, `until`, functions, blocks, arithmetic, and sequences.

The AST layer also owns function call frames. Each frame contains arguments and
local-variable state; popping a frame restores previous environment values.
Function recursion is capped to protect the shell from unbounded call-stack
growth.

Plain `-c` commands normally stay on the line/pipeline path. Inputs containing
compound keywords, function syntax, newlines, or arithmetic control constructs
enter the AST script path.

## Batch Engine

`src/batch/` implements native `.bat` and `.cmd` processing without delegating
the whole script to `cmd.exe`.

The parser and engine maintain:

* source file, line, and directory context;
* labels and control flow;
* call and environment frames;
* delayed expansion;
* `%VAR%`, `%~dp0`, positional parameter, and `!VAR!` expansion;
* `SETLOCAL`-style environment snapshots;
* `IF`, loops, `CALL`, and `GOTO`-style flow.

Shell commands produced by the batch engine return to the common
single-command executor, allowing batch scripts to use native `ntzsh` builtins
and external commands.

## Builtin Subsystems

### Core shell builtins

Core builtins are implemented or dispatched in `src/core/zsh.c`. They own shell
state operations such as `cd`, aliases, history, prompts, options, functions,
traps, key bindings, completion definitions, and job commands.

### BSD/POSIX-style builtins

`src/bsd/` contains the integrated utility implementations. The source files
are grouped by responsibility, including text processing, file operations,
hashes, process monitoring, networking, archives, compression, JSON, and
extended tools.

`src/bsd/bsd_sys.c` owns the command-name table and
`dispatch_bsd_builtin`. A command must appear in both the recognized name set
and the dispatcher for normal command resolution to reach its implementation.

### CMD-compatible builtins

`src/cmd/` implements commands such as `dir`, copy/move/delete operations,
directory operations, process listing and termination, and CMD-style system
commands. `cmd_builtins.h` provides the shared interface.

## I/O and Redirection

`src/io/redir.c` is the bridge between shell syntax and operating-system I/O.
It has two output mechanisms:

* `RedirContext` temporarily replaces CRT file descriptors for in-process
  commands and functions.
* `RedirHandles` prepares inheritable Win32 handles for `CreateProcess`.

Redirection extraction happens before dispatch. Every path that applies CRT
redirection must restore the original descriptors, including failure paths, so
subsequent shell output is not stranded in a file or pipe.

Heredoc content is stored in redirection state and temporary files are used
where needed by the file-descriptor layer.

## Paths and Configuration

`src/path/path_utils.c` translates:

* POSIX drive paths such as `/c/Windows`;
* drive paths using forward slashes;
* native Win32 backslash paths;
* home-relative paths;
* mixed separators and relative `.` or `..` components.

Runtime configuration is located through `path_get_config`. The shell reads
`zsh.ini` and `zsh.history` from the user profile, with fallback behavior for
development and portable usage.

## Jobs and Process Control

`src/core/job_control.c` manages up to the compiled job limit. A job tracks its
identifier, PID, process and thread handles, state, exit code, command line,
and current/previous markers.

Native Windows process APIs implement job waiting and notification. Suspension
and continuation use native NT process operations where applicable. The job
table is consulted by `jobs`, `fg`, `bg`, `stop`, and `wait`, and is also used
for `$!`.

## Dynamic Modules

`src/core/zmodload.c` supports loading a Windows DLL with `LoadLibrary`. Module
records retain the module handle and optional cleanup callback. Shell teardown
invokes cleanup for every loaded module before releasing managers and shell
state.

Module loading is distinct from the normal static builtin build: modules may
extend a running shell, but the core binary remains self-contained.

## Dependency Map

The build links these categories of Windows services:

| Library family | Used for |
| --- | --- |
| Advapi32/User32/Shell32 | Registry, security, console, clipboard, shell, and user integration. |
| PSAPI/Restart Manager | Process inspection and lock-holder discovery. |
| Winsock2/WinINet/IP Helper/DNS | Network utilities, downloads, addresses, routes, and DNS. |

Subsystems use the CRT for streams, memory, math, and portable file helpers,
while process lifecycle and native Windows features use Win32 APIs directly.

## Testing Architecture

`src/core/self_test.c` compiles the regression harness into `zsh.exe`. Tests
invoke individual utilities, shell lines, or AST nodes through helper functions
that temporarily capture stdout and return the exit status.

The suite is intentionally runnable without an external test framework:

```cmd
bin\zsh.exe --self-test
```

New behavior should be tested through the same layer that users enter. Parser
changes should exercise `execute_line` or script execution, while isolated
utility algorithms may call their subsystem entry point directly.

## Extension Guide

When adding a feature:

1. Choose the narrowest subsystem that owns the behavior.
2. Add public declarations to that subsystem's header.
3. Update all command-recognition and dispatch tables involved.
4. Reuse the common redirection, path, and execution interfaces.
5. Add any persistent state to `Shell` only when it is cross-subsystem state.
6. Add a self-test and update user-facing command documentation.
7. Add the new C translation unit to every root build script if applicable.

Future architectural work is tracked separately in
[FUTURE_ROADMAP.md](FUTURE_ROADMAP.md); it is not a description of current
behavior unless the corresponding implementation is already present.
