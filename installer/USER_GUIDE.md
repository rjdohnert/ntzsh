# ntzsh 5.9: The Comprehensive User Guide & Reference Manual

<!-- markdownlint-disable MD013 -->
<!-- markdownlint-configure-file {"MD013":{"code_blocks":false,"tables":false}} -->
<!-- markdownlint-enable MD013 -->

**Windows Native Z-Shell Clone & BSD Runtime Environment**  
_Copyright (C) 2026, PC/OpenSystems LLC. All rights reserved._

---

## Table of Contents

1. [Introduction & Overview](#1-introduction--overview)
2. [Getting Started & Installation](#2-getting-started--installation)
   - [Binary Location & PATH Setup](#binary-location--path-setup)
   - [Configuration & Startup (zsh.ini, .zprofile, .zshrc, .zlogin, .zlogout)](#configuration--startup-zshini-zprofile-zshrc-zlogin-zlogout)
   - [Windows Terminal & ConHost Integration](#windows-terminal--conhost-integration)
3. [The Z-Shell Line Editor (ZLE) & Interactive Experience](#3-the-z-shell-line-editor-zle--interactive-experience)
   - [Keymap Modes (Emacs & Vi Mode)](#keymap-modes-emacs--vi-mode)
   - [Syntax Highlighting & Visual Styling](#syntax-highlighting--visual-styling)
   - [Fish-Style Autosuggestions](#fish-style-autosuggestions)
   - [Menu Selection & Tab Completion](#menu-selection--tab-completion)
   - [Auto-Closing Pairs (Quotes & Brackets)](#auto-closing-pairs-quotes--brackets)
   - [Magic Space & History Expansion](#magic-space--history-expansion)
   - [Directory Stack Navigation (`pushd`, `popd`, `dirs`, `cd -N`)](#directory-stack-navigation-pushd-popd-dirs-cd--n)
   - [Bracketed Paste Mode & URL Escaping](#bracketed-paste-mode--url-escaping)
4. [Prompt Customization & Color Guide](#4-prompt-customization--color-guide)
   - [Prompt Escape Sequences Reference](#prompt-escape-sequences-reference)
   - [RPROMPT (Right-Hand Prompt) & Git Status](#rprompt-right-hand-prompt--git-status)
   - [Transient Prompting (`setopt transient`)](#transient-prompting-setopt-transient)
   - [Complete ANSI 16-Color, 256-Color & RGB Palette Guide](#complete-ansi-16-color-256-color--rgb-palette-guide)
   - [Showcase Prompt Recipes](#showcase-prompt-recipes)
5. [Built-in BSD Core Utilities](#5-built-in-bsd-core-utilities)
   - [Network Primitives (`nc`, `fetch`)](#network-primitives-nc-fetch)
   - [Clipboard & Pasteboard (`pbcopy`, `pbpaste`)](#clipboard--pasteboard-pbcopy-pbpaste)
   - [File & Stream Processing](#file--stream-processing)
   - [Text Transformations](#text-transformations)
   - [Filesystem Navigation](#filesystem-navigation)
   - [Process Monitoring & System Helpers](#process-monitoring--system-helpers)
6. [Windows CMD.EXE & Registry Compatibility](#6-windows-cmdexe--registry-compatibility)
   - [Authentic CMD Commands](#authentic-cmd-commands)
   - [Process Management (`tasklist`, `taskkill`)](#process-management-tasklist-taskkill)
   - [Native Windows Registry Subsystem (`registry`)](#native-windows-registry-subsystem-registry)
7. [Shell Scripting & IEEE 754 Math](#7-shell-scripting--ieee-754-math)
   - [Variables, Parameter Expansion & Modifiers](#variables-parameter-expansion--modifiers)
   - [Flow Control](#flow-control)
8. [Job Control & Background Tasks](#8-job-control--background-tasks)
   - [Native Process Suspension & Job Resumption](#native-process-suspension--job-resumption)
9. [Dynamic Module Loading (`zmodload`)](#9-dynamic-module-loading-zmodload)
10. [Configuration Examples (zsh.ini)](#10-configuration-examples-zshini)
11. [Advanced Built-in Tools: Compression, Terminal, Cloud & Completions](#11-advanced-built-in-tools-compression-windows-terminal--tab-completion)
12. [Oh My Zsh, Compsys & Windows Environment Limitations](#12-oh-my-zsh-compsys--windows-environment-limitations)
    - [Oh My Zsh (`oh-my-zsh.sh`, Plugins & Themes)](#121-oh-my-zsh-oh-my-zshsh-plugins--themes)
    - [Compsys (`compinit`, `zstyle`, `compadd` & `compset`)](#122-compsys-compinit-zstyle-compadd--compset)
    - [Windows POSIX Emulation & Environment Limitations](#123-windows-posix-emulation--environment-limitations)

---

## 1. Introduction & Overview

**ntzsh** is a zero-dependency, native Windows implementation of the Z-Shell
(zsh) built entirely in pure C99 against Win32, Winsock2, and WinINet APIs. It
delivers authentic Z-Shell syntax, complete ZLE line-editing capabilities,
fish-style autosuggestions, syntax highlighting, POSIX shell compatibility, and
over 60 high-performance built-in BSD core utilities directly on Windows without
requiring WSL, MSYS2, Cygwin, or heavy POSIX translation layers.

### Key Architectural Pillars

- **Zero External Dependencies**: Compiles directly into a single self-contained
  native `bin\zsh.exe` binary.
- **Unified Path Semantics**: Seamlessly translates forward-slash POSIX paths
  (`/c/Windows`, `~/code`, `/dev/null`) and Windows backslash paths
  (`C:\Windows`, `.\sub\file`).
- **Hybrid Builtin Subsystem**: Direct interoperability between classic Unix/BSD
  utilities (`grep`, `sed`, `awk`, `nc`, `fetch`, `pbcopy`, `pbpaste`) and
  native Windows CMD utilities (`dir /w`, `copy`, `tasklist`, `attrib`).
- **IEEE 754 64-Bit Float Math**: Advanced mathematical calculations natively
  supported in `$(( ... ))` including trigonometric and transcendental functions
  (`sin`, `cos`, `tan`, `sqrt`, `pow`, `abs`).

---

## 2. Getting Started & Installation

### Binary Location & PATH Setup

Once built using `build.bat`, the executable is placed in `bin\zsh.exe`:

```cmd
e:\ntzsh\build.bat
```

To add `ntzsh` to your system `PATH`:

1. Open PowerShell or Command Prompt as Administrator.
2. Run:

   ```cmd
   setx PATH "%PATH%;E:\ntzsh\bin" /M
   ```

3. Verify your installation by launching:

   ```cmd
   zsh --version
   ```

   _Output:_ `ntzsh 5.9 (x86_64-pc-windows-msvc)`

### Configuration & Startup (zsh.ini, .zprofile, .zshrc, .zlogin, .zlogout)

Upon launch, `ntzsh` initializes configuration, startup scripts, and history
files in the user profile directory (`%USERPROFILE%`, falling back to `%HOME%`
or `.\`). Startup and exit files load in the following order:

| File | Purpose | When It Runs |
| :--- | :--- | :--- |
| **`zsh.ini`** | Static baseline settings (`[Prompt]`, `[Aliases]`, `[Options]`) using INI key-value syntax. | Always loaded on startup (auto-created on first run if missing). |
| **`.zprofile`** | Login shell script for one-time environment setup (`export PATH=...`, environment variables, initial commands). | Auto-created on first interactive launch if missing; sourced on interactive/login startup and `-l` / `--login` (skipped with `-f`). |
| **`.zshrc`** | Interactive shell script for functions, aliases, `setopt`, `zstyle`, `bindkey`, prompt overrides, and Oh-My-Zsh setup. | Auto-created on first interactive launch if missing; sourced on interactive startup and `-i` / `--interactive` (skipped with `-f`). |
| **`.zlogin`** | Post-`.zshrc` login shell script for login-only commands or messages after interactive setup. | Sourced if present on interactive/login startup and `-l` / `--login` after `.zshrc` (not auto-created; skipped with `-f`). |
| **`.zlogout`** | Login shell exit script for cleanup tasks or session summaries when a login shell exits. | Sourced if present when a login shell exits (interactive/login or `-l` / `--login`; not auto-created; skipped with `-f`). |

1. **Configuration File (`zsh.ini`):**
   - Located at `%USERPROFILE%\zsh.ini` (e.g. `C:\Users\<username>\zsh.ini`),
     falling back to `%HOME%\zsh.ini` or `.\zsh.ini`.
   - Provides declarative, fast startup defaults for prompt format/colors,
     aliases, and core shell options without needing to parse shell script
     syntax.
   - If `zsh.ini` does not exist on launch, `ntzsh` automatically creates a
     default template.

2. **Login Profile Script (`.zprofile`):**
   - Located at `%USERPROFILE%\.zprofile` (or `$ZDOTDIR\.zprofile` if
     `ZDOTDIR` is set).
   - Runs **after** `zsh.ini` and **before** `.zshrc` when starting an
     interactive/login session or passing `-l` / `--login`.
   - Use `.zprofile` for environment variables and `PATH` additions that
     should be set once at login before interactive customization runs.
   - If `.zprofile` does not exist on first interactive launch, `ntzsh`
     automatically creates a commented starter template.

3. **Interactive Startup Script (`.zshrc`):**
   - Located at `%USERPROFILE%\.zshrc` (or `$ZDOTDIR\.zshrc` if `ZDOTDIR` is
     set).
   - Runs **after** `.zprofile` for interactive sessions or when passing `-i` /
     `--interactive`.
   - Use `.zshrc` for interactive behavior that `zsh.ini` cannot express, such
     as shell functions, `setopt` rules, `zstyle` completions, `bindkey`
     mappings, dynamic `PROMPT`/`RPROMPT` overrides, and Oh-My-Zsh plugins.
   - If `.zshrc` does not exist on first interactive launch, `ntzsh`
     automatically creates a commented starter template.

4. **Login Post-Startup Script (`.zlogin`):**
   - Located at `%USERPROFILE%\.zlogin` (or `$ZDOTDIR\.zlogin` if `ZDOTDIR` is
     set).
   - Runs **after** `.zshrc` when starting an interactive/login session or
     passing `-l` / `--login`.
   - Not auto-created if missing.

5. **Login Exit Script (`.zlogout`):**
   - Located at `%USERPROFILE%\.zlogout` (or `$ZDOTDIR\.zlogout` if
     `ZDOTDIR` is set).
   - Runs when a login shell exits normally (`exit`, `Ctrl+D`, or `-l -c`
     completion). Not auto-created if missing.

6. **Persistent History File (`zsh.history`):**
   - Located at `%USERPROFILE%\zsh.history`.
   - Automatically records interactive command history with UNIX epoch
     timestamps (`: <timestamp>:0;<command>`).

```bash
zsh -c "commands"   # Execute command string and exit (skips startup/exit rc files)
zsh -l -c "cmd"     # Run as a login shell (sources .zprofile, .zlogin, .zlogout)
zsh -i -c "cmd"     # Run as an interactive shell (sources .zshrc)
zsh -f              # Skip .zprofile, .zshrc, .zlogin, and .zlogout (--no-rcs)
zsh script.zsh      # Execute a shell script file and exit
zsh script.bat      # Execute a Windows batch script via native batch engine
zsh --wt            # Launch ntzsh inside Windows Terminal
```

### Windows Terminal & ConHost Integration

To configure **ntzsh** as your default profile in Windows Terminal:

1. Open Windows Terminal settings (`Ctrl+,`).
2. Add a new profile with the following JSON configuration:

```json
{
  "name": "ntzsh",
  "commandline": "E:\\ntzsh\\bin\\zsh.exe",
  "startingDirectory": "%USERPROFILE%",
  "icon": "C:\\Windows\\System32\\cmd.exe",
  "cursorShape": "bar",
  "font": {
    "face": "Cascadia Code",
    "size": 11
  }
}
```

---

## 3. The Z-Shell Line Editor (ZLE) & Interactive Experience

### Keymap Modes (Emacs & Vi Mode)

By default, `ntzsh` operates in standard **Emacs** line-editing mode. You can
query or switch between Emacs and Vi keymaps at runtime using `bindkey`.

#### Switching Modes

- Switch to Vi mode:

  ```bash
  bindkey -v
  ```

- Switch to Emacs mode:

  ```bash
  bindkey -e
  ```

#### Vi Mode Highlights

- **Normal Mode (`Esc`)**:
  - Modal cursor changes automatically to a solid block (`\x1b[2 q`).
  - Left prompt displays the `[NOR]` badge.
  - Standard Vi navigation: `h`, `j`, `k`, `l`, `0`, `$`, `w`, `b`, `e`.
  - Editing actions: `x` (delete char), `dw` (delete word), `d$` (delete to
    end), `dd` (clear buffer).
  - Insertion: `i` (insert before), `a` (append after), `I` (insert at line
    start), `A` (append at line end), `C` (change to line end).
  - Undo: `u` (undo last modification), `Ctrl+R` (redo).
- **Insert Mode (`i` / `a`)**:
  - Modal cursor changes to a thin bar (`\x1b[5 q`).
  - Left prompt displays the `[INS]` badge.

#### Core Emacs Shortcuts

| Shortcut               | Action                                                                                                  |
| :--------------------- | :------------------------------------------------------------------------------------------------------ |
| `Ctrl+A` / `Home`      | Jump to beginning of line                                                                               |
| `Ctrl+E` / `End`       | Jump to end of line                                                                                     |
| `Ctrl+Left` / `Alt+B`  | Move backward one word                                                                                  |
| `Ctrl+Right` / `Alt+F` | Move forward one word                                                                                   |
| `Ctrl+W`               | Kill word backward (save to kill-ring)                                                                  |
| `Alt+D`                | Kill word forward                                                                                       |
| `Ctrl+K`               | Kill line from cursor to end                                                                            |
| `Ctrl+U`               | Kill line from cursor to beginning                                                                      |
| `Ctrl+Y`               | Yank (paste) from kill-ring                                                                             |
| `Ctrl+Z` / `Ctrl+_`    | Undo last edit                                                                                          |
| `Ctrl+L`               | Clear screen while preserving current input line                                                        |
| `Ctrl+Q`               | **push-line**: Stashes current input line, clears prompt for a quick command, then auto-restores buffer |
| `Ctrl+X Ctrl+E`        | Open current command buffer in `$EDITOR` or Notepad                                                     |

---

### Syntax Highlighting & Visual Styling

`ntzsh` performs token-level ANSI color formatting in real-time as you type:

- **Green**: Recognized built-ins, internal commands, and valid executables in
  `%PATH%`.
- **Red**: Unrecognized commands or missing paths.
- **Yellow / Amber**: Quoted strings (`'single'` and `"double"`).
- **Cyan**: Command-line flags and options (`-l`, `--help`, `-v`).
- **Magenta**: Numbers, floating-point literals, and arithmetic operators.
- **Dim Gray / Underline**: Unclosed quotes and continuation indicators.

`ntzsh` automatically adapts these syntax-highlighting foreground colors to
high-contrast dark-saturated RGB values when running on a light or white
terminal background (see [Adaptive Light & Dark Terminal Theme](#adaptive-light--dark-terminal-theme-ntzsh_theme)).

---

### Fish-Style Autosuggestions

As you type, `ntzsh` searches your command history for the most recent prefix
match and renders the remaining text as dimmed ghost text directly ahead of your
cursor.

- **Accept Entire Suggestion**: Press `Right Arrow` (at end of buffer) or `End`.
- **Accept Next Word Only**: Press `Ctrl+Right` or `Alt+F`.
- **Ignore Suggestion**: Continue typing normally or hit `Enter`.

---

### Menu Selection & Tab Completion

Pressing `Tab` activates the full **Menu Select** candidate completion
subsystem:

- **Category Grouping**: Candidates are organized by type
  (`-- built-in commands --`, `-- external commands --`,
  `-- files & directories --`, `-- aliases --`).
- **Interactive 2D Grid**: Use `Left`, `Right`, `Up`, and `Down` arrow keys to
  navigate the highlighted selection grid.
- **Type-Ahead Filter**: Press `Ctrl+F` inside menu selection to filter
  candidates interactively.
- **Accept**: Press `Enter` or `Space` to accept the selected candidate.
- **Cancel**: Press `Esc` to dismiss the completion menu.

---

### Auto-Closing Pairs (Quotes & Brackets)

When typing opening delimiter characters, `ntzsh` automatically inserts the
closing pair and positions your cursor cleanly between them:

- Typing `"` produces `""`
- Typing `'` produces `''`
- Typing `(` produces `()`
- Typing `[` produces `[]`
- Typing `{` produces `{}`

_Smart Step-Over:_ If your cursor is positioned directly in front of an
automatically inserted closing delimiter and you type that delimiter character,
`ntzsh` steps over it without inserting a duplicate.

---

### Magic Space & History Expansion

Pressing `Space` triggers csh/zsh-style history expansion:

- `!!`: Expands to the entire previous command.
- `!$`: Expands to the last argument of the previous command.
- `!^`: Expands to the first argument of the previous command.
- `!*`: Expands to all arguments of the previous command.
- `!-n`: Expands to the command executed _n_ steps ago.
- `!prefix`: Expands to the most recent command starting with `prefix`.

---

### Directory Stack Navigation (`pushd`, `popd`, `dirs`, `cd -N`)

`ntzsh` maintains a persistent directory stack for rapid workspace switching:

- **`pushd <dir>`**: Navigates to `<dir>` and pushes it onto the stack.
- **`popd`**: Pops the top directory off the stack and navigates to it.
- **`dirs -v`**: Displays the numbered directory stack.
- **`cd -<Tab>`**: Opens interactive completion menu for the directory stack.
- **`cd -2`**: Jumps directly to directory index 2 on the stack.
- **`cd old new`**: Replaces the string `old` with `new` in the current
  directory path (standard Z-Shell quick substitution).

---

### Bracketed Paste Mode & URL Escaping

- **Bracketed Paste (`\x1b[?2004h`)**: Large multiline code snippets pasted from
  the clipboard are wrapped in bracketed paste markers, preventing carriage
  returns from accidentally firing intermediate lines until you inspect and
  press `Enter`.
- **`url-quote-magic`**: Pasting URLs containing query parameters (`?`, `&`,
  `=`, `%`) into the command line automatically escapes special characters to
  prevent accidental backgrounding or piping.

---

## 4. Prompt Customization & Color Guide

`ntzsh` provides flexible prompt customization through the `PROMPT` (or `PS1`)
and `RPROMPT` (right-hand prompt) environment variables.

### Prompt Escape Sequences Reference

| Escape Code    | Description                                                         | Example Output     |
| :------------- | :------------------------------------------------------------------ | :----------------- |
| `%n`           | Current username (`whoami`)                                         | `developer`        |
| `%m`           | System machine hostname                                             | `WORKSTATION-01`   |
| `%~`           | Current directory with `$HOME` replaced by `~`                      | `~/projects/ntzsh` |
| `%d` / `%/`    | Full absolute working directory                                     | `E:/ntzsh/src`     |
| `%1~` / `%c`   | Trailing component of current directory                             | `ntzsh`            |
| `%2~`          | Last two path components                                            | `projects/ntzsh`   |
| `%#`           | `#` if running elevated (Administrator), `%` otherwise              | `%`                |
| `%?`           | Exit status of the most recently executed command                   | `0` or `127`       |
| `[%?]`         | Formatted status badge: omitted on `0`, displays red `[1]` on error | `[1]`              |
| `%D{%H:%M:%S}` | Current time in 24-hour format                                      | `21:45:02`         |
| `%D{%Y-%m-%d}` | Current date                                                        | `2026-11-28`       |
| `%*`           | Current time with seconds                                           | `09:45:02 PM`      |
| `%A`           | Active Azure subscription badge (`azureProfile.json` / env)         | `az:Production`    |
| `%F{c}` / `%f` | Foreground color (named, 0–255, or `#RRGGBB`) and reset             | `%F{cyan}hi%f`     |
| `%K{c}` / `%k` | Background color (named, 0–255, or `#RRGGBB`) and reset             | `%K{blue}hi%k`     |
| `%B` / `%b`    | Bold text on / off (when `%B` is active; `%b` alone shows Git)      | `%Bbold%b`         |
| `%(?.t.f)`     | Conditional ternary based on `$?` exit status                       | `%(?.ok.err)`      |

---

### RPROMPT (Right-Hand Prompt) & Git Status

The right prompt aligns flush with the right terminal edge and automatically
hides when input approaches:

```bash
export RPROMPT="[%D{%H:%M:%S}]"
```

#### Git Repository Integration

`ntzsh` automatically detects Git repositories in the working tree and extracts
branch names and modification flags:

- `(main)`: Clean main branch.
- `(feature/ui*)`: Branch with unstaged or uncommitted working directory
  changes.

To include Git status in your prompt:

```bash
export PROMPT='%F{cyan}%~%f %F{yellow}$(git_prompt_info)%f %# '
```

---

### Transient Prompting (`setopt transient`)

When `setopt transient` is enabled, completed commands in your terminal
scrollback shrink from elaborate two-line prompts into a compact one-line
indicator:

```bash
setopt transient
```

---

### Complete ANSI 16-Color, 256-Color & RGB Palette Guide

#### 1. Z-Shell `%F{color}` and `%B` / `%b` Format

- `%F{name}`: Sets foreground color (`red`, `green`, `blue`, `cyan`, `magenta`,
  `yellow`, `white`, `black`).
- `%F{number}`: Sets 256-color palette index (`0`–`255`).
- `%F{#RRGGBB}`: Sets true 24-bit RGB hex color.
- `%f`: Resets foreground color to default.
- `%K{color}` / `%k`: Sets and resets background color.
- `%B` / `%b`: Starts and stops bold / high intensity.
- `%U` / `%u`: Starts and stops underline.

#### 2. ANSI Escape Sequences Table

| Sequence   | Appearance               | Typical Use Case                      |
| :--------- | :----------------------- | :------------------------------------ |
| `\x1b[0m`  | Reset all attributes     | Reset terminal                        |
| `\x1b[1m`  | Bold / Bright            | Highlight commands / badges           |
| `\x1b[31m` | Red Foreground           | Errors, non-zero exit codes, root `#` |
| `\x1b[32m` | Green Foreground         | Valid syntax, clean git branch        |
| `\x1b[33m` | Yellow Foreground        | Warnings, dirty git index, strings    |
| `\x1b[34m` | Blue Foreground          | Directory paths, header categories    |
| `\x1b[35m` | Magenta Foreground       | Numbers, flags, execution duration    |
| `\x1b[36m` | Cyan Foreground          | Hostnames, prompt arrows              |
| `\x1b[37m` | White Foreground         | General text                          |
| `\x1b[90m` | Bright Black (Dark Gray) | Autosuggestions, prompt borders       |

---

### Adaptive Light & Dark Terminal Theme (`NTZSH_THEME`)

At startup, `ntzsh` detects whether the terminal uses a dark or light
background (by querying background luminance via OSC 11 on Windows Terminal
sessions, with a `GetConsoleScreenBufferInfo` attribute fallback) and selects
the matching high-contrast palette:

- **Dark backgrounds (default):** Uses the classic pastel prompt palette, bright
  ANSI syntax highlighting, and muted gray `RPROMPT` badges.
- **Light / white backgrounds:** Automatically switches default prompt tokens,
  git/venv/Azure/exit-status badges, `RPROMPT` badges, and real-time
  command-entry syntax highlighting (commands, flags, quoted strings,
  operators, and directory arguments) to dark, saturated 24-bit RGB colors for
  readability.

You can override automatic detection at any time with `NTZSH_THEME`:

```sh
# Force high-contrast light-background palette
export NTZSH_THEME=light

# Force dark-background palette
export NTZSH_THEME=dark
```

Custom `[Prompt]` RGB values explicitly configured in `zsh.ini` are preserved
and are not overwritten by the adaptive defaults.

---

### Showcase Prompt Recipes

#### Recipe 1: Modern Two-Line Developer Prompt

```bash
# Two-line layout with user@host, directory, duration badge, and clean symbol
export PROMPT='%F{cyan}%n@%m%f:%F{yellow}%~%f
%F{green}❯%f '
export RPROMPT='%F{magenta}%D{%H:%M:%S}%f'
```

#### Recipe 2: Git Powerline Style Prompt

```bash
export PROMPT='%F{blue}[%~]%f %F{green}%#%f '
export RPROMPT='%F{yellow}[%?]%f %F{cyan}%D{%H:%M}%f'
```

#### Recipe 3: Minimalist Pure Prompt

```bash
setopt transient
export PROMPT='%F{36}%~%f %F{%(?.green.red)}❯%f '
```

---

## 5. Built-in BSD Core Utilities

`ntzsh` embeds over 60 authentic BSD utilities directly inside the shell
executable, running at near-instantaneous speed with zero process spawning
overhead.

### Network Primitives (`nc`, `fetch`)

#### `nc` / `netcat`: The TCP/UDP Swiss Army Knife

Built natively on WinSock2 (`ws2_32.lib`).

```bash
# Scan a port or check reachability (-z)
nc -z -v 127.0.0.1 8080

# Start a lightweight listening server on port 9000 (-l)
nc -l -p 9000

# Stream standard input to a remote host with a 5-second timeout (-w)
cat payload.json | nc -w 5 192.168.1.50 9000

# Probe UDP service (-u)
nc -u -z -v 127.0.0.1 53
```

#### `fetch`: Fast WinINet URL Retriever

Lightweight replacement for `curl`/`wget` on Windows.

```bash
# Download a file to disk
fetch -o setup.exe https://example.com/setup.exe

# Stream response directly to stdout (-o -) and pipe to grep
fetch -o - https://example.com/index.html | grep "<title>"

# Query headers and content size without downloading payload (-s)
fetch -s https://example.com/big_archive.zip
```

---

### Network Primitives & Diagnostics

- **`sockstat`**: Open sockets and process ownership inspection:
  - `-4` / `-6`: IPv4 or IPv6 socket filtering.
  - `-c`: Connected sockets only.
  - `-l`: Listening sockets only.
  - `-P <tcp|udp>`: Protocol filter.
  - `-p <port>`: Port number filter.

  ```bash
  sockstat -4 -l -P tcp
  ```

- **`dig` / `drill`**: Full DNS nameserver interrogator:
  - `@<server>`: Target specific DNS server IP.
  - `-t <type>`: Query record type (`A`, `AAAA`, `MX`, `TXT`, `NS`, `CNAME`,
    `SOA`).
  - `-x <ip>`: Reverse IPv4 PTR query.
  - `+short`: Concise output.

  ```bash
  dig @1.1.1.1 google.com MX +short
  dig -x 8.8.8.8 +short
  ```

- **`curl`**: Universal HTTP/HTTPS/FTP URL transfer tool:
  - `-o <file>`: Output to file.
  - `-s`: Silent mode.
  - `-v`: Verbose header details.
  - `-I`: Fetch HTTP headers only.
  - `-A <agent>`: Custom User-Agent header.

  ```bash
  curl -I https://example.com
  curl -s -o test.html https://example.com
  ```

- **`netstat`**: Network connections, routing tables, and interface statistics:
  - `-a`: Show all listening and established sockets.
  - `-n`: Numeric address and port display.
  - `-r`: Display kernel IPv4 routing table.
  - `-s`: Protocol statistical counters (IP, ICMP, TCP, UDP).
  - `-p <proto>`: Filter by protocol (`tcp`, `udp`, `ip`, `icmp`).

  ```bash
  netstat -an -p tcp
  netstat -r
  ```

- **`ping`**: ICMP Echo Request diagnostic utility:
  - `-c <count>`: Number of packets to send (default: 4).
  - `-t <timeout>`: Packet timeout in seconds (default: 1.0).
  - `-s <size>`: Payload byte size (default: 56).
  - `-i <interval>`: Delay between pings.
  - `-q`: Quiet mode summary report.

  ```bash
  ping -c 3 -s 64 8.8.8.8
  ```

- **`traceroute`**: Trace packet hop route to host using ICMP TTL probes:
  - `-m <max_ttl>`: Maximum hop limit (default: 30).
  - `-w <wait>`: Response timeout in seconds (default: 3).
  - `-q <nqueries>`: Probes per hop (default: 3).
  - `-n`: Display numeric IP addresses without reverse DNS.

  ```bash
  traceroute -m 15 -n 1.1.1.1
  ```

- **`arp`**: Address Resolution Protocol table inspection and management:
  - `-a`: Display all entries in ARP cache.
  - `-d <host>`: Remove specified host entry.

  ```bash
  arp -a
  ```

- **`ifconfig`**: Query network interfaces, IP addresses, netmasks, and MAC
  hardware addresses (`ifconfig -a`).
- **`nc` / `netcat`**: Swiss Army knife for TCP/UDP connections, port scanning
  (`-z`), and listening servers (`-l`).
- **`fetch`**: Built-in HTTP/HTTPS/FTP downloader powered by WinINet.
- **`whois` / `host`**: Domain registration directory lookup and DNS resolver.

---

### Data Encoding, Formatting & Mathematical Utilities

- **`od`**: Octal, decimal, hex, and byte dump filter:
  - `-A <d|o|x|n>`: Base address formatting.
  - `-t <type>`: Type specifier (`c`, `x`, `u`, `d`, `o`).
  - `-b`, `-c`, `-x`: Quick single/two-byte octal, character, or hexadecimal
    dumps.
  - `-j <skip>`, `-N <len>`: Byte range controls.

  ```bash
  echo "Hello World" | od -c
  od -A x -t x1 -N 32 binary.dat
  ```

- **`pr`**: Paginate and format text files for printing:
  - `-h <hdr>`: Page header title.
  - `-l <len>`, `-w <width>`: Page dimensions.
  - `-d`: Double-space lines.
  - `-n`: 5-digit line numbering.
  - `-t`: Suppress top and bottom 5-line headers and footers.

  ```bash
  pr -n -h "Build Log" build.log
  ```

- **`col` & `colcrt`**: Line feed and character formatting filters:
  - `col -b`: Strip backspaces and overstruck characters.
  - `colcrt - -2`: Suppress underlines and double-space CRT output.
- **`factor` & `primes`**: Integer prime factorization and prime number sequence
  generator:

  ```bash
  factor 1234567890
  # Output: 1234567890: 2 3 3 5 3607 3803

  primes 100 130
  # Output: 101, 103, 107, 109, 113, 127
  ```

- **`dc`**: Reverse-Polish notation (RPN) desk calculator supporting arbitrary
  expressions:
  - Supports `+`, `-`, `*`, `/`, `%`, `^`, `p` (print top), `n` (print pop), `f`
    (stack dump), `c` (clear), `d` (duplicate), `r` (reverse stack), `q` (quit).

  ```bash
  dc -e "15 7 + 2 * p"
  # Output: 44
  ```

- **`sponge`**: Soak standard input into memory before writing to target file,
  enabling safe in-place transformations in a single pipeline:

  ```bash
  sort numbers.txt | sponge numbers.txt
  grep "ERROR" system.log | sponge -a errors_archive.log
  ```

- **`ts`**: Prepend high-precision timestamps to every standard input line:
  - `-r`: Relative delta time elapsed since previous line.
  - `-s`: Elapsed time since execution startup.

  ```bash
  ping 127.0.0.1 | ts "[%Y-%m-%d %H:%M:%S]"
  ```

- **`calendar`**: Appointment and reminder calendar scanner matching current or
  upcoming dates (`-A days`, `-B days`, `-f calendar`).
- **`morse`**: Translate text to and from Morse code (`morse "SOS"` or
  `morse -d "... --- ..."`).
- **`rot13`**: Dedicated character rotation filter (equivalent to `caesar 13`).
- **`deroff`**: Strips roff/troff/nroff macros from document streams
  (`deroff -w` generates clean word lists).
- **`lookbib`**: Search bibliographic databases by keyword.
- **`chop`**: Splits binary files into byte chunks
  (`chop -b 1048576 -p chunk_ archive.bin`).
- **`leave`**: Interactive terminal alarm notifying you when it is time to
  depart (`leave +15` or `leave 1730`).
- **`devinfo`**: Windows system hardware device and CPU core hierarchy tree
  (`devinfo -v`).
- **`fuser`**: Identify and optionally signal processes holding open locks on
  files (`fuser -k file.dat`).
- **`signify`**: OpenBSD-style cryptographic file signing and verification
  (`signify -S|-V|-G`).
- **`sha512` & `sha384`**: Authentic 512-bit and 384-bit cryptographic digests
  with BSD output, quiet (`-q`), reverse (`-r`), and string (`-s`) options.

---

### Clipboard & Pasteboard (`pbcopy`, `pbpaste`)

Provides native macOS/Darwin pasteboard integration mapped to the Windows Global
Clipboard (`CF_UNICODETEXT`).

```bash
# Copy text, command output, or file contents to clipboard
cat id_rsa.pub | pbcopy
echo "Server deployed successfully" | pbcopy

# Paste clipboard contents into standard output or file
pbpaste > secret.key
pbpaste | grep "API_KEY"

# Use named secondary pasteboards (ruler, find, font)
echo "regex_pattern" | pbcopy -pboard find
pbpaste -pboard find
```

---

### File & Stream Processing

#### `tsort`: Kahn's Algorithm Topological Sort

Resolves directed dependency pairs into execution or build orders.

```bash
# Dependency pairs: 'task depends_on'
echo "compile test
test package
package deploy" | tsort
```

_Output:_

```text
compile
test
package
deploy
```

#### `colrm`: Column Removal Filter

Strips 1-based character columns from standard input:

```bash
# Remove columns 3 through 6
echo "123456789" | colrm 3 6
# Output: 12789

# Remove column 5 to end of line
echo "abcdefghij" | colrm 5
# Output: abcd
```

#### `lam`: File & Column Laminator

Merges multiple files line-by-line with custom separators:

```bash
lam -s " | " names.txt scores.txt grades.txt
```

#### `banner`: Classic 5x7 ASCII Block Banners

Generates large headers for terminal logs and automation milestones:

```bash
banner "STAGE 1"
```

---

### Text Transformations

- **`grep`**: Pattern matcher supporting `-E` (Extended regex), `-F` (fixed
  strings), `-i` (case-insensitive), `-v` (invert), `-c` (count), `-n` (line
  numbers), and `-r` (recursive search).
- **`sed`**: Stream editor supporting substitutions (`s/find/replace/g`),
  addresses (`1,10d`), and in-place file modifications (`-i`).
- **`awk`**: One True AWK interpreter supporting field delimiters (`-F`),
  variable assignments (`-v`), associative arrays, and pattern action blocks.
- **`cut`**: Extract character columns (`-c`) or delimited fields
  (`-d',' -f1,3`).
- **`tr`**: Translate characters (`tr 'a-z' 'A-Z'`), delete (`-d`), or squeeze
  repeated characters (`-s`).
- **`sort`**: Multi-key sorting with `-n` (numeric), `-h` (human-readable sizes
  like 10M, 2G), `-r` (reverse), and `-u` (unique).
- **`uniq`**: Filter adjacent matching lines with `-c` (occurrence count) and
  `-d` (duplicates only).
- **`wc`**: Word, line, and byte counters (`-l`, `-w`, `-c`, `-m`).
- **`diff`**: Line-by-line file and recursive directory comparison supporting
  unified (`-u`), context (`-c`), brief (`-q`), case-insensitive (`-i`), ignore
  all whitespace (`-w`), and report identical (`-s`).

  ```bash
  diff -u old_config.json new_config.json
  diff -r -q src_v1/ src_v2/
  ```

- **`patch`**: Applies unified diff patches to source files, with support for
  path stripping (`-p num`), reverse undo (`-R`), backups (`-b`), and silent
  mode (`-s`).

  ```bash
  patch -p1 < bugfix.patch
  patch -R -p1 < bad_change.patch
  ```

- **`xxd`**: Hexadecimal dumper and reverse binary patcher:

  ```bash
  # Hex dump with 16-byte columns
  xxd firmware.bin
  # Convert raw binary to plain hex string and back
  echo "secret" | xxd -p > hex.txt
  xxd -r hex.txt restored.bin
  # Generate C include byte array header
  xxd -i payload.bin payload.h
  ```

---

### Filesystem Navigation

- **`ls`**: High-performance directory lister featuring vertical multi-column
  alignment, `-l` (detailed listing), `-h` (human-readable sizes), `-a` / `-A`
  (hidden files), `-F` (file type badges `/`, `*`, `@`), and BSD total block
  counts.
- **`tree`**: ANSI-colored recursive directory hierarchy tree with depth limit
  (`-L depth`), directory-only mode (`-d`), file sizes (`-h`), and permission
  flags (`-p`):

  ```bash
  tree -L 2 -h src/
  ```

- **`truncate`**: Instant zeroing, shrinking, or extending of file sizes via
  Win32 `SetEndOfFile`:

  ```bash
  # Truncate active log file to 0 bytes
  truncate -s 0 server.log
  # Extend file to 500 MB
  truncate -s 500M sparse.img
  ```

- **`chflags`**: Manage NTFS attributes and strip Windows alternate data
  streams:

  ```bash
  # Set hidden and read-only attributes
  chflags hidden,readonly sensitive.doc
  # Unblock downloaded file by removing Zone.Identifier ADS stream
  chflags unblock downloaded_installer.exe
  ```

- **`shred`**: Securely wipe files by overwriting with cryptographically random
  bytes via `CryptGenRandom`:

  ```bash
  # 3 random passes, zero-fill, and unlink
  shred -u -z -v private_key.pem
  ```

- **`find`**: Traverses directory trees with `-name`, `-type` (`f`, `d`, `l`),
  `-maxdepth`, and `-exec cmd {} ;`.
- **`du` / `df`**: Disk usage by folder and filesystem capacity metrics.
- **`stat`**: Detailed file timestamp, inode, attribute, and size query.
- **`file`**: Magic byte detection identifying executables, scripts, images, and
  archives.

---

### Process Monitoring & System Helpers

- **`top`**: Real-time interactive system process monitor and dynamic resource
  dashboard:
  - `-b`: Batch mode: sequential plain-text output (ideal for automation,
    scripts, and logs).
  - `-d <delay>`: Refresh delay in seconds (default: `2.0s`).
  - `-n <iter>`: Number of iterations before automatically exiting.
  - `-p <pid>`: Monitor only the specified process ID.
  - Interactive hotkeys: `q` (quit), `P` (sort CPU), `M` (sort MEM), `T` (sort
    TIME), `N` (sort PID), `R` (reverse sort), `k` (kill process by PID),
    `s`/`d` (change refresh delay), `Space` (refresh immediately), `h`/`?`
    (help).

  ```bash
  # Launch interactive process dashboard
  top

  # Run with custom 1-second refresh delay
  top -d 1

  # Capture a one-shot process and CPU snapshot in batch mode
  top -b -n 1 | head -n 20
  ```

- **`watch`**: Periodically executes commands with full-screen console refresh
  and difference highlighting:

  ```bash
  watch -n 1 'ps aux | grep node'
  watch -n 2 'df -h'
  ```

- **`nice` / `renice`**: Process scheduling priority management mapped directly
  to Win32 Priority Classes:

  ```bash
  # Run background compilation at IDLE priority
  nice -n 19 clang -O2 project.c
  # Renice existing PID to Above Normal
  renice -n -5 4812
  ```

- **`lockf`**: Execution wrapper ensuring mutual exclusion via Win32
  `LockFileEx`:

  ```bash
  lockf -t 5 deploy.lock python build.py
  ```

- **`uuidgen`**: Generates RFC 4122 v4 GUIDs:

  ```bash
  uuidgen -n 5
  ```

- **`time`**: Measures elapsed real, user, and kernel CPU time of any utility.
- **`timeout`**: Enforces strict execution deadlines on commands (e.g.
  `timeout 10s ping 8.8.8.8`).
- **`doas`**: Execute a command with Administrator privileges (via Windows UAC)
  or as another user, streaming output inline back to the current terminal
  (using Windows ConPTY for interactive console/TUI applications):
  - `doas <command> [args...]`: Run `<command>` elevated inline in the current
    terminal (skips UAC if `zsh.exe` is already running elevated).
  - `-n`: Non-interactive mode; closes `stdin` in the elevated command (ideal
    for pipelines and scripts).
  - `-N`: Launch the elevated command in a new Administrator console window.
  - `-s`: Launch an elevated interactive shell (or run a command via shell).
  - `-u <user>`: Run as `<user>` (`user`, `.\user`, or `DOMAIN\user`), prompting
    for the user's password in-terminal via `CreateProcessWithLogonW`.

  ```zsh
  # Run a builtin or external command elevated inline
  doas chmod 600 secret.key
  doas iris C:\Windows\System32\drivers\etc\hosts

  # Pipe elevated output in the current shell
  doas -n netstat -ab | grep LISTENING

  # Open a new elevated zsh window or switch users
  doas -N -s
  doas -u DOMAIN\admin whoami
  ```

---

### File Transfer, Sync & Archive Utilities

#### `robocopy`: Robust File Copy for Windows

Native implementation of Windows Robocopy featuring directory mirroring, retry
intervals, exclusions, and authentic summary logging:

```bash
# Mirror directory tree (copy subdirs, remove deleted files in dest)
robocopy C:\Projects D:\Backups /E /MIR /R:2 /W:1
# Exclude specific files and directories
robocopy src dst /S /XF *.tmp *.log /XD .git node_modules
# List-only dry run
robocopy src dst /E /L
```

#### `xcopy`: Extended File & Directory Copy

```bash
# Copy directory tree including empty subdirectories, overwrite without prompt
xcopy C:\source D:\target /E /Y
# Copy only newer files or files changed on or after date
xcopy src dst /S /D /K
```

#### `rsync`: Incremental Remote/Local Sync

```bash
# Archive mode with verbosity and dry-run check
rsync -avn src/ dst/
# Fast incremental directory synchronization with deletion of extras
rsync -av --delete src/ dst/
```

#### `tar`: POSIX USTAR Tape Archive

Zero-dependency archive creator, lister, and extractor:

```bash
# Create tar archive from directory
tar -cvf release.tar -C build .
# List table of contents
tar -tvf release.tar
# Extract archive into target directory, stripping top-level folder
tar -xvf release.tar -C /opt/app --strip-components=1
```

#### `zip` & `unzip`: Standard PKZIP Compression & Extraction

Native PKZIP format archiving with zero external dependencies:

```bash
# Create zip archive recursively
zip -r backup.zip src/ docs/ README.md
# Inspect zip contents
unzip -l backup.zip
# Extract zip archive into directory
unzip backup.zip -d extracted_files/
```

---

## 6. Windows CMD.EXE & Registry Compatibility

### Authentic CMD Commands

`ntzsh` provides native compatibility for standard Windows batch and CMD
builtins:

- **`dir [/w] [/b] [/s] [/o:n]`**: Native directory listing identical to
  `cmd.exe`.
- **`copy <src> <dst>`**: Copies files with wildcard expansion support.
- **`move <src> <dst>`**: Moves or renames files across directories.
- **`del` / `erase [/s] [/q]`**: Deletes files or directories recursively.
- **`attrib [+/-r] [+/-h] [+/-s]`**: Displays and sets Windows NTFS file
  attributes.
- **`cls`**: Clears Windows console screen and attribute buffer.

### Process Management (`tasklist`, `taskkill`)

- **`tasklist [/fo TABLE|CSV|LIST] [/fi "STATUS eq RUNNING"]`**: Inspects
  running Windows processes.
- **`taskkill [/pid PID] [/im imagename] [/f]`**: Terminates processes
  forcefully or gracefully.

### Native Windows Registry Subsystem (`registry`)

Query, read, and write Windows Registry entries without spawning `reg.exe`:

```bash
# Read a registry key
registry query "HKCU\Software\Microsoft\Windows\CurrentVersion\Run"

# Read a specific registry value
registry get "HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion" ProductName
```

---

## 7. Shell Scripting & IEEE 754 Math

### 64-Bit Floating-Point Math (`$(( ... ))`)

Unlike standard Bash or POSIX shells that truncate arithmetic to integers,
`ntzsh` embeds an IEEE 754 64-bit double-precision floating-point math engine
directly inside `$(( ... ))`.

```bash
# Floating point arithmetic
echo $(( 10.5 / 2.5 ))
# Output: 4.200000

# Power and modulus
echo $(( 2 ** 8 ))
# Output: 256.000000

# Trigonometric and mathematical functions
echo $(( sin(3.1415926535 / 2) ))
# Output: 1.000000

echo $(( sqrt(144) + 5.2 ))
# Output: 17.200000
```

Supported functions: `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `sqrt`,
`cbrt`, `pow`, `abs`, `ceil`, `floor`, `round`, `log`, `log10`, `exp`.

---

### Variables, Parameter Expansion & Modifiers

`ntzsh` provides comprehensive POSIX and Z-Shell parameter expansion modifiers,
allowing powerful string slicing, trimming, and fallback defaults directly in
variable syntax:

```bash
# Fallback and Default Assignment
echo ${NAME:-"Default User"}     # Returns "Default User" if $NAME is unset or empty
echo ${CONFIG:="default.cfg"}    # Assigns "default.cfg" to $CONFIG if unset or empty
echo ${VERBOSE:+"--verbose"}     # Returns "--verbose" only if $VERBOSE is set
echo ${API_KEY:?"Key required"}  # Throws fatal error if $API_KEY is unset or empty

# String Length
text="Hello, ntzsh!"
echo ${#text}                    # Output: 13

# Substring Slicing (${var:offset:length})
v="Windows_NT_ZShell"
echo ${v:0:7}                    # Output: Windows
echo ${v:8:2}                    # Output: NT
echo ${v:11}                     # Output: ZShell

# Pattern Removal (Prefix & Suffix Trimming)
path="C:/Users/Administrator/build.tar.gz"
echo ${path#*/}                  # Remove shortest prefix: Users/Administrator/build.tar.gz
echo ${path##*/}                 # Remove longest prefix (basename): build.tar.gz
echo ${path%.*}                  # Remove shortest suffix: C:/Users/Administrator/build.tar
echo ${path%%.*}                 # Remove longest suffix: C:/Users/Administrator/build

# Substring Search & Replacement (${var/find/replace} and ${var//find/replace})
msg="apple banana apple orange"
echo ${msg/apple/pear}           # First match: "pear banana apple orange"
echo ${msg//apple/pear}          # Global match: "pear banana pear orange"

# Native Zsh Parameter Modifiers (:t, :h, :r, :e, :u, :l)
path="/usr/local/bin/archive.tar.gz"
echo ${path:t}                   # Tail / Basename: "archive.tar.gz"
echo ${path:h}                   # Head / Dirname: "/usr/local/bin"
echo ${path:r}                   # Root / Strip Extension: "/usr/local/bin/archive.tar"
echo ${path:e}                   # Extension: "gz"
echo ${path:t:r}                 # Chained Modifiers: "archive.tar"

str="hello world"
echo ${str:u}                    # Uppercase: "HELLO WORLD"
upper="HELLO WORLD"
echo ${upper:l}                  # Lowercase: "hello world"

# Dynamic Scripting Pseudo-Variables
echo "Random number: $RANDOM"           # Integer 0..32767
echo "Script uptime: $SECONDS s"        # Seconds since shell invocation
echo "Current line:  $LINENO"           # Line number in script
echo "Unix epoch:    $EPOCHSECONDS"     # Standard Unix seconds timestamp
echo "Microseconds:  $EPOCHREALTIME"    # High-precision fractional timestamp

# Zsh Array Operations & Slicing
fruits=(apple banana cherry date elderberry)
echo "First fruit:   ${fruits[1]}"       # Output: apple (1-based index)
echo "Last fruit:    ${fruits[-1]}"      # Output: elderberry (negative index)
echo "Fruit count:   ${#fruits[@]}"      # Output: 5
echo "Slice 2 to 4:  ${fruits[2,4]}"     # Output: banana cherry date
```

---

### Command-Line Option Parsing (`getopts`)

`ntzsh` embeds the complete POSIX `getopts` option parsing built-in:

```bash
# Syntax: getopts optstring name [args ...]
# Leading ':' in optstring activates silent error reporting

while getopts ":f:vh" opt; do
    case $opt in
        f)
            echo "Processing file target: $OPTARG"
            ;;
        v)
            echo "Verbose mode enabled"
            ;;
        h)
            echo "Usage: $0 [-f file] [-v] [-h]"
            exit 0
            ;;
        :)
            echo "Error: Option -$OPTARG requires an argument."
            exit 1
            ;;
        \?)
            echo "Error: Invalid option -$OPTARG"
            exit 1
            ;;
    esac
done
shift $(( OPTIND - 1 ))
```

---

### Interactive User Input (`read`)

`ntzsh` provides a high-performance `read` built-in supporting silent input,
timeouts, character limits, and array absorption:

```bash
# 1. Silent password/token input (-s) with inline prompt (-p):
read -s -p "Enter Secret Password: " PASSWORD
echo ""

# 2. Single-character decision prompt without waiting for Enter (-n 1):
read -n 1 -p "Do you want to proceed? [y/n]: " choice
echo ""

# 3. Automated input timeout in seconds (-t 5):
read -t 5 -p "Auto-continuing in 5s. Press Enter to abort: " key

# 4. Read space-delimited words directly into an array (-a):
read -a words -p "Enter three tags: "
echo "First tag: ${words[1]}, Second tag: ${words[2]}"
```

---

### Process Substitution (`<(cmd)` and `>(cmd)`)

`ntzsh` provides native POSIX process substitution via high-performance Win32
temporary FIFOs. Any command or utility expecting file path arguments can
consume or produce streaming data directly without managing manual temporary
files:

```bash
# Compare the output of two commands directly with diff:
diff -u <(sort server_a_users.txt) <(sort server_b_users.txt)

# Stream command output as file input:
cat <(echo "Generated on: $(date)")

# Stream output to an asynchronous consumer utility:
generate_audit_log > >(grep -i "CRITICAL" > critical_alerts.log)
```

---

### Pipeline Exit Status Tracking (`pipestatus` / `PIPESTATUS`)

Track and inspect the individual exit code of every stage in a multi-stage
pipeline:

- **`$pipestatus`**: Native Zsh 1-based array (`${pipestatus[1]}`,
  `${pipestatus[2]}`).
- **`$PIPESTATUS`**: Bash 0-based array (`${PIPESTATUS[0]}`,
  `${PIPESTATUS[1]}`).

```bash
# Execute a multi-stage pipeline:
cat access.log | grep "404" | wc -l

# Check full array of exit statuses:
echo "Pipeline statuses: $pipestatus"       # Outputs: 0 0 0

# Check exit code of specific stage:
echo "grep exit code: ${pipestatus[2]}"      # Zsh 1-based index (Stage 2)
echo "cat exit code: ${PIPESTATUS[0]}"       # Bash 0-based index (Stage 1)
```

---

### Redirection, Here-Documents & Here-Strings

Full standard POSIX I/O redirection operates seamlessly across all external
utilities, built-ins, and functions with zero external dependencies via Win32
anonymous pipes:

```bash
# Standard I/O and Error Redirection
cmd > file.txt                   # Redirect stdout (truncate)
cmd >> file.txt                  # Redirect stdout (append)
cmd 2> err.log                   # Redirect stderr
cmd 2>&1                         # Merge stderr into stdout
cmd &> all.log                   # Redirect stdout and stderr simultaneously

# Here-Strings (<<<)
# Pass string literals or expanded variables directly to stdin of any command:
cat <<< "Testing here-string stream processing"
grep "error" <<< "$LOG_DATA"

# Here-Documents (<< EOF and <<- EOF)
# Multi-line stream input terminated by a custom delimiter:
cat << EOF
====================================
  NTZSH AUTOMATED DEPLOYMENT SCRIPT
====================================
Timestamp: $(date)
Target: Windows x64 Native Runtime
EOF

# Use <<- EOF to strip leading tabs from lines:
cat <<- END_DOC
 First tabbed line
 Second tabbed line
END_DOC
```

---

### Subshell Environment & Working Directory Isolation

Execute complex compound commands in an isolated subshell using parentheses
`( ... )`. Any working directory changes (`cd`) or environment variable exports
(`export`) inside the subshell are sandboxed and will never pollute or modify
the parent shell environment:

```bash
# Working Directory Isolation:
pwd                              # Output: E:\ntzsh
( cd /c/Windows && pwd )         # Output: C:\Windows
pwd                              # Output: E:\ntzsh (Parent directory unchanged!)

# Environment Variable Isolation:
( export SECRET_TOKEN="xyz123"; echo "Inside: $SECRET_TOKEN" )
echo "Outside: $SECRET_TOKEN"    # Output: Outside: (Variable does not leak!)
```

---

### Signal Trapping (`trap`)

Intercept and handle lifecycle signals and shell terminations using the native
`trap` built-in:

```bash
# Syntax: trap 'action' SIGNAL...
# Supported Signals: EXIT (0), INT (2 / Ctrl+C), TERM (15)

# Automatic cleanup on script termination:
trap 'rm -f tmp_build.lock; echo "Cleaned up lockfile."' EXIT

# Graceful Ctrl+C interruption handler:
trap 'echo "Operation cancelled by user."; exit 1' INT

# Display currently registered traps:
trap

# Reset trap back to system default:
trap - EXIT
```

---

### Flow Control

#### `if` Conditionals

```bash
if [ -f "config.json" ]; then
    echo "Configuration exists"
elif [ -d "config" ]; then
    echo "Configuration directory detected"
else
    echo "No configuration found"
fi
```

#### `for` Loops

```bash
for file in *.c; do
    echo "Processing $file..."
    wc -l "$file"
done
```

#### `while` Loops

```bash
count=5
while [ $count -gt 0 ]; do
    echo "Countdown: $count"
    count=$(( count - 1 ))
done
```

#### `case` Pattern Matching

Execute conditional branches based on globbing pattern matching with `*`, `?`,
`[a-z]`, and `|` alternatives:

```bash
file="deployment_bundle.tar.gz"

case $file in
    *.tar.gz|*.tgz)
        echo "Gzip tar archive detected"
        tar -xzf "$file"
        ;;
    *.zip)
        echo "Standard Zip archive"
        unzip "$file"
        ;;
    *.c|*.h)
        echo "C source/header file"
        ;;
    *)
        echo "Unrecognized file format: $file"
        ;;
esac
```

#### C-Style Arithmetic `for (( init; cond; step ))` Loops

Direct 3-expression arithmetic looping evaluated via `ntzsh`'s IEEE 754 math
engine:

```bash
for (( i = 0; i < 5; i++ )); do
    echo "Iteration $i"
done
```

#### Interactive `select` Menus

Generates numbered menus prompting user input (`$PS3`, default `?#`):

```bash
select os in "Windows" "FreeBSD" "Linux"; do
    echo "Selected: $os (REPLY was $REPLY)"
    break
done
```

#### Extended Conditional Testing (`[[ ... ]]` and `[ ... ]`)

Evaluate file attributes, strings, numbers, globs, and regular expressions:

```bash
# Regex matching (=~)
if [[ "12345" =~ ^[0-9]+$ ]]; then
    echo "Numeric input verified"
fi

# File testing and glob equality (==)
if [[ $file == *.tar.gz ]]; then
    echo "Tarball detected"
fi
```

---

### Native Windows Batch Scripting Engine (.bat / .cmd)

`ntzsh` embeds an authentic, zero-dependency Windows Batch runtime engine
capable of executing complex native `.bat` and `.cmd` automation scripts without
invoking `cmd.exe`.

#### Batch Parameter Modifiers (`%~`)

Extract path components, file metadata, attributes, and unquote arguments
identically to authentic CMD:

- **`%~dp0`**: Drive and directory path of the executing script (e.g.
  `C:\Users\admin\`).
- **`%~f1`**: Full absolute canonical path of parameter `%1`.
- **`%~nx1`**: File name and extension of `%1` (e.g. `archive.tar.gz`).
- **`%~n1`**: Base file name without extension (e.g. `archive.tar`).
- **`%~x1`**: File extension only (e.g. `.gz`).
- **`%~s1`**: Short 8.3 Win32 filesystem path (e.g. `C:\PROGRA~1\`).
- **`%~a1`**: File attributes string (e.g. `--a------`, `d-r------`).
- **`%~z1`**: File size in bytes (e.g. `1048576`).
- **`%~t1`**: File modification date and time timestamp (`MM/DD/YYYY HH:MM`).
- **`%~1`**: Strips surrounding quotation marks from parameter `%1`.

#### Batch Parameter Shifting (`SHIFT`)

Shift command-line arguments down so scripts can process arbitrary numbers of
inputs:

```cmd
@echo off
:loop
if "%~1"=="" goto :done
echo Processing argument: %~1
shift
goto :loop
:done
```

- **`shift /1`**: Shifts starting at `%1` without modifying the `%0` script path
  identity.

#### Interactive Console Input (`CHOICE`)

Prompt users for single-key interactive decisions with optional timeout and
default selection:

```cmd
choice /c YNC /m "Do you want to proceed with deployment?"
if errorlevel 3 echo Cancelled
if errorlevel 2 echo No chosen
if errorlevel 1 echo Yes chosen

# Automated timeout after 5 seconds choosing default 'Y':
choice /c YN /t 5 /d Y /n /m "Accept license agreement [Y/N]?"
```

#### Conditionals & Multi-Line Blocks (`IF ... ELSE`)

Supports full CMD syntax with case-insensitivity (`/I`), negation (`NOT`),
existence, definition, and comparison operators:

```cmd
@echo off
if defined BUILD_RELEASE (
    echo Building Release Artifacts...
    call :build_release
) else (
    echo Building Debug Artifacts...
    call :build_debug
)

if /i "%ENV%"=="production" echo Running in Production Mode!
if exist "build\bin\zsh.exe" echo Build completed successfully!
if %ERRORLEVEL% equ 0 echo Previous command succeeded!
```

_Supported Comparison Operators:_ `EQU`, `NEQ`, `LSS`, `LEQ`, `GTR`, `GEQ`.

#### Loop Parsing (`FOR /F`)

Powerful tokenization and parsing of files, string literals, and command output:

```cmd
@echo off
:: Parse tokens from a delimited string:
for /f "tokens=1,2 delims= " %%a in ("alpha beta") do (
    echo First token: %%a, Second token: %%b
)

:: Parse system command output:
for /f "tokens=*" %%i in ('whoami') do (
    echo Current authenticated user: %%i
)

:: Parse structured CSV files:
for /f "skip=1 tokens=1,2 delims=," %%u in (users.csv) do (
    echo User: %%u, Email: %%v
)
```

#### Batch Variable Slicing & Substring Replacement

Extract substrings or replace text within environment variables matching
authentic CMD rules:

```cmd
set STR=HelloWindowsWorld
echo %STR:~0,5%         :: Substring starting at index 0, length 5: "Hello"
echo %STR:~5,7%         :: Substring starting at index 5, length 7: "Windows"
echo %STR:~-5%          :: Last 5 characters: "World"
echo %STR:~2,-2%        :: Drop first 2 and last 2 characters

:: Substring replacement: %VAR:find=replace%
set MYPATH=C:\Program Files\App
echo %MYPATH:\=/%       :: Replace backslashes: "C:/Program Files/App"
echo %STR:*Windows=New% :: Wildcard replace up to match: "NewWorld"
```

#### Loop Iterations (`FOR /L`, `FOR /R`, `FOR /D`, standard `FOR`)

`ntzsh` provides complete support for all CMD FOR loop varieties:

```cmd
:: Numeric Step Loop (FOR /L %%i IN (start, step, end) DO cmd):
for /l %%i in (1, 2, 9) do echo Number: %%i

:: Recursive Directory Walk (FOR /R [path] %%i IN (pattern) DO cmd):
for /r C:\MyProject %%f in (*.c) do echo Found C source: %%f

:: Directory Matching Only (FOR /D %%i IN (pattern) DO cmd):
for /d %%d in (*) do echo Directory: %%d

:: Standard Set Iteration (supports wildcards):
for %%f in (*.txt *.log) do echo Text file: %%f
```

#### Lexical Environment Rollback (`SETLOCAL` / `ENDLOCAL`)

`SETLOCAL` creates a snapshot of the current environment and localization state.
All variable definitions or modifications made inside a `SETLOCAL` block are
completely reverted upon calling `ENDLOCAL` (or when the batch script
terminates):

```cmd
@echo off
set CONFIG_NAME=Production
echo Outside setlocal: %CONFIG_NAME%

setlocal EnableDelayedExpansion
set CONFIG_NAME=Staging_Temporary
set TEMP_SECRET=12345
echo Inside setlocal: %CONFIG_NAME%
echo Inside delayed: !TEMP_SECRET!
endlocal

echo After endlocal: %CONFIG_NAME%         :: Restored to "Production"!
echo Secret after endlocal: [%TEMP_SECRET%]   :: Cleared and undefined!
```

#### Batch Delay & Pause (`TIMEOUT`)

Pause script execution for a specified number of seconds or until a key is
pressed:

```cmd
:: Wait 10 seconds or until user presses any key:
timeout /t 10

:: Wait 5 seconds, ignoring keyboard strokes (/nobreak):
timeout /t 5 /nobreak

:: Wait indefinitely until keypress:
timeout -1
```

#### Batch Dynamic Pseudo-Variables

`ntzsh` computes authentic CMD pseudo-variables dynamically on-the-fly:

- **`%RANDOM%`**: Random integer between `0` and `32767`.
- **`%DATE%`**: Current system date in local format (e.g. `Sun 11/29/2026`).
- **`%TIME%`**: Current system time with fractional seconds (e.g. `1:04:40.12`).
- **`%CD%`**: Current working directory in canonical Windows format
  (`C:\Projects\ntzsh`).
- **`%CMDEXTVERSION%`**: Returns `2` (Command Processor Extensions version).
- **`%ERRORLEVEL%`**: Exit code of the most recently executed command.

#### Batch Arithmetic (`SET /A`) Multi-Expressions & Bitwise

Evaluate comma-separated arithmetic chains and bitwise expressions:

```cmd
@echo off
set /a "a=10, b=20, c=a+b"
echo Sum: %c%

:: Bitwise AND, OR, XOR, shifts, and compound assignments:
set /a "flags=0x0F, mask=flags & 0x02, mask<<=2"
echo Computed: %mask%
```

#### Parenthesized Block Grouping with Stream Redirection

Execute multi-command blocks with stdout or stderr redirected in a single
pipeline:

```cmd
@echo off
(
    echo ====================================
    echo   BUILD REPORT: %DATE% %TIME%
    echo ====================================
    dir /b bin\*.exe
) > build_summary.txt

:: Single-line compound redirection:
( echo Starting setup & timeout /t 2 /nobreak & echo Complete ) >> setup.log
```

---

### Advanced Zsh, Bash & Batch Scripting Extensions

#### Control Flow, `errexit`, and `pipefail`
- **Nested Blocks & `elif`**: Multi-line `if ... elif ... else ... fi`, `while`/`until`/`for`/`select`..`done`, and `case ... esac` blocks support arbitrary nesting.
- **Strict Execution Options**:
  ```zsh
  setopt errexit pipefail    # or: set -e; set -o pipefail
  unsetopt errexit pipefail  # or: set +e; set +o pipefail
  ```

#### Associative Arrays, Namerefs, and Zsh Parameter Flags
- **Associative Arrays** (`typeset -A` / `declare -A`):
  ```zsh
  typeset -A hosts
  hosts[web]="10.0.1.10"
  hosts[db]="10.0.1.20"
  echo "${hosts[web]}"      # 10.0.1.10
  echo "${(k)hosts}"        # keys
  echo "${(v)hosts}"        # values
  ```
- **Function Namerefs** (`local -n` / `typeset -n` / `declare -n`):
  ```bash
  set_value() {
      local -n target=$1
      target="updated"
  }
  ```
- **Zsh Parameter Expansion Flags**:
  - `${(U)var}` (uppercase), `${(L)var}` (lowercase), `${(C)var}` (capitalize words), `${(f)var}` (flatten newlines to spaces), `${(k)map}` / `${(v)map}` (associative array keys/values).
- **`IFS` Word Splitting**: `read` respects the `IFS` environment variable (defaulting to space, tab, and newline).

#### Zsh Extended Glob Qualifiers & Compatibility Builtins
- **Glob Qualifiers** on wildcard arguments:
  - `*(.)` — regular files only
  - `*(/)` — directories only
  - `*(N)` — nullglob (expands to nothing if no matches)
  - `*(om)` / `*(om[1])` — sort by modification time newest-first (`[1]` takes the newest match)
- **`autoload` & `zstyle`**: Recognized as shell builtins for Zsh script compatibility.

#### Batch Engine Enhancements
- **Parenthesized `IF (...)` / `ELSE (...)` Blocks**: Supports nested parentheses and in-context `GOTO :label` / `EXIT /B` unwinding.
- **Caret (`^`) Line Continuation**: A trailing unescaped `^` at the end of a physical batch line joins the next line seamlessly.
- **`FOR /F` Token Ranges & Remainder**: Supports `tokens=1,2`, `tokens=1-3`, and `tokens=1,2*` (capturing the remaining unsplit line into the final loop variable).

---

## 8. Job Control & Background Tasks

Manage concurrent shell operations using standard POSIX job control:

```bash
# Launch a background process
fetch -o large_archive.zip https://example.com/archive.zip &
# Output: [1] 14820

# Check process ID of most recent background job
echo "Background PID: $!"

# List active jobs
jobs -l

# Suspend a running job using native NT process suspension
stop %1

# Resume suspended job in background
bg %1

# Bring job to foreground
fg %1

# Suspend an interactive foreground process in real time
# Press Ctrl+Z while a foreground command is running:
# Output: [1]+  Stopped                 <command>

# Signal process directly with native NtSuspendProcess / NtResumeProcess
kill -STOP 14820
kill -CONT 14820

# Wait for background jobs to finish before continuing
wait %1
echo "Download completed."
```

### Native Process Suspension & Job Resumption

`ntzsh` implements authentic Unix process suspension on Windows by leveraging
the native `NtSuspendProcess` and `NtResumeProcess` system calls in `ntdll.dll`
(with fallback to `SuspendThread` / `ResumeThread`). Unlike simple cooperative
polling, all worker threads and CPU execution slices in the child process are
immediately frozen on suspension and resumed on `fg` or `bg`.

- **Real-Time Foreground `Ctrl+Z` Interception**: While a foreground child
  process is running in an interactive console, pressing `Ctrl+Z` freezes the
  process tree, restores the shell's console mode, registers it in the job
  table as `Stopped`, and returns control to the prompt.
- **Win32 Job Object Grouping**: Foreground and background jobs are assigned to
  native Win32 Job Objects (`CreateJobObjectW` / `AssignProcessToJobObject`)
  for clean process-tree tracking.

### Process-Isolated Subshells (`fork` & Background `&`)

`ntzsh` provides POSIX-style process-isolated subshell execution on Windows via
**Logical State Forking (Spawn + Snapshot)**:

- **Full State Inheritance**: Both the `fork` builtin and background `&` jobs
  spawn a clean native `zsh.exe` child process and stream a snapshot of the
  parent shell's functions, indexed and associative arrays, aliases,
  autoloads, directory stack, shell options, and signal traps (`SIGINT`,
  `SIGTERM`) over an anonymous pipe, alongside the inherited Win32 environment.
- **True OS Process Isolation**: The forked child runs with its own Windows PID
  (`$$`), working directory, and variable state—changes to `cd` or variables
  inside the child never affect the parent shell.

```bash
# Run a command or script in an isolated child process and wait for its exit code
fork -c 'cd C:/Windows; my_func arg1'

# Run a single command directly in a forked child process
fork echo "isolated PID=$$"

# Fork in the background (-b), set $!, and wait for completion
fork -b -c 'my_func arg1; my_func arg2'
pid=$!
wait $pid

# Standard & background jobs also inherit parent functions, arrays, and aliases
my_func &
wait $!
```

| Option | Description |
| :--- | :--- |
| `-b` | Run the forked child in the background, register it in `jobs`, and set `$!` |
| `-c script` | Execute a single script string in the forked child |
| `-h`, `--help` | Display usage summary for `fork` |

---

## 9. Dynamic Module Loading (`zmodload`)

`ntzsh` supports run-time dynamic extension loading via standard Win32 C
dynamic-link libraries (`.dll` sidecars).

### Commands & Syntax

```bash
# Built-in virtual Zsh modules (no external DLL required)
zmodload zsh/datetime zsh/parameter zsh/zle zsh/util zsh/mathfunc

# Load an extension module (searches current directory and %PATH%)
zmodload my_plugin.dll

# List all currently active loaded modules
zmodload -l

# Unload an active module and invoke its cleanup handler
zmodload -u my_plugin
```

### Module Development Interface

Custom extensions can export the standard lifecycle callbacks:

```c
#include <windows.h>

__declspec(dllexport) int ntzsh_module_init(void *shell_ctx) {
    /* Register custom builtins, aliases, or system hooks */
    return 0; /* 0 on success */
}

__declspec(dllexport) void ntzsh_module_cleanup(void *shell_ctx) {
    /* Cleanup allocated resources before DLL unload */
}
```

---

## 10. Configuration Examples (zsh.ini)

`ntzsh 5.9` uses `zsh.ini` (located at `%USERPROFILE%\zsh.ini`) for baseline
declarative settings, and optionally sources `%USERPROFILE%\.zprofile`,
`%USERPROFILE%\.zshrc`, `%USERPROFILE%\.zlogin`, and `%USERPROFILE%\.zlogout`
for scripted environment, interactive customization, and login/logout hooks.

Below is an exhaustive `zsh.ini` configuration template. This file is
automatically created in `%USERPROFILE%\zsh.ini` on first run if not already
present:

```ini
# ==============================================================================
#                      ntzsh 5.9 Configuration File (zsh.ini)
#               Located at: %USERPROFILE%\zsh.ini (or %HOME%\zsh.ini)
# ==============================================================================

[Prompt]
# Format tokens: %n (user), %m (machine), %~ (cwd with ~), %# (# for admin, % for user)
format=%n@%m %~ %#
# 24-bit RGB ANSI colors (R;G;B)
user_color=130;170;255
host_color=255;203;107
cwd_color=199;146;234
symbol_color=195;232;141

[Aliases]
# Windows & POSIX convenience aliases
ll=dir /w
la=dir /a
ls=ls --color=auto
gs=git status
gp=git push
gl=git log --oneline
clip=pbcopy
paste=pbpaste

[Options]
# Automatic directory traversal when entering path name
autocd=on
# Command typo spell-checking correction
correct=on
# Strict POSIX compatibility mode
psox=off
```

---

## 11. Advanced Built-in Tools: Compression, Windows Terminal & Tab Completion

### 11.1 RFC 1951 Deflate & RFC 1952 Gzip Integration

`ntzsh 5.9` includes an embedded pure C99 implementation of RFC 1951 Deflate and
RFC 1952 Gzip decompression and compression with CRC32 integrity verification:

- **`tar -z` / `.tar.gz` / `.tgz` Support**: Create and extract compressed
  tarballs natively.

  ```bash
  tar -czvf project.tar.gz src/ build.bat
  tar -tzvf project.tar.gz
  tar -xzvf project.tar.gz -C dist/
  ```

- **PKZIP Deflate Compression (Method 8)**: `zip` automatically compresses files
  using LZ77 and Huffman coding when beneficial; `unzip` decompresses both
  Stored (0) and Deflated (8) entries.

  ```bash
  zip -r archive.zip folder/
  unzip -l archive.zip
  unzip -d output/ archive.zip
  ```

- **Standalone `gzip`, `gunzip`, and `zcat`**:

  ```bash
  gzip -k logfile.txt       # Creates logfile.txt.gz, keeps original
  zcat logfile.txt.gz | grep "ERROR"
  gunzip logfile.txt.gz     # Restores logfile.txt
  ```

### 11.2 Windows Terminal Integration (`wt` / `terminal`)

`ntzsh` detects at runtime whether it is running within Windows Terminal via
`WT_SESSION`:

- Check session status:

  ```bash
  wt -s
  # Outputs: Windows Terminal: ACTIVE (WT_SESSION=...) or NOT DETECTED
  ```

- Launch a new Windows Terminal window or tab:

  ```bash
  wt                        # Launches current directory in WT
  wt "ntzsh"                # Launches specific Terminal profile
  ```

- Command-line switch: `zsh.exe --wt` launches `ntzsh` inside Windows Terminal
  directly from shortcuts or PowerShell.

### 11.3 Custom Command Tab Completion (`compdef` / `compctl`)

`ntzsh` provides programmable flag and option completions. Typing a command
followed by `-` or `/` displays rich completion menus with inline descriptions:

- **Listing custom completions**: `compdef`
- **Registering options for a command**:

  ```bash
  compdef deploy --staging --production --dry-run --verbose
  compdef dock --build --up --down --ps
  ```

- **Deleting custom completions**: `compdef -d deploy`

### 11.4 Kubernetes, AWS & Azure Cloud-Native Support

`ntzsh 5.9` includes built-in conveniences tailored for modern cloud engineering
and DevOps workflows:

#### 1. Embedded JSON Filter (`jq`)

Process Kubernetes manifests, cloud configs, and AWS/Azure CLI responses without
external tools:

```bash
# Pretty-print JSON
cat cluster.json | jq .

# Extract specific fields
cat pod.json | jq -r .metadata.name

# Traverse arrays
cat services.json | jq -c .items[0].spec.ports

# Extract keys or element count
cat manifest.json | jq keys
cat manifest.json | jq length
```

#### 2. Kube, AWS & Azure Context Badges

`ntzsh` automatically detects your active cloud environments:

- **Kubernetes context**: Reads `$KUBECONFIG` or `%USERPROFILE%\.kube\config`
  and shows `(k8s:context_name)`.
- **AWS profile & region**: Inspects `$AWS_PROFILE`, `$AWS_REGION`,
  `$AWS_DEFAULT_REGION`, or `%USERPROFILE%\.aws\config` and renders
  `(aws:profile/region)`.
- **Azure subscription (`%A`)**: Reads `%USERPROFILE%\.azure\azureProfile.json`
  (or `$AZURE_CONFIG_DIR` / `$AZURE_SUBSCRIPTION_ID`) with mtime caching and
  renders `az:<subscription>` in sub-millisecond time.

#### 3. Native Azure Builtins (`azsub`, `azimds`, `azrest`)

Manage Azure contexts and query Azure APIs natively without spawning the Python
`az` CLI:

- **`azsub [name|id]`**: Lists all subscriptions from `azureProfile.json` with
  `*` on the active default, or switches the active subscription immediately and
  updates `AZURE_SUBSCRIPTION_ID`.
- **`azimds [token [resource]]`**: Queries the Azure Instance Metadata Service
  (`169.254.169.254`) on Azure VMs, Arc hosts, or containers for instance
  metadata or Managed Identity (MSI) OAuth2 tokens.
- **`azrest <METHOD> <path-or-url> [json-body]`**: Makes authenticated HTTPS
  calls to `https://management.azure.com/...` using `$AZURE_ACCESS_TOKEN` via
  native `wininet` (pair directly with `| jq .`).

#### 4. Deep Cloud Tab Completion

Typing `kubectl <Tab>`, `aws <Tab>`, or `az <Tab>` displays structured
completion menus:

- **`kubectl` subcommands and resources**: `get`, `describe`, `logs`, `exec`,
  `apply`, `delete`, `pods`, `services`, `deployments`, `namespaces`, `nodes`,
  `configmaps`, `secrets`.
- **`aws` service targets**: `s3`, `ec2`, `eks`, `ecs`, `lambda`, `iam`, `sts`,
  `cloudformation`, `logs`, `secretsmanager`, `ssm`.
- **`az` command groups & flags**: `login`, `account`, `group`, `vm`, `aks`,
  `acr`, `storage`, `keyvault`, `webapp`, `functionapp`, `network`, `monitor`,
  `ad`, `role`, `bicep`, `--resource-group`, `--subscription`, `--output`,
  `--query`.
- **`helm` subcommands**: `install`, `upgrade`, `list`, `uninstall`, `status`,
  `repo`, `template`.

---

## 12. Oh My Zsh, Compsys & Windows Environment Limitations

`ntzsh 5.9` includes dedicated compatibility layers for Oh My Zsh themes and
plugins, Zsh `compsys` completion scripts, and Windows-backed POSIX file and
agent emulation.

### 12.1 Oh My Zsh (`oh-my-zsh.sh`, Plugins & Themes)

- **Plugin & Function Loading**: Supports `$fpath`, `autoload -Uz`, automatic
  stripping of `#compdef` / `#autoload` headers, `emulate -L zsh` (local option
  scoping), `eval`, `print` (`-P`, `-r`, `-n`, `-l`), `printf -v`, `read -d`,
  `$(<file)` file slurping, and `zmodload` virtual modules (`zsh/datetime`,
  `zsh/stat`, `zsh/parameter`, `zsh/zleparameter`, `zsh/zpty`, `zsh/complist`).
- **Zsh Arrays, Flags & Parameters**:
  - 1-based indexed arrays, associative arrays (`typeset -A`), and namerefs
    (`typeset -n`).
  - Expansion flags: `(U)`, `(L)`, `(C)`, `(f)`, `(s:sep:)`, `(j:sep:)`, `(e)`,
    `(q)`, `(Q)`, `(k)`, `(v)`, and `(kv)`.
  - Array subscript search flags: `${arr[(i)pattern]}` (1-based index) and
    `${arr[(r)pattern]}` (matching element).
  - Live `zsh/parameter` & `zsh/zleparameter` associative lookups and
    `${+var}` / `$+var[key]` existence checks for `$commands[...]`,
    `$functions[...]`, `$aliases[...]`, `$widgets[...]`, `$options[...]`,
    `$dirstack`, `$userdirs[...]`, `$nameddirs[...]`, and `$jobstates[...]`.
- **Compound Control Flow & Hooks**:
  - Structured lexer and recursive-descent AST supporting nested/quoted
    `if`/`elif`/`else`/`fi`, `for`/`select`, `while`/`until`, `case`/`esac`,
    `{ ... } always { ... }`, compound redirections (`{ ... } > file`,
    `while IFS= read -r line; do ...; done < file`), compound pipelines
    (`for ... done | sort`), nested `<<EOF` / `<<-EOF` here-documents, and
    inline temporary assignments (`VAR=val cmd ...`).
  - Interactive ZLE widgets (`zle -N`), lifecycle hooks (`zle-line-init`,
    `zle-keymap-select`, `zle-line-pre-redraw`), `LBUFFER`/`RBUFFER`/`KEYMAP`,
    and OMZ hook arrays via `add-zsh-hook` (`precmd`, `preexec`, `chpwd`).
  - `setopt prompt_subst` for dynamic `$(...)` expansion inside `PROMPT`,
    `zparseopts` (`-D`, `-E`, `-A`, `-a`), `zsh/datetime` (`$EPOCHSECONDS`,
    `$EPOCHREALTIME`, `strftime`), and both `<(cmd)` / `>(cmd)` process
    substitution.

### 12.2 Compsys (`compinit`, `zstyle`, `compadd` & `compset`)

- **Core Lifecycle**: `compinit` scans `$fpath` for `#compdef` files and
  initializes `compstate`; `compaudit` verifies directory security against NTFS
  ACLs; `compdef` supports both static word lists and completion functions
  (`compdef _fn cmd`).
- **Context & Candidate Builtins**:
  - `zstyle` (`-s`, `-a`, `-b`, `-t`, `-T`) for context-sensitive completion
    configuration.
  - `compadd`, `compset` (`-P`, `-S`, `-n`/`-N`, `-q`), `compquote`, and live
    `compstate[nmatches]` / `compstate[insert]` / `compstate[context]`.
  - Standard `compsys` helper dispatchers: `_describe`, `_arguments`, `_files`,
    `_values`, `_tags`, `_requested`, `_wanted`, `_alternative`, `_message`, and
    `_call_program`.

### 12.3 Windows POSIX Emulation & Environment Limitations

- **Virtual POSIX Devices & Process Substitution**:
  - `/dev/null` maps to `NUL` and `/dev/tty` maps to `CONIN$` / `CONOUT$`.
  - `/dev/urandom` and `/dev/random` provide cryptographically random bytes via
    Windows `RtlGenRandom`, and `/dev/zero` provides zero-byte streams.
  - `/dev/stdin`, `/dev/stdout`, `/dev/stderr`, and `/dev/fd/<n>` duplicate the
    corresponding Win32 / CRT handles.
  - **Process Substitution (`<(cmd)`)**: Expands `<(cmd)` into a temporary file
    populated with `cmd`'s output (e.g., `diff <(echo a) <(echo b)`).
- **Virtual `/proc` Files**:
  - `/proc/cpuinfo`, `/proc/meminfo`, `/proc/uptime`, `/proc/loadavg`,
    `/proc/version`, `/proc/self/exe`, and `/etc/os-release` are synthesized
    from native Win32 APIs (`GetSystemInfo`, `GlobalMemoryStatusEx`,
    `GetTickCount64`, `GetModuleFileNameA`).
- **Shebang (`#!`) Script Execution**:
  - Extensionless scripts starting with `#!` (such as `#!/bin/sh`,
    `#!/bin/zsh`, or `#!/usr/bin/env python3`) are resolved and invoked with
    their target interpreter automatically.
- **Unprivileged Symlinks, Reparse Points & File Tests**:
  - `ln -s` / `ln -sf` use `CreateSymbolicLinkW` with
    `SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE` (supported without elevation
    when Windows Developer Mode is enabled).
  - `readlink` inspects NTFS reparse points (`FSCTL_GET_REPARSE_POINT`), and
    `readlink -f` canonicalizes paths via `GetFinalPathNameByHandleW`.
  - `test -L` / `-h` detects NTFS reparse points, `test -w` checks
    `FILE_ATTRIBUTE_READONLY`, and `test -x` checks executable extensions
    (`.exe`, `.com`, `.bat`, `.cmd`, `.ps1`), `MZ` PE headers, and `#!`
    shebangs.
- **Unicode & Native Win32 Wide-Char Boundary**:
  - Core path, redirection, and process launch APIs convert UTF-8 to UTF-16
    (`CreateFileW`, `CreateProcessW`, `CreateSymbolicLinkW`) so Unicode
    filenames work regardless of the host ANSI codepage.
  - The ZLE line editor uses UAX #29 grapheme-cluster segmentation and width
    calculation (`utf8_display_width`) for accurate cursor movement, backspace,
    and prompt alignment with multi-byte emojis, ZWJ sequences, and combining
    marks.
- **Host Identity & OS Reporting**:
  - `uname -r` queries the live Windows version via `RtlGetVersion`, and `id`
    resolves real Windows token user/group RIDs and names.
- **OpenSSH Agent Bridging**:
  - `ssh-agent -s` bridges Windows' native OpenSSH Authentication Agent named
    pipe (`\\.\pipe\openssh-ssh-agent`) and emits `SSH_AUTH_SOCK` /
    `SSH_AGENT_PID` exports compatible with `eval "$(ssh-agent -s)"`.
- **Known Windows Limitations**:
  - **POSIX Daemons & UNIX Sockets**: Third-party plugins that require Linux/macOS
    `AF_UNIX` socket daemons or tools (`tmux`, `systemd`, `dbus`, `gpg-agent`
    socket-passing) are not natively emulated on Windows and require external
    MSYS2, Git for Windows, or WSL installations.
  - **NTFS vs. POSIX Permissions**: `compaudit` and `zstat` inspect Windows NTFS
    attributes and DACLs rather than full Linux `chmod` mode bits.
  - **External Win32 Subprocesses**: Virtual `/proc/*` and `/etc/os-release`
    files are materialized into temp files when resolved by `ntzsh`, so external
    processes invoked directly outside `ntzsh` will not see virtual `/proc` paths.

---

_End of User Guide. For additional commands or manual entries, run
`help <command>` directly inside `ntzsh`._
