# ntzsh: Native Z-Shell for Windows

> Ultra-fast, single-binary Z-Shell 5.9 clone and BSD runtime environment engineered natively for Windows — zero WSL, zero MSYS2/Cygwin DLLs, zero dependencies.

---

[![Platform](https://img.shields.io/badge/Platform-Windows%2010%20%7C%2011%20%7C%20Server-blue.svg)](https://github.com)
[![Architecture](https://img.shields.io/badge/Architecture-x64-green.svg)](https://github.com)
[![Size](https://img.shields.io/badge/Binary%20Size-%3C%201%20MB-orange.svg)](https://github.com)
[![License](https://img.shields.io/badge/License-BSD%203--Clause-blue.svg)](LICENSE)

---

## Overview

For years, developers and sysadmins who love Zsh on Linux and macOS were forced to make compromises on Windows:

* **WSL2** requires Hyper-V virtualization, consumes gigabytes of RAM, and introduces severe I/O slowdowns across filesystem boundaries (`/mnt/c`).
* **Git Bash / MSYS2 / Cygwin** rely on POSIX emulation DLLs (`msys-2.0.dll`, `cygwin1.dll`), suffer from slow process spawning, and create path translation headaches.

**`ntzsh` changes that.**

`ntzsh` is a clean, native C implementation of Zsh 5.9 compiled directly against the Win32 and NT subsystems. Weighing in at under **1 MB**, it launches in under 10 milliseconds, feels completely natural in Windows Terminal and PowerShell ConHost, and bundles over **85 full-featured BSD and POSIX core utilities** directly into the executable.

---

## Supported Operating Systems

`ntzsh` runs out of the box with zero runtime dependencies (no runtime installers, no VC++ redistributable packages required):

* Windows 8 and 8.1
* **Windows 11** (All editions, including 24H2)
* **Windows 10** (Home, Pro, Enterprise, Education — version 1809 and newer)
* **Windows Server 2025** (Desktop Experience and **Server Core**)
* **Windows Server 2022** (Desktop Experience and **Server Core**)
* **Windows Containers** (Ideal for lightweight Windows container images where WSL cannot run)

---

## Why ntzsh? Primary Use Cases

### 1. Modern DevOps & Cloud Engineering

* **Kubernetes (`kubectl`)**: Seamless JSON processing right out of the box with our built-in `jq` utility. Pipe and filter cluster states cleanly:

  ```zsh
  kubectl get pods -A -o json | jq '.items[] | {name: .metadata.name, status: .status.phase}'
  ```

* **AWS CLI & Azure Native Integration**: Parse AWS JSON streams with `jq`, get automatic `k8s`/`aws`/`az` prompt context badges (`%A` for Azure subscription), switch Azure subscriptions natively with `azsub`, fetch Managed Identity tokens via `azimds`, call Azure Resource Manager APIs directly with `azrest`, and get deep Tab completion for `kubectl`, `aws`, `helm`, and `az`:

  ```zsh
  aws ec2 describe-instances | jq '.Reservations[].Instances[] | {id: .InstanceId, state: .State.Name}'
  azsub my-prod-subscription
  azrest GET /subscriptions?api-version=2022-12-01 | jq '.value[].displayName'
  ```

### 2. Git & Developer Workflows

* **Git Status in RPROMPT**: Real-time Git branch caching built straight into the right-hand prompt (`RPROMPT`) with subsecond latency.
* **Line Ending Normalization (`dos2unix` / `unix2dos`)**: Built-in line ending converters resolve CRLF vs. LF script conflicts in-place or across pipes:

  ```zsh
  dos2unix build.sh
  git diff | grep "diff"
  ```

### 3. Windows Server & System Administration

* **Server Core Friendly**: Windows Server Core does not support WSL. `ntzsh` gives sysadmins a complete UNIX-grade toolkit on headless Windows Servers in a single static binary.
* **Instant File Lock Resolution (`fuser`)**: Leverages the native Windows **Restart Manager API** to pinpoint and unlock files holding sharing violations:

  ```zsh
  fuser -v locked_file.log     # Shows process name, PID, and user
  fuser -k locked_file.log     # Immediately terminates locking process
  ```

* **Process Filtering & Signaling (`pgrep` & `pkill`)**: Search and terminate processes by regex or image name without clumsy `taskkill /FI` syntax:

  ```zsh
  pgrep -l python
  pkill -9 node
  ```

### 4. CI/CD Build Pipelines & Automation

* Lightweight runner execution with zero environment provisioning overhead.
* **Hybrid CMD/Batch Engine**: Native compatibility with batch scripts (`.bat` / `.cmd`), supporting `CALL`, `GOTO`, and `SETLOCAL` while executing modern Zsh control flow (`if`, `for`, `while`, `case`).

---

## Highlights & Capabilities

| Feature | Description |
| :--- | :--- |
| **85+ Integrated Builtins** | Full implementations of `grep`, `sed`, `awk`, `jq`, `top`, `tar`, `zip`, `unzip`, `gzip`, `nc`, `sockstat`, `traceroute`, `diff`, `patch`, `tree`, `fuser`, `dos2unix`, `unix2dos`, `pgrep`, `pkill`, and many more. |
| **Z-Shell Line Editor (ZLE)** | Full Vi modal editing (`bindkey -v`) and Emacs mode (`bindkey -e`), syntax highlighting, Fish-style autosuggestions, auto-closing brackets/quotes, and interactive menu tab completion. |
| **Multidimensional History** | Incremental fuzzy reverse search (`Ctrl+R`) and historic command recall across sessions. |
| **Oh My Zsh & Compsys** | Compatible with `oh-my-zsh.sh` plugins and themes: `$fpath`, `autoload -Uz`, `emulate -L zsh`, `compinit`, `zstyle`, `compadd`, `compset`, `_arguments`, `_describe`, `zle -N` widgets, 1-based/associative arrays, and `zmodload` virtual modules (`zsh/datetime`, `zsh/stat`, `zsh/parameter`, `zsh/zleparameter`, `zsh/zpty`, `zsh/complist`). |
| **Native Azure & Cloud Context** | Built-in `azsub`, `azimds`, and `azrest` commands for subscription switching, IMDS/MSI tokens, and ARM REST calls, plus live `(k8s:...)`, `(aws:...)`, and `az:<subscription>` prompt badges and `kubectl`/`aws`/`az`/`helm` Tab completion. |
| **Adaptive Light/Dark Theme** | Automatically detects light vs. dark terminal backgrounds (OSC 11 / Win32 console attributes, overridable via `NTZSH_THEME=light\|dark`) and switches prompt, `RPROMPT`, and command-entry syntax highlighting to high-contrast colors. |
| **Native NT Job Control** | True process suspension and resumption (`Ctrl+Z`, `bg`, `fg`, `stop`) mapped directly to `NtSuspendProcess` and `NtResumeProcess`. |
| **UNC Network Paths** | Native `pushd \\server\share` automatically provisions and manages temporary network drive allocations. |
| **Cryptographic Digests & Signing** | Built-in `signify` (OpenBSD Ed25519 signing/verification), `sha512`, `sha384`, `sha256`, `md5`, and `cksum`. |
| **Built-in Self-Test Battery** | Instantaneous regression verification (`zsh --self-test` or `self-test`) executing 69 unit and end-to-end subsystem tests in under one second. |

---

## AI Policy & Transparency

At PC/OpenSystems LLC, we believe in full transparency regarding engineering methodologies:

* **AI Contribution**: **7% of the codebase** was generated or assisted by AI models.
* **Scope of AI Assistance**: AI tooling was utilized specifically for scaffolding algorithmic transformations in specialized BSD utilities (e.g. `jot`, `caesar`, `vis`/`unvis`), drafting boilerplate Win32 API glue code (such as Restart Manager struct bindings), and accelerating targeted regression bugfixes.
* **Human Engineering**: **93% of the codebase**—including the core AST parser, execution pipeline, job control mechanics, batch engine, line editor (ZLE), architecture, and security auditing—was designed, written, and verified by human software engineers at PC/OpenSystems LLC.

---

## Quick Start & Installation

### Option 1: Automated Windows Installer (Recommended)

A complete, self-contained release installer archive is available in the [`release/`](release) directory:
**`ntzsh-5.9-x64-installer.zip`**

#### What the Installer Does Automatically

1. **Deploys Binaries & Assets**: Installs `zsh.exe`, bundled documentation (`USER_GUIDE.md`, `command_reference.md`), and the official high-resolution icon (`zsh.png`) into `C:\Program Files\ntzsh`.
2. **Registers System PATH**: Appends `C:\Program Files\ntzsh\bin` to the machine-wide `PATH` and broadcasts `WM_SETTINGCHANGE` so every open console and future session recognizes `zsh` immediately without rebooting.
3. **Creates Windows Terminal Profile**: Scans and detects your Windows Terminal installations (stable, preview, and standalone builds) and **automatically creates an `ntzsh` profile** featuring:
   * **Profile Name**: `ntzsh`
   * **Custom Icon**: Bundled `zsh.png`
   * **Font Face**: Cascadia Code (11pt)
   * **Starting Directory**: `%USERPROFILE%`
   * **Commandline**: `C:\Program Files\ntzsh\bin\zsh.exe`

#### How to Install

1. Download and extract **`ntzsh-5.9-x64-installer.zip`**.
2. Right-click **`install.bat`** and select **Run as Administrator** (or run `install.ps1`).
3. Open Windows Terminal — you will immediately see **ntzsh** in your profile dropdown menu, or open any terminal and type:

   ```cmd
   zsh
   ```

#### Uninstallation

Run `uninstall.bat` (or `uninstall.ps1`) to cleanly remove `ntzsh` from `C:\Program Files\ntzsh`, remove it from the system `PATH`, and purge its profile from Windows Terminal settings.

---

### Option 2: Standalone / Portable Usage

Because `ntzsh` has zero external dependencies, you can also use it completely portably:

1. Copy `bin\zsh.exe` directly to any folder on your USB drive, server, or custom `PATH` directory.
2. Run `zsh.exe` directly from CMD, PowerShell, or Windows Terminal.

---

## Documentation

* [USER_GUIDE.md](USER_GUIDE.md): Comprehensive reference manual, prompt customization recipes, configuration (`zsh.ini`), and scripting guide.
* [command_reference.md](command_reference.md): Detailed syntax and parameter reference for all 85+ built-in commands.

---

## Building from Source

### Prerequisites

* Windows 10, 11, or Windows Server
* LLVM Clang compiler (`clang.exe` in `PATH` or at `C:\Program Files\LLVM\bin\clang.exe`)

### Compile

Run the included build script from CMD or PowerShell:

```cmd
build.bat
```

The compiled, optimized binary will be produced at `bin\zsh.exe`.

---

## License & Copyright

**ntzsh 5.9**  
*Copyright (C) 2026, PC/OpenSystems LLC. All rights reserved.*

This project is licensed under the terms of the **BSD 3-Clause License**. See the [LICENSE](LICENSE) file for details.
