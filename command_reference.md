# ntzsh 5.9: Comprehensive Command & Built-in Reference Manual
*Copyright (C) 2026, PC/OpenSystems LLC. All rights reserved.*

This reference provides an exhaustive, classified guide to **all built-in commands and core utilities** integrated natively within `ntzsh 5.9` for Windows. Because every utility listed here is embedded directly inside `bin\zsh.exe`, they execute with near-zero latency, zero process-spawning overhead, and full support for Win32 pipelines and redirections.

---

## Table of Contents
1. [Core Shell Built-ins](#1-core-shell-built-ins)
2. [Directory Navigation & Directory Stack](#2-directory-navigation--directory-stack)
3. [Interactive Editor (ZLE) & Keymaps](#3-interactive-editor-zle--keymaps)
4. [Job Control & Process Suspension](#4-job-control--process-suspension)
5. [Dynamic Module Loading (`zmodload`)](#5-dynamic-module-loading-zmodload)
6. [Windows CMD & Batch Built-ins](#6-windows-cmd--batch-built-ins)
7. [BSD Text & Stream Processing Utilities](#7-bsd-text--stream-processing-utilities)
8. [BSD Filesystem, File & Path Utilities](#8-bsd-filesystem-file--path-utilities)
9. [BSD Network, Sockets & Diagnostic Utilities](#9-bsd-network-sockets--diagnostic-utilities)
10. [BSD Cryptographic Digests & File Signing](#10-bsd-cryptographic-digests--file-signing)
11. [BSD Process, System & Hardware Utilities](#11-bsd-process-system--hardware-utilities)
12. [BSD Data Encoding, Dumps & Conversions](#12-bsd-data-encoding-dumps--conversions)
13. [BSD Mathematics, Primes & Desk Calculators](#13-bsd-mathematics-primes--desk-calculators)
14. [BSD Helpers, Timers & Terminal Tools](#14-bsd-helpers-timers--terminal-tools)
15. [File Transfer, Synchronization & Archive Utilities](#15-file-transfer-synchronization--archive-utilities)

---

## 1. Core Shell Built-ins

| Command | Syntax | Description |
| :--- | :--- | :--- |
| `echo` | `echo [-n] [-e] [arg ...]` | Print arguments separated by spaces. `-n` suppresses trailing newline; `-e` enables backslash escapes (`\n`, `\t`, `\x1b`). |
| `printf` | `printf format [arguments ...]` | Format and print arguments according to standard ANSI C printf format specifiers. |
| `pwd` | `pwd [-L \| -P]` | Print the current working directory. `-L` displays logical path; `-P` displays physical resolved path. |
| `export` | `export [name[=value] ...]` | Mark shell variables to be exported to the environment of subsequently executed child processes. |
| `unset` | `unset [-v \| -f] name ...` | Remove variable or function definitions from the shell runtime environment. |
| `local` / `typeset` | `local [name[=value] ...]` | Declare variables with local scope inside functions, or assign type attributes. |
| `alias` | `alias [name[=value] ...]` | Define command aliases or list all currently active aliases when invoked without arguments. |
| `unalias` | `unalias [-a] name ...` | Remove defined aliases. `-a` removes all defined aliases. |
| `source` / `.` | `source file [args ...]` | Read and execute commands from the specified file within the current shell environment context. |
| `which` | `which [-a] name ...` | Locate a command in `%PATH%`, reporting whether it is a shell builtin, alias, function, or executable. |
| `whereis` | `whereis name ...` | Locate binary executables and documentation paths for specified command names. |
| `history` | `history [-c] [-d offset] [n]` | Display the interactive command history list with line numbers. `-c` clears history. |
| `setopt` | `setopt [option_name ...]` | Enable shell options (e.g., `setopt autocd`, `setopt transient`, `setopt correct`). |
| `unsetopt` | `unsetopt [option_name ...]` | Disable shell options. |
| `emulate` | `emulate [zsh \| sh \| ksh \| csh]` | Set shell compatibility rules and syntax parsing mode to emulate specific shell environments. |
| `psox` | `psox [on \| off]` | Quick toggle for POSIX scripting mode compliance and strict variable expansion. |
| `wt` / `terminal` | `wt [-s \| --status] [profile]` | Windows Terminal session auto-detection (`WT_SESSION`), status check, or tab/profile launcher. |
| `compdef` / `compctl` | `compdef [-d] [command [word ...]]` | Define, list, or delete programmable tab completions and options for commands. |
| `clear` | `clear [-x]` | Clear console screen buffer and scrollback history. |
| `help` | `help [command]` | Display comprehensive interactive help and usage syntax for built-ins and core utilities. |
| `self-test` | `self-test` (or `zsh --self-test`) | Execute comprehensive internal regression self-test battery (45 tests verifying math eval, path utils, regex, crypto digests, jq, coreutils, top, environment, pipelines, quoting, parser isolation, scope, and redirection recovery). |
| `exit` | `exit [status_code]` | Exit the `ntzsh` shell session, returning the specified exit code (default: `$?`). |
| `return` | `return [status_code]` | Return from an active shell function or sourced script with the specified exit status. |
| `break` | `break [n]` | Exit from within an enclosing `for`, `while`, or `until` loop (optionally `n` levels). |
| `continue` | `continue [n]` | Resume the next iteration of an enclosing loop. |
| `trap` | `trap ['action'] [signals ...]` | Register interceptor commands to execute upon receiving signals (`INT`, `TERM`, `EXIT`). Run with no arguments to list active traps. |
| `read` | `read [-r] [-s] [-p prompt] [-n count] [-t timeout] [-a array] [var ...]` | Read line from standard input with silent echo (`-s`), char limit (`-n`), timeout (`-t`), prompt (`-p`), or array assignment (`-a`). |
| `getopts` | `getopts optstring name [args ...]` | Parse command-line options and positional parameters, setting `$OPTIND` and `$OPTARG`. Leading `:` enables silent error mode. |
| `eval` | `eval [arg ...]` | Construct a command line by concatenating arguments and execute it within current shell context. |
| `test` / `[` | `test expr` or `[ expr ]` | Evaluate conditional expressions (file tests `-f`, `-d`, string tests `-z`, `-n`, `=`). |
| `[[` | `[[ expr ]]` | Extended conditional testing supporting regex matching (`=~`) and glob matching (`==`). |

---

## 2. Directory Navigation & Directory Stack

| Command | Syntax | Description |
| :--- | :--- | :--- |
| `cd` | `cd [-L \| -P] [dir \| ~ \| - \| -N] \| cd old new` | Change working directory. Supports `/` and `\` paths, user home `~`, previous directory `-`, directory stack index `-N`, and quick string replacement `cd old new`. |
| `pushd` | `pushd [dir]` | Navigate to directory and push it onto the internal directory stack. Automatically maps temporary drive letters for UNC network paths (`\\server\share`). |
| `popd` | `popd` | Pop the top directory off the stack and navigate into it, automatically releasing any temporary UNC drive letters. |
| `dirs` | `dirs [-v] [-c]` | Display the current directory stack. `-v` displays numbered 1-based entries; `-c` clears stack. |

---

## 3. Interactive Editor (ZLE) & Keymaps

| Command | Syntax | Description |
| :--- | :--- | :--- |
| `bindkey` | `bindkey [-e \| -v]` | Set or inspect Z-Shell Line Editor keymap mode. `-e` activates Emacs keybindings; `-v` activates Vi modal editing. |

---

## 4. Job Control & Process Suspension

| Command | Syntax | Description |
| :--- | :--- | :--- |
| `jobs` | `jobs [-l \| -p \| -r \| -s] [job_id ...]` | List all background and stopped jobs. `-l` lists PIDs; `-p` prints PIDs only; `-r` filters running; `-s` filters stopped. |
| `fg` | `fg [job_spec]` | Bring a background or suspended job to the foreground and await completion. Defaults to `%+`. |
| `bg` | `bg [job_spec ...]` | Resume one or more suspended jobs in the background using native NT process resumption. |
| `stop` | `stop [job_spec ...]` | Suspend running jobs immediately using native NT process suspension (`NtSuspendProcess`). |
| `wait` | `wait [job_id \| pid ...]` | Await completion of specified background jobs or PIDs and return final exit status. |

---

## 5. Dynamic Module Loading (`zmodload`)

| Command | Syntax | Description |
| :--- | :--- | :--- |
| `zmodload` | `zmodload [-l \| -u] [module_or_dll]` | Dynamically load, list, or unload runtime Win32 C dynamic-link library (`.dll`) extensions with exported `ntzsh_module_init` and `ntzsh_module_cleanup` lifecycles. |

---

## 6. Windows CMD & Batch Built-ins

| Command | Syntax | Description |
| :--- | :--- | :--- |
| `dir` | `dir [/w] [/b] [/s] [/o:n] [path]` | Authentic Windows directory listing identical to `cmd.exe`. |
| `copy` | `copy <source> <destination>` | Copy files with native wildcard and destination folder expansion. |
| `move` | `move <source> <destination>` | Move or rename files and directories across filesystem paths. |
| `del` / `erase` | `del [/s] [/q] <path>` | Delete files. `/s` deletes from all subdirectories; `/q` enables quiet mode. |
| `attrib` | `attrib [+/-r] [+/-h] [+/-s] [file]` | Display or modify Windows NTFS file attributes (Read-only, Hidden, System). |
| `cls` | `cls` | Clear the active Windows console screen and video attribute buffer. |
| `tasklist` | `tasklist [/fo TABLE\|CSV\|LIST]` | Inspect active Windows system processes and memory utilization. |
| `taskkill` | `taskkill [/pid PID] [/im name] [/f]` | Terminate running Windows processes by process ID or image name. |
| `registry` | `registry query \| get <key> [val]` | Query and read Windows Registry keys without spawning external `reg.exe`. |
| `choice` | `choice [/c choices] [/t sec /d def] [/m msg]` | Prompt user for single-key console decision with timeout and default fallback. |
| `timeout` | `timeout [/t] <sec> [/nobreak]` | Pause batch execution for specified seconds or until a key is pressed. |
| `call` | `call [:label \| script.bat] [args]` | Call a batch subroutine or secondary batch script within current batch context. |
| `goto` | `goto :label` | Jump execution to a designated `:label` within a batch script. |
| `shift` | `shift [/n]` | Shift batch command-line parameters down by one (or starting at index `/n`). |
| `set` | `set [VAR=VAL] \| set /a expr \| set /p VAR=prompt` | Set environment variables, evaluate arithmetic expressions with comma chaining and bitwise ops (`/a`), or prompt user for input (`/p`). |
| `setlocal` | `setlocal [EnableDelayedExpansion]` | Create a lexical environment snapshot, localizing environment changes. |
| `endlocal` | `endlocal` | Revert all environment variable modifications made since the preceding `setlocal`. |

---

## 7. BSD Text & Stream Processing Utilities

| Command | Syntax | Description |
| :--- | :--- | :--- |
| `grep` | `grep [-E\|-F\|-i\|-v\|-c\|-l\|-n\|-o\|-q\|-r] pattern [file ...]` | Fast regular expression pattern matcher (BRE, ERE `-E`, Fixed `-F`, case-insensitive `-i`). |
| `sed` | `sed [-n] [-e script] [-i] [file ...]` | Stream editor performing substitutions (`s/find/repl/g`), deletions (`1,5d`), and in-place edits (`-i`). |
| `awk` | `awk [-F sep] [-v var=val] 'program' [file ...]` | Full-featured pattern-directed scanning and processing language. |
| `cat` | `cat [-n] [-b] [-s] [-v] [file ...]` | Concatenate and display files. `-n` numbers lines; `-b` numbers non-empty lines; `-s` squeezes blank lines. |
| `cut` | `cut [-b list] [-c list] [-d delim -f list] [file ...]` | Extract character columns or delimited fields from input lines. |
| `tr` | `tr [-c] [-d] [-s] string1 [string2]` | Translate, delete (`-d`), or squeeze (`-s`) characters from standard input. |
| `sort` | `sort [-n] [-r] [-u] [-h] [-k key] [file ...]` | Sort lines of text. `-n` numeric sort; `-h` human sizes; `-r` reverse; `-u` unique. |
| `uniq` | `uniq [-c] [-d] [-u] [-i] [file ...]` | Report or filter adjacent repeated lines. `-c` adds occurrence counts; `-d` duplicates only. |
| `wc` | `wc [-l] [-w] [-c] [-m] [file ...]` | Print line count (`-l`), word count (`-w`), byte count (`-c`), or char count (`-m`). |
| `head` | `head [-n count \| -c bytes] [file ...]` | Output the first part (default: 10 lines) of files. |
| `tail` | `tail [-n count \| -c bytes \| -f] [file ...]` | Output the last part of files. `-f` follows growing files. |
| `tee` | `tee [-a] [file ...]` | Duplicate standard input stream to standard output and one or more files (`-a` appends). |
| `comm` | `comm [-1] [-2] [-3] file1 file2` | Compare two sorted files line by line, reporting unique and common lines. |
| `column` | `column [-t] [-s sep] [-c width] [file ...]` | Format input lines into aligned columns (`-t` creates tabular view). |
| `paste` | `paste [-d delim] [-s] [file ...]` | Merge lines of files horizontally separated by delimiters. |
| `fold` | `fold [-b] [-s] [-w width] [file ...]` | Wrap input lines to fit a specified maximum column width (default: 80). |
| `expand` | `expand [-t tabstops] [file ...]` | Convert tab characters into equivalent spaces. |
| `unexpand` | `unexpand [-a] [-t tabstops] [file ...]` | Convert spaces back into tab characters. |
| `dos2unix` | `dos2unix [-k] [-q] [-v] [-f] [-s] [-m] [-r] [-n in out] [file ...]` | Convert DOS/Windows (CRLF) and Mac (CR) line endings to Unix (LF) format in-place or via stdin. |
| `unix2dos` | `unix2dos [-k] [-q] [-v] [-f] [-s] [-m] [-r] [-n in out] [file ...]` | Convert Unix (LF) line endings to DOS/Windows (CRLF) format in-place or via stdin without doubling CRLFs. |
| `rev` | `rev [file ...]` | Reverse the order of characters in each line. |
| `fmt` | `fmt [-w width] [-c] [file ...]` | Simple optimal text formatter wrapping paragraphs to width. |
| `look` | `look [-d] [-f] prefix [file]` | Display lines beginning with prefix from sorted dictionary or files. |
| `jot` | `jot [-r] [-w fmt] [reps [begin [end [step]]]]` | High-speed generator of sequential, random, or formatted numeric and string sequences. |
| `nl` | `nl [-b type] [-d delim] [-w width] [file ...]` | Line numbering filter formatting structured documents. |
| `join` | `join [-1 field] [-2 field] [-t sep] file1 file2` | Relational join of lines of two sorted files on common fields. |
| `colrm` | `colrm [start [stop]]` | Column removal filter stripping 1-based character ranges from lines. |
| `lam` | `lam [-s sep] [-t delim] file ...` | Laminate and interleave lines of multiple files side-by-side. |
| `vis` | `vis [-c \| -l \| -o \| -w] [file ...]` | Visually display control and non-printable bytes using clean escape sequences. |
| `unvis` | `unvis [file ...]` | Decode and revert files encoded with `vis` back to raw binary bytes. |
| `rs` | `rs [-t] [-c sep] [-C sep] [rows [cols]]` | Reshape and transpose data arrays between rows and columns. |
| `col` | `col [-b] [-f] [-x]` | Filter out backspace control characters and handle reverse line feeds. |
| `colcrt` | `colcrt [-] [-2] [file ...]` | Filter half-lines, suppress underlines, and format text for terminal display. |
| `jq` | `jq [-r \| --raw-output] [-c \| --compact-output] [filter] [file]` | Pure C99 lightweight JSON processor. Supports `.`, `.field`, `.field.sub`, `.items[]`, `.items[0]`, `keys`, `length`. |
| `pr` | `pr [-h hdr] [-l len] [-w width] [-d] [-n] [-t] [file ...]` | Paginate text files for printing with headers, line numbering, and double spacing. |
| `od` | `od [-A base] [-t type] [-b \| -c \| -x] [file ...]` | Octal, decimal, hex, and byte dump filter with address formatting. |
| `sponge` | `sponge [-a] <file>` | Soak standard input into memory before writing to disk, enabling safe in-place file piping. |
| `ts` | `ts [-r \| -s] [format]` | Prepend high-precision timestamps to every incoming line of standard input. |
| `csplit` | `csplit [-f prefix] [-k] file pattern ...` | Split a file into context pieces based on matching lines or regular expressions. |
| `deroff` | `deroff [-w] [file ...]` | Strip roff, troff, and nroff macro constructs from text streams (`-w` generates word lists). |
| `lookbib` | `lookbib <database> [keywords ...]` | Search and retrieve bibliographic database records matching keywords. |
| `chop` | `chop [-b bytes] [-p prefix] [file]` | Split binary files into fixed-size byte chunks. |
| `rot13` | `rot13 [file ...]` | Rotate alphabetic characters by 13 positions (Caesar cipher variant). |
| `caesar` | `caesar [rotation] [file ...]` | Decrypt or encrypt text using Caesar substitution cipher with rotation offset. |
| `morse` | `morse [-d] [string ...]` | Translate text to and from International Morse code audio/visual symbols. |
| `more` | `more [file ...]` | Paginate screen view of files with basic scroll controls. |
| `less` | `less [file ...]` | Advanced terminal pager supporting forward and backward scrolling and regex searches. |
| `diff` | `diff [-u\|-U n] [-c] [-i] [-w] [-b] [-B] [-q] [-r] [-N] [-s] f1 f2` | Line-by-line 2-way file or recursive directory comparison (unified `-u`, context `-c`, brief `-q`). |
| `patch` | `patch [-p num] [-R] [-i patchfile] [-s] [-b] [-E] [target]` | Apply unified or context diff patch files to source files (`-R` reverses/undoes patch). |

---

## 8. BSD Filesystem, File & Path Utilities

| Command | Syntax | Description |
| :--- | :--- | :--- |
| `ls` | `ls [-l \| -a \| -A \| -h \| -1 \| -F \| -R \| -t \| -S \| -G] [path ...]` | List directory contents with multi-column alignment, metadata, and color support. |
| `find` | `find [path ...] [-name pat] [-type f\|d\|l] [-maxdepth n] [-exec cmd {} ;]` | Recursively traverse directory trees matching files by pattern and type. |
| `xargs` | `xargs [-n num] [-I rep] [-0] [cmd [args ...]]` | Build and execute command lines from standard input items. |
| `basename` | `basename string [suffix]` | Strip directory path prefixes and optional trailing suffixes from a path string. |
| `dirname` | `dirname string` | Strip the trailing filename component from a path string, returning the parent directory. |
| `realpath` | `realpath [-q] path ...` | Resolve relative paths, symlinks, and `..` into canonical absolute paths. |
| `touch` | `touch [-c] [-m] [-a] [-r ref] file ...` | Update access and modification timestamps of files, creating empty files if missing. |
| `stat` | `stat [-f fmt] [-r] file ...` | Display detailed filesystem metadata (size, attributes, timestamps, drive serial). |
| `file` | `file [-b] [-i] file ...` | Inspect magic bytes to determine file type (executables, scripts, images, archives). |
| `ln` | `ln [-s] [-f] target linkname` | Create NTFS directory junctions, symbolic links (`-s`), or hard links. |
| `readlink` | `readlink [-f] path ...` | Print the resolved target of a symbolic link or NTFS junction. |
| `du` | `du [-h] [-s] [-a] [-k] [path ...]` | Calculate disk usage and folder sizes recursively (`-h` human readable). |
| `df` | `df [-h] [-k] [path ...]` | Display filesystem capacity, used space, and free space across mounted drives. |
| `chmod` | `chmod [mode] file ...` | Set file permissions (mapped to Windows Read-Only / Normal file attributes). |
| `chown` | `chown [owner] file ...` | Inspect or set file ownership metadata. |
| `chgrp` | `chgrp [group] file ...` | Change group ownership of files. |
| `sync` | `sync` | Flush all dirty filesystem cache buffers and pending writes to physical disk media. |
| `mktemp` | `mktemp [-d] [-u] [-t prefix] [template]` | Create unique temporary files or directories safely within `%TEMP%`. |
| `split` | `split [-b byte_count] [-l line_count] [-d] [file [prefix]]` | Split large files into smaller byte or line chunks. |
| `cmp` | `cmp [-l \| -s] file1 file2` | Byte-by-byte comparison of two files, reporting offset and differing values. |
| `diff3` | `diff3 [-e] file1 file2 file3` | 3-way file comparison highlighting merge conflicts across three versions. |
| `shar` | `shar file ...` | Create shell archive scripts that unpack files automatically upon execution. |
| `tree` | `tree [-L depth] [-d] [-a] [-f] [-s] [-h] [-p] [dir ...]` | Recursive visual directory hierarchy tree rendered with ANSI box drawing lines and sizes. |
| `truncate` | `truncate [-c] -s [+|-|%]size[K|M|G|T] file ...` | Shrink or extend the size of files to specified lengths (Win32 `SetEndOfFile`). |
| `chflags` | `chflags [-R] [-v] flags file ...` | Modify NTFS file attributes (`hidden`, `system`, `readonly`, `archive`) and strip `Zone.Identifier`. |
| `shred` | `shred [-u] [-n iter] [-z] [-v] [-f] file ...` | Secure multi-pass cryptographic file wiper using `CryptGenRandom` with zero-fill and unlink. |

---

## 9. BSD Network, Sockets & Diagnostic Utilities

| Command | Syntax | Description |
| :--- | :--- | :--- |
| `nc` / `netcat` | `nc [-l] [-u] [-z] [-v] [-w timeout] [-p port] [host] [port]` | Winsock TCP/UDP Swiss Army knife: port scanner (`-z`), listening server (`-l`), streaming pipe. |
| `fetch` | `fetch [-o file] [-s] [-v] url` | Fast HTTP/HTTPS/FTP file downloader and streaming utility powered by WinINet. |
| `curl` | `curl [-o file] [-s] [-v] [-I] [-A agent] url` | Universal HTTP transfer utility supporting header fetches (`-I`) and streaming. |
| `ifconfig` | `ifconfig [-a \| -l \| -u \| -d \| -v] [interface]` | Query network interfaces, IP addresses, netmasks, and hardware MAC addresses. |
| `sockstat` | `sockstat [-4] [-6] [-c] [-l] [-p ports] [-P proto]` | Inspect active listening and connected sockets and process ownership. |
| `netstat` | `netstat [-a] [-n] [-r] [-s] [-p proto]` | Display TCP/UDP connections, IP routing tables (`-r`), and protocol statistics. |
| `ping` | `ping [-c count] [-s size] [-t timeout] [-i interval] [-q] host` | Send ICMP Echo Request packets to test host reachability and round-trip times. |
| `traceroute` | `traceroute [-m max_ttl] [-w wait] [-q nqueries] [-n] host` | Trace route hop path to destination host via progressive TTL packet probes. |
| `arp` | `arp [-a] [-d host]` | Query and display or clear the Windows kernel Address Resolution Protocol table. |
| `dig` / `drill` | `dig [@server] [-t type] [-x ip] [+short] host` | Full-featured DNS interrogator querying record types (`A`, `AAAA`, `MX`, `TXT`, `PTR`). |
| `whois` | `whois [-h server] domain` | Query public WHOIS registry databases for domain name registrations. |
| `host` | `host [-t type] domain` | Resolve domain names to IP addresses and reverse lookup IP pointers. |

---

## 10. BSD Cryptographic Digests & File Signing

| Command | Syntax | Description |
| :--- | :--- | :--- |
| `md5` / `md5sum` | `md5 [-q \| -r \| -s string] [file ...]` | Calculate RFC 1321 MD5 128-bit cryptographic message digests. |
| `sha1` / `sha1sum` | `sha1 [-q \| -r \| -s string] [file ...]` | Calculate NIST SHA-1 160-bit message digests. |
| `sha256` / `sha256sum` | `sha256 [-q \| -r \| -s string] [file ...]` | Calculate NIST SHA-256 256-bit cryptographic digests. |
| `sha384` / `sha384sum` | `sha384 [-q \| -r \| -s string] [file ...]` | Calculate NIST SHA-384 384-bit cryptographic digests. |
| `sha512` / `sha512sum` | `sha512 [-q \| -r \| -s string] [file ...]` | Calculate NIST SHA-512 512-bit cryptographic digests. |
| `cksum` | `cksum [file ...]` | Compute POSIX 32-bit checksum and byte count for files. |
| `sum` | `sum [-r \| -s] [file ...]` | Compute traditional BSD or System V 16-bit block checksums. |
| `signify` | `signify -S \| -V \| -G [-m msg] [-p pub] [-s sec]` | OpenBSD-style cryptographic signature generation, verification, and keypair generator. |

---

## 11. BSD Process, System & Hardware Utilities

| Command | Syntax | Description |
| :--- | :--- | :--- |
| `ps` | `ps [-aAefjlLuvx] [-o format] [-p pid]` | Process snapshot display supporting standard BSD `aux` flags and memory metrics. |
| `top` | `top [-b] [-d delay] [-n iter] [-p pid]` | Real-time system process and resource monitor with interactive sort hotkeys (`P`, `M`, `T`, `N`), process termination (`k`), and batch mode (`-b`). |
| `kill` | `kill [-s sig \| -sig] pid ...` | Send signals to processes. Supports `TERM` (15), `KILL` (9), `STOP` (17, kernel freeze), `CONT` (19). |
| `killall` | `killall [-v] [-i] [-sig] process_name ...` | Terminate all active processes matching specified executable names. |
| `pkill` | `pkill [-signal] [-f] [-i] [-n] [-o] [-v] [-x] [-c] pattern` | Signal processes matching regular expression or name patterns (supports `-f` full command line, `-n`/`-o` newest/oldest). |
| `pgrep` | `pgrep [-a] [-c] [-d delim] [-f] [-i] [-l] [-n] [-o] [-v] [-x] pattern` | Search active processes and print matching PIDs. Supports regex, `-a` full command line, `-l` names, `-n` newest, `-o` oldest. |
| `fuser` | `fuser [-k] [-s] [-u] [-v] [-signal] file ...` | Query file locks via Windows Restart Manager API; display locking PIDs, user, and process names; optionally kill (`-k`) with signals. |
| `devinfo` | `devinfo [-v]` | Print Windows device hardware hierarchy, ACPI nodes, and CPU core topology. |
| `uname` | `uname [-a] [-s] [-n] [-r] [-m] [-p]` | Print system operating system name, hostname, kernel release, and CPU architecture. |
| `id` | `id [-u] [-g] [-n] [-r] [user]` | Print current user security identifier (SID), username, and token group memberships. |
| `whoami` | `whoami` | Print the current authenticated domain and username. |
| `uptime` | `uptime` | Display system uptime, current time, and active session counts. |
| `free` | `free [-b \| -k \| -m \| -g \| -h]` | Display total, used, and free physical RAM and paging file memory metrics. |
| `vmstat` | `vmstat [-s] [interval [count]]` | Display virtual memory statistics, page fault counters, and memory load metrics. |
| `sysctl` | `sysctl [-a] [name[=value]]` | Query Windows kernel and hardware metrics (architecture, page size, core counts). |
| `pagesize` | `pagesize` | Print the system memory page size in bytes (4096 on x86_64). |
| `watch` | `watch [-n seconds] [-d] [-t] command [args ...]` | Periodically execute command with full-screen refresh and difference highlighting. |
| `nice` | `nice [-n prio] command [args ...]` | Execute command with modified Win32 Process Priority Class (Idle, Normal, High). |
| `renice` | `renice [-n prio] pid ...` | Dynamically alter the Win32 priority class of running processes by PID. |

---

## 12. BSD Data Encoding, Dumps & Conversions

| Command | Syntax | Description |
| :--- | :--- | :--- |
| `base64` | `base64 [-d] [-w cols] [file]` | Encode or decode standard RFC 4648 Base64 data streams. |
| `b64encode` | `b64encode [file] [name]` | UUEncode/Base64 stream encoder creating portable email/news attachments. |
| `b64decode` | `b64decode [-r] [-p] [file]` | Decode Base64/UUEncoded streams back to original binary files. |
| `hexdump` / `hd` | `hexdump [-C] [-b] [-c] [-d] [-o] [-x] [file ...]` | Hexadecimal, octal, decimal, and ASCII file byte dump formatter (`-C` canonical). |
| `strings` | `strings [-n min_len] [-o] [file ...]` | Extract and print sequences of printable characters from binary files. |
| `xxd` | `xxd [-c cols] [-p] [-r] [-i] [-l len] [-s seek] [in [out]]` | Precision hex dumper and reverse binary generator (`-r` reconstructs binary from hex). |

---

## 13. BSD Mathematics, Primes & Desk Calculators

| Command | Syntax | Description |
| :--- | :--- | :--- |
| `factor` | `factor [number ...]` | Print the prime factorization of integer numbers. |
| `primes` | `primes [start [stop]]` | Generate the sequence of prime numbers between specified ranges. |
| `dc` | `dc [-e expr] [file ...]` | Reverse-Polish notation (RPN) desk calculator supporting arbitrary expressions. |
| `seq` | `seq [-w] [-s sep] [first [incr]] last` | Generate sequences of numbers formatted with optional widths and separators. |
| `units` | `units [-q] [-v] [from-unit to-unit]` | Unit conversion tool converting lengths, volumes, masses, and data storage scales. |

---

## 14. BSD Helpers, Timers & Terminal Tools

| Command | Syntax | Description |
| :--- | :--- | :--- |
| `pbcopy` | `pbcopy [-pboard board]` | Copy standard input text directly into the Windows Global Clipboard (`CF_UNICODETEXT`). |
| `pbpaste` | `pbpaste [-pboard board]` | Output text contents from Windows Global Clipboard directly to standard output. |
| `calendar` | `calendar [-A days] [-B days] [-f file]` | Scan appointment calendar files and alert on events matching today or upcoming dates. |
| `leave` | `leave [+mins \| hhmm]` | Set a terminal reminder alarm warning you when it is time to depart. |
| `uuidgen` | `uuidgen [-n count] [-1]` | Generate RFC 4122 Version 4 random Globally Unique Identifiers (GUIDs). |
| `mkfifo` | `mkfifo [-m mode] name ...` | Create named FIFO pipes mapped natively to Win32 named pipes (`\\.\pipe\`). |
| `lockf` | `lockf [-s] [-t timeout] lockfile cmd [args]` | Execute command wrapped with mutual exclusion file locking via Win32 `LockFileEx`. |
| `banner` | `banner string ...` | Generate large 5x7 ASCII art block banners for logs and automation milestones. |
| `time` | `time command [args ...]` | Measure elapsed real wall-clock, user CPU, and kernel CPU time of a command. |
| `timeout` | `timeout [-s sig] duration command [args]` | Enforce strict execution time limits on commands, killing them if exceeded. |
| `sleep` | `sleep duration[s\|m\|h\|d]` | Suspend execution for a specified duration of seconds, minutes, or hours. |
| `yes` | `yes [string]` | Output an infinite stream of the specified string (default: `y`) until interrupted. |
| `true` | `true` | Return a successful zero (0) exit status code. |
| `false` | `false` | Return an unsuccessful non-zero (1) exit status code. |
| `cal` / `ncal` | `cal [-m month] [-y year] [-3]` | Display formatted calendar grids for current, specified, or adjacent 3 months. |
| `env` / `printenv` | `env [-i] [name=value ...] [cmd [args]]` | Display active environment variables or execute a command with modified environment. |
| `apply` | `apply [-n count] cmd arg ...` | Apply a command to successive groups of arguments. |
| `shuf` | `shuf [-e] [-n count] [file]` | Generate random permutations of lines or command arguments. |
| `script` | `script [-a] [file]` | Record all terminal input and output keystrokes into a typescript log file. |
| `tsort` | `tsort [file]` | Perform Kahn's topological sort on directed acyclic dependency pairs. |

---

## 15. File Transfer, Synchronization & Archive Utilities

| Command | Syntax | Description |
| :--- | :--- | :--- |
| `robocopy` | `robocopy <source> <dest> [files...] [/S] [/E] [/MIR] [/MOV] [/PURGE] [/L] [/XF ...] [/XD ...]` | Robust File Copy for Windows with authentic mirror sync, directory tree filters, and formatted statistics. |
| `xcopy` | `xcopy <source> <dest> [/S] [/E] [/Y] [/Q] [/F] [/L] [/H] [/R] [/T] [/U] [/K] [/D[:date]]` | Extended file and directory tree copy preserving attributes (`/K`), dates (`/D`), and read-only flags (`/R`). |
| `rsync` | `rsync [options] <source ...> <destination>` | Fast incremental file synchronization utility with `-a` (archive), `-v`, `-r`, `-u`, `--delete`, `-P`, and `--exclude`. |
| `tar` | `tar [-c\|-x\|-t] [-v] [-z] [-f archive] [-C dir] [-k] [--strip-components=n] [files ...]` | POSIX / BSD USTAR archive creation (`-c`), listing (`-t`), and extraction (`-x`) with pure C RFC 1952 Gzip compression (`-z`, `.tar.gz`, `.tgz`). |
| `zip` | `zip [-r] [-q] [-j] [-u] zipfile [files ...]` | Package and compress files into standard PKZIP archives (`-r` recursive, `-j` junk paths) with pure C RFC 1951 Deflate compression (method 8). |
| `unzip` | `unzip [-l] [-q] [-o] [-n] [-d outdir] [-p] zipfile` | Inspect table of contents (`-l`), test, and extract compressed files from PKZIP archives (supports Stored & Deflated). |
| `gzip` | `gzip [-d] [-c] [-k] [-f] [file ...]` | Compress files with RFC 1952 Gzip and RFC 1951 Deflate. `-d` decompresses; `-c` writes to stdout. |
| `gunzip` | `gunzip [-c] [-k] [-f] [file ...]` | Decompress Gzip files and archives (`.gz`, `.tgz`). |
| `zcat` | `zcat [file ...]` | Decompress and view contents of Gzip files to standard output without altering originals. |

---

*End of Command Reference. Run `help <command>` directly inside `ntzsh` for quick reference at any time.*
