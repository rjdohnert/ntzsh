/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "shell_help.h"
#include "shell.h"

#include <stdio.h>
#include <string.h>

static void help_banner(bool light, const char *title) {
    printf("%s%s\x1b[0m\n", light ? "\x1b[1;38;2;30;41;59m" : "\x1b[1;37m", title);
}

int builtin_help(Shell *self, int argc, char **argv) {
    const bool light = (self && self->prompt_light_bg);
    if (argc > 1) {
        const char *cmd = argv[1];
        if (_stricmp(cmd, "zmodload") == 0) {
            printf("ZMODLOAD [-u] [-l] [module_name_or_dll]\n\n"
                   "Load or unload dynamic Win32 C DLL modules and extensions.\n"
                   "  -l      List all currently loaded modules.\n"
                   "  -u      Unload specified module.\n"
                   "Searches for exported ntzsh_module_init / zsh_module_init entry points.\n");
            return 0;
        } else if (_stricmp(cmd, "case") == 0) {
            printf("CASE word IN [ [(] pattern [| pattern] ... ) commands ;;] ... ESAC\n\n"
                   "Execute commands based on pattern matching with globbing wildcards (*, ?, [a-z], |).\n");
            return 0;
        } else if (_stricmp(cmd, "select") == 0) {
            printf("SELECT name [IN word ... ;] DO commands ; DONE\n\n"
                   "Interactive terminal selection menu loop. Displays numbered options and prompts with $PS3.\n");
            return 0;
        } else if (_stricmp(cmd, "test") == 0 || strcmp(cmd, "[") == 0 || strcmp(cmd, "[[") == 0) {
            printf("TEST expression\n"
                   "[ expression ]\n"
                   "[[ expression ]]\n\n"
                   "Evaluate conditional expressions.\n"
                   "File tests: -f (file), -d (dir), -e (exists), -s (non-empty), -r/-w/-x (permissions).\n"
                   "String tests: -z (empty), -n (non-empty), = / == (equal), != (not equal).\n"
                   "Numeric tests: -eq, -ne, -lt, -le, -gt, -ge.\n"
                   "Extended [[ tests: =~ (regex matching), == (pattern globbing).\n");
            return 0;
        } else if (_stricmp(cmd, "timeout") == 0) {
            printf("TIMEOUT [/T] timeout [/NOBREAK]\n\n"
                   "Pause the command processor for a specified number of seconds or keypress.\n"
                   "  /T timeout    Wait time in seconds (-1 to 99999; -1 waits indefinitely).\n"
                   "  /NOBREAK      Ignore user keystrokes (wait specified time only).\n");
            return 0;
        } else if (_stricmp(cmd, "registry") == 0) {
            printf("%sNTZSH WINDOWS REGISTRY SUBSYSTEM\x1b[0m\n\n",
                   light ? "\x1b[1;38;2;0;120;135m" : "\x1b[1;36m");
            printf("Syntax:\n");
            printf("  registry read      <Hive\\Key> [ValueName]\n");
            printf("  registry write     <Hive\\Key> <ValueName> <Type> <Data>\n");
            printf("  registry delete    <Hive\\Key> <ValueName>\n");
            printf("  registry deletekey <Hive\\Key>\n");
            printf("  registry list      <Hive\\Key>\n\n");
            printf("Supported Hives: HKCU, HKLM, HKCR, HKU, HKCC\n");
            printf("Supported Types: SZ, EXPAND_SZ, DWORD, QWORD, BINARY\n");
            return 0;
        } else if (_stricmp(cmd, "emulate") == 0 || _stricmp(cmd, "psox") == 0) {
            printf("emulate / psox: Toggle POSIX (PSOX) shell compliance mode.\n");
            printf("Usage:\n  emulate sh | emulate zsh\n  psox on | psox off\n");
            return 0;
        } else if (_stricmp(cmd, "self-test") == 0 || _stricmp(cmd, "selftest") == 0) {
            printf("SELF-TEST\n\n"
                   "Run the built-in internal regression and self-test verification suite.\n"
                   "Tests 30+ core subsystems: math evaluation, path translations, POSIX regex,\n"
                   "cryptographic hashes, JSON processor (jq), BSD text utilities, process monitoring,\n"
                   "top utility, environment variables, arithmetic expansion, and pipelines.\n");
            return 0;
        } else if (_stricmp(cmd, "trap") == 0) {
            printf("TRAP [action] [SIGNAL ...]\n\n"
                   "Trap signals or events and execute an action string.\n"
                   "  action   Command string to execute when signal is caught ('-' resets to default).\n"
                   "  SIGNAL   Supported signals: EXIT (0), INT (2), TERM (15).\n"
                   "With no arguments, lists all currently active signal traps.\n");
            return 0;
        } else if (_stricmp(cmd, "choice") == 0) {
            printf("CHOICE [/C choices] [/N] [/CS] [/T timeout /D choice] [/M text]\n\n"
                   "Prompts user to make a choice by pressing a key from a specified list.\n"
                   "  /C choices    Specifies allowable keys (default is YN).\n"
                   "  /N            Do not display choices list in the prompt.\n"
                   "  /CS           Case-sensitive choices (default is case-insensitive).\n"
                   "  /T timeout    Pause timeout in seconds before selecting default choice (0-99).\n"
                   "  /D choice     Specifies default choice after timeout.\n"
                   "  /M text       Specifies prompt message displayed before choices.\n\n"
                   "Returns ERRORLEVEL equal to the 1-based index of the chosen key (1, 2, ...).\n"
                   "Returns 0 if Ctrl+C is pressed.\n");
            return 0;
        } else if (_stricmp(cmd, "jobs") == 0) {
            printf("JOBS [-l | -p | -r | -s] [job_id ...]\n\n"
                   "Display active jobs and status.\n"
                   "  -l      List process IDs in addition to normal information.\n"
                   "  -p      List process IDs only.\n"
                   "  -r      Restrict output to jobs that are running.\n"
                   "  -s      Restrict output to jobs that are stopped.\n");
            return 0;
        } else if (_stricmp(cmd, "fg") == 0) {
            printf("FG [job_id]\n\n"
                   "Move job to the foreground and wait for its completion.\n"
                   "  job_id  Job specification (e.g. %%1, 1, %%+, %%-). Defaults to current job.\n");
            return 0;
        } else if (_stricmp(cmd, "bg") == 0) {
            printf("BG [job_id ...]\n\n"
                   "Resume stopped jobs in the background.\n"
                   "  job_id  Job specification (e.g. %%1, 1, %%+, %%-). Defaults to current job.\n");
            return 0;
        } else if (_stricmp(cmd, "stop") == 0) {
            printf("STOP [job_id ...]\n\n"
                   "Suspend running jobs using native NT process suspension (NtSuspendProcess).\n"
                   "  job_id  Job specification (e.g. %%1, 1, %%+, %%-). Defaults to current job.\n");
            return 0;
        } else if (_stricmp(cmd, "wait") == 0) {
            printf("WAIT [job_id | pid ...]\n\n"
                   "Wait for background process or job to terminate and report exit status.\n"
                   "  With no arguments, wait for all currently active child processes.\n");
            return 0;
        } else if (_stricmp(cmd, "cd") == 0) {
            printf("cd: cd [-L | -P] [-q] [dir | ~ | - | -<num>] | cd old new\n    Change working directory with / or \\ path support and directory stack navigation.\n");
            return 0;
        } else if (_stricmp(cmd, "pushd") == 0) {
            printf("pushd: pushd [dir]\n    Push directory onto directory stack and change to it, or exchange top two entries.\n");
            return 0;
        } else if (_stricmp(cmd, "popd") == 0) {
            printf("popd: popd\n    Pop top directory from directory stack and change to it.\n");
            return 0;
        } else if (_stricmp(cmd, "dirs") == 0) {
            printf("dirs: dirs [-v | -c]\n    Display the list of currently remembered directories (-v for numbered vertical list, -c to clear).\n");
            return 0;
        } else if (_stricmp(cmd, "bindkey") == 0) {
            printf("bindkey: bindkey [-v | -e] [-s in-string out-string] [-r in-string]\n    Manage ZLE keymaps (Vi/Emacs) and user-programmable key macros.\n");
            return 0;
        } else if (_stricmp(cmd, "pwd") == 0) {
            printf("pwd: pwd [-L | -P]\n    Print current working directory. -P resolves symbolic links.\n");
            return 0;
        } else if (_stricmp(cmd, "echo") == 0) {
            printf("echo: echo [-n] [-e] [-E] [arg ...]\n    Output text with escape processing (-e) or suppressed newline (-n).\n");
            return 0;
        } else if (_stricmp(cmd, "cat") == 0) {
            printf("cat: cat [file ...]\n    Concatenate and display contents of one or more files.\n");
            return 0;
        } else if (_stricmp(cmd, "alias") == 0) {
            printf("alias: alias [-p | -L] [name[=value] ...]\n    Define aliases or print currently defined aliases.\n");
            return 0;
        } else if (_stricmp(cmd, "unalias") == 0) {
            printf("unalias: unalias [-a] name [name ...]\n    Remove defined command aliases (-a removes all).\n");
            return 0;
        } else if (_stricmp(cmd, "export") == 0) {
            printf("export: export [-p] [-n] [VAR=VAL ...]\n    Set, display (-p), or unexport (-n) environment variables.\n");
            return 0;
        } else if (_stricmp(cmd, "unset") == 0) {
            printf("unset: unset [-v | -f] VAR [VAR ...]\n    Remove variables from shell environment.\n");
            return 0;
        } else if (_stricmp(cmd, "which") == 0) {
            printf("which: which [-a] [-s] [-p] command ...\n    Locate command path, alias definition, or built-in.\n");
            return 0;
        } else if (_stricmp(cmd, "history") == 0) {
            printf("history: history [-c] [-r] [-t] [-d offset] [-w [file]] [n]\n    Display history with timestamps (-t), reverse (-r), clear (-c), or delete (-d).\n");
            return 0;
        } else if (_stricmp(cmd, "read") == 0) {
            printf("READ [-r] [-s] [-p prompt] [-n nchars] [-t timeout] [-a array] [name ...]\n\n"
                   "Read a line from standard input and assign fields to shell variables.\n"
                   "  -r      Raw mode (do not treat backslashes as escape characters).\n"
                   "  -s      Silent mode (do not echo input characters to console).\n"
                   "  -p str  Display prompt string before reading input.\n"
                   "  -n num  Return after reading num characters.\n"
                   "  -t sec  Time out after specified seconds.\n"
                   "  -a arr  Read words into an array variable.\n");
            return 0;
        } else if (_stricmp(cmd, "getopts") == 0) {
            printf("GETOPTS optstring name [arg ...]\n\n"
                   "Parse positional parameters or arguments as command options.\n"
                   "  optstring  Valid option characters; follow with ':' if option requires an argument.\n"
                   "             Leading ':' enables silent error reporting mode.\n"
                   "  name       Variable receiving the option character.\n"
                   "  $OPTARG    Set to argument value for options requiring arguments.\n"
                   "  $OPTIND    Index of next argument to be processed (initialized to 1).\n");
            return 0;
        } else if (_stricmp(cmd, "setopt") == 0 || _stricmp(cmd, "unsetopt") == 0) {
            printf("setopt / unsetopt: [-o opt | +o opt] [opt ...]\n    Enable/disable shell options: 'autocd', 'autopair', 'correct', 'transient', 'twoline', 'vi', 'posix'/'psox'.\n");
            return 0;
        } else if (_stricmp(cmd, "clear") == 0 || _stricmp(cmd, "cls") == 0) {
            printf("clear / cls:\n    Clear console screen and scrollback buffer.\n");
            return 0;
        } else if (_stricmp(cmd, "dir") == 0) {
            printf("DIR [drive:][path][filename] [/A[[:]attributes]] [/B] [/C] [/-C] [/D] [/L]\n"
                   "    [/O[[:]sortorder]] [/P] [/Q] [/R] [/S] [/T[[:]timefield]] [/W] [/4]\n\n"
                   "Displays a list of files and subdirectories with volume label, file size,\n"
                   "file count, and disk free space matching authentic cmd.exe output.\n\n"
                   "  /A          Displays files with specified attributes (D, R, H, S, A).\n"
                   "  /B          Uses bare format (no heading information or summary).\n"
                   "  /C          Displays thousand separator in file sizes (default; /-C disables).\n"
                   "  /D          Same as wide but files are listed sorted by column.\n"
                   "  /L          Uses lowercase.\n"
                   "  /P          Pauses after each screenful of information.\n"
                   "  /Q          Displays the owner of the file.\n"
                   "  /S          Displays files in specified directory and all subdirectories.\n"
                   "  /W          Uses wide list format.\n"
                   "  /4          Displays four-digit years.\n");
            return 0;
        } else if (_stricmp(cmd, "copy") == 0) {
            printf("COPY [/Y | /-Y] source [+ source ...] [destination]\n\n"
                   "Copies one or more files to another location (supports wildcards).\n");
            return 0;
        } else if (_stricmp(cmd, "del") == 0 || _stricmp(cmd, "erase") == 0) {
            printf("DEL [/P] [/F] [/S] [/Q] names\n"
                   "ERASE [/P] [/F] [/S] [/Q] names\n\n"
                   "Deletes one or more files or directory contents.\n"
                   "  /F            Force deleting of read-only files.\n"
                   "  /S            Delete specified files from all subdirectories.\n"
                   "  /Q            Quiet mode, do not ask if ok to delete on global wildcard.\n");
            return 0;
        } else if (_stricmp(cmd, "move") == 0) {
            printf("MOVE [/Y | /-Y] [drive:][path]filename1[,...] destination\n\n"
                   "Moves files and renames files and directories.\n");
            return 0;
        } else if (_stricmp(cmd, "ren") == 0 || _stricmp(cmd, "rename") == 0) {
            printf("RENAME [drive:][path]filename1 filename2\n"
                   "REN [drive:][path]filename1 filename2\n\n"
                   "Renames a file or files. You cannot specify a new drive or path for destination.\n");
            return 0;
        } else if (_stricmp(cmd, "type") == 0) {
            printf("TYPE [drive:][path]filename\n\n"
                   "Displays the contents of one or more text or binary files.\n");
            return 0;
        } else if (_stricmp(cmd, "md") == 0 || _stricmp(cmd, "mkdir") == 0) {
            printf("MKDIR [drive:]path\n"
                   "MD [drive:]path\n\n"
                   "Creates a directory or subdirectory tree recursively.\n");
            return 0;
        } else if (_stricmp(cmd, "rd") == 0 || _stricmp(cmd, "rmdir") == 0) {
            printf("RMDIR [/S] [/Q] [drive:]path\n"
                   "RD [/S] [/Q] [drive:]path\n\n"
                   "Removes (deletes) a directory.\n"
                   "  /S      Removes all directories and files in the specified directory.\n"
                   "  /Q      Quiet mode, do not prompt when removing with /S.\n");
            return 0;
        } else if (_stricmp(cmd, "attrib") == 0) {
            printf("ATTRIB [+R | -R] [+A | -A] [+S | -S] [+H | -H] [drive:][path][filename]\n\n"
                   "Displays, sets, or removes file attributes.\n"
                   "  +   Sets an attribute.\n"
                   "  -   Clears an attribute.\n"
                   "  R   Read-only file attribute.\n"
                   "  A   Archive file attribute.\n"
                   "  S   System file attribute.\n"
                   "  H   Hidden file attribute.\n");
            return 0;
        } else if (_stricmp(cmd, "tasklist") == 0) {
            printf("TASKLIST [/S system [/U username [/P [password]]]]\n"
                   "         [/M [module] | /SVC | /V] [/FI filter] [/FO format] [/NH]\n\n"
                   "Displays a list of currently running processes with authentic cmd.exe format.\n"
                   "  /FO   format     Specifies output format: TABLE, CSV, or LIST.\n"
                   "  /NH              Specifies \"Column Header\" should not be displayed.\n"
                   "  /V               Displays verbose task information.\n"
                   "  /SVC             Displays services hosted in each process.\n"
                   "  /M    [module]   Displays all tasks using the given exe/dll name.\n"
                   "  /FI   filter     Displays tasks that match specified criteria.\n");
            return 0;
        } else if (_stricmp(cmd, "taskkill") == 0) {
            printf("TASKKILL [/S system [/U username [/P [password]]]]\n"
                   "         { [/FI filter] [/PID processid | /IM imagename] } [/T] [/F]\n\n"
                   "Terminates tasks by process id (PID) or image name.\n"
                   "  /PID  processid  Specifies the PID of the process to be terminated.\n"
                   "  /IM   imagename  Specifies the image name of the process to terminate.\n"
                   "  /T               Terminates specified process and any child processes.\n"
                   "  /F               Specifies to forcefully terminate the process(es).\n"
                   "  /FI   filter     Applies a filter to select a set of tasks.\n");
            return 0;
        } else if (_stricmp(cmd, "pause") == 0) {
            printf("PAUSE\n\nSuspends processing and displays: 'Press any key to continue . . .'\n");
            return 0;
        } else if (_stricmp(cmd, "ver") == 0) {
            printf("VER\n\nDisplays the Windows operating system version.\n");
            return 0;
        } else if (_stricmp(cmd, "vol") == 0) {
            printf("VOL [drive:]\n\nDisplays the disk volume label and serial number.\n");
            return 0;
        } else if (_stricmp(cmd, "set") == 0) {
            printf("SET [variable=[string]]\n"
                   "SET /A expression\n"
                   "SET /P variable=[promptString]\n\n"
                   "Displays, sets, or removes cmd.exe and shell environment variables.\n"
                   "  set                  Displays all environment variables.\n"
                   "  set prefix           Displays all variables starting with prefix.\n"
                   "  set VAR=val          Sets environment variable VAR.\n"
                   "  set /A expr          Evaluates arithmetic expression and assigns result.\n"
                   "  set /P VAR=prompt    Prompts user and assigns input to VAR.\n");
            return 0;
        } else if (_stricmp(cmd, "call") == 0) {
            printf("CALL [:label [arguments]] | [drive:][path]filename [arguments]\n\n"
                   "Calls one batch program from another or internal subroutines (:label).\n");
            return 0;
        } else if (_stricmp(cmd, "goto") == 0) {
            printf("GOTO label | :eof\n\n"
                   "Directs batch execution to a labeled line (:label) or exits script (:eof).\n");
            return 0;
        } else if (_stricmp(cmd, "setlocal") == 0 || _stricmp(cmd, "endlocal") == 0) {
            printf("SETLOCAL [EnableDelayedExpansion | DisableDelayedExpansion]\n"
                   "ENDLOCAL\n\n"
                   "Controls localization of environment changes and delayed variable expansion (!VAR!).\n");
            return 0;
        } else if (_stricmp(cmd, "ls") == 0) {
            printf("LS [-ABCFGHLOPRSTUWabcdefghiklmnopqrstuvwx1] [file ...]\n\n"
                   "List directory contents.\n"
                   "  -l      List in long format (permissions, owner, group, size, date).\n"
                   "  -a      Include directory entries whose names begin with a dot (.).\n"
                   "  -A      Almost all. List all entries except for . and ..\n"
                   "  -h      Human-readable sizes (K, M, G).\n"
                   "  -1      Force output to be one entry per line.\n"
                   "  -F      Append indicator (one of */=>@|) to entries.\n"
                   "  -R      Recursively list subdirectories encountered.\n"
                   "  -d      Directories are listed as plain files (not contents).\n"
                   "  -t      Sort by time modified (most recently modified first).\n"
                   "  -S      Sort by file size, largest first.\n"
                   "  -r      Reverse the order of the sort.\n"
                   "  -G      Enable colorized output.\n");
            return 0;
        } else if (_stricmp(cmd, "grep") == 0) {
            printf("GREP [-E | -F | -G] [-i] [-v] [-c] [-l] [-L] [-n] [-o] [-q] [-s] [-h | -H]\n"
                   "     [-r | -R] [-w] [-x] [-A num] [-B num] [-C num] [-e pattern] [-f file] [--color]\n\n"
                   "Searches input files for lines matching a pattern.\n"
                   "  -E      Extended regular expressions (ERE).\n"
                   "  -F      Fixed strings.\n"
                   "  -i      Ignore case distinctions in both pattern and input.\n"
                   "  -v      Invert the sense of matching, to select non-matching lines.\n"
                   "  -c      Only a count of selected lines is written to standard output.\n"
                   "  -l      Only the names of files containing selected lines are written.\n"
                   "  -n      Prefix each line of output with the 1-based line number.\n"
                   "  -r      Recursively search subdirectories.\n"
                   "  -w      The expression is searched for as a word.\n"
                   "  --color Highlight matching text using ANSI escape sequences.\n");
            return 0;
        } else if (_stricmp(cmd, "sed") == 0) {
            printf("SED [-Eanru] [-e command] [-f command_file] [-i [extension]] [command] [file ...]\n\n"
                   "Stream editor for filtering and transforming text.\n"
                   "  -E      Interpret regular expressions as extended (ERE).\n"
                   "  -n      Suppress default printing of pattern space.\n"
                   "  -e      Add the editing commands to the execution list.\n"
                   "  -i      Edit files in-place, saving backups with given extension.\n");
            return 0;
        } else if (_stricmp(cmd, "awk") == 0) {
            printf("AWK [-F fs] [-v var=value] [-f progfile] [program] [file ...]\n\n"
                   "Pattern-directed scanning and processing language interpreter.\n"
                   "  -F fs         Define the input field separator.\n"
                   "  -v var=value  Assign value to variable before program execution.\n"
                   "  -f progfile   Read the AWK program source from named file.\n");
            return 0;
        } else if (_stricmp(cmd, "find") == 0) {
            printf("FIND path ... [expression]\n\n"
                   "Recursively descends directory tree to evaluate expressions.\n"
                   "  -name pattern   Base of file name matches pattern.\n"
                   "  -type [f|d|l]   File type is file (f), directory (d), or symlink (l).\n"
                   "  -maxdepth n     Descend at most n directory levels.\n"
                   "  -mindepth n     Do not apply tests at levels less than n.\n"
                   "  -exec cmd {} ;  Execute command on each matching file.\n"
                   "  -delete         Delete found files and directories.\n");
            return 0;
        } else if (_stricmp(cmd, "free") == 0) {
            printf("FREE [-b | -k | -m | -g] [-h] [-t]\n\n"
                   "Display amount of free and used physical and swap memory.\n"
                   "  -h      Show all output fields automatically scaled to shortest three-digit unit.\n"
                   "  -m      Display the amount of memory in megabytes.\n"
                   "  -g      Display the amount of memory in gigabytes.\n"
                   "  -t      Display a line showing the column totals.\n");
            return 0;
        } else if (_stricmp(cmd, "uname") == 0) {
            printf("UNAME [-a] [-s] [-n] [-r] [-v] [-m] [-p]\n\n"
                   "Print system information.\n"
                   "  -a      Behave as though the options -m, -n, -r, -s, and -v were specified.\n"
                   "  -s      Print the operating system name.\n"
                   "  -n      Print the nodename.\n"
                   "  -r      Print the operating system release.\n"
                   "  -m      Print the machine hardware architecture.\n");
            return 0;
        } else if (_stricmp(cmd, "ps") == 0) {
            printf("PS [-aAefjlLuvx] [-o format] [-p pid] [-U user]\n\n"
                   "Process status display.\n"
                   "  -a      Display processes of other users and processes without controlling terminal.\n"
                   "  -A, -e  Display all processes.\n"
                   "  -u      Display user-oriented format (USER, PID, %%CPU, %%MEM, VSZ, RSS, TT, STAT, STARTED, TIME, COMMAND).\n"
                   "  -x      Display processes without controlling terminals (background/daemon).\n"
                   "  -f      Full format listing (UID, PID, PPID, C, STIME, TTY, TIME, CMD).\n"
                   "  -p      Display information only for specified process IDs.\n"
                   "  -o      User-defined format (pid,ppid,user,cpu,mem,vsz,rss,comm,args,time,state).\n");
            return 0;
        } else if (_stricmp(cmd, "top") == 0) {
            printf("TOP [-b] [-d delay] [-n iter] [-p pid] [-h]\n\n"
                   "Real-time system process and resource monitor.\n"
                   "  -b      Batch mode: sequential plain-text output (ideal for scripts/pipes).\n"
                   "  -d sec  Delay between screen updates in seconds (default: 2.0).\n"
                   "  -n num  Number of iterations before automatically exiting.\n"
                   "  -p pid  Monitor only the specified process ID.\n"
                   "  -h      Display help message.\n"
                   "Interactive keys: q (quit), P (sort CPU), M (sort MEM), T (sort TIME), N (sort PID), R (reverse), k (kill), s (delay), h (help), Space (refresh).\n");
            return 0;
        } else if (_stricmp(cmd, "kill") == 0) {
            printf("KILL [-s sig_name | -sig_number | -sig_name] pid ...\n"
                   "KILL -l [exit_status]\n\n"
                   "Send a signal to specified processes.\n"
                   "  -l      List signal names (HUP, INT, QUIT, KILL, TERM, etc.).\n"
                   "  -s      Specify signal name or number to send.\n");
            return 0;
        } else if (_stricmp(cmd, "killall") == 0 || _stricmp(cmd, "pkill") == 0) {
            printf("KILLALL [-v] [-m] [-s] [-signal] name ...\n"
                   "PKILL [-f] [-i] [-x] [-signal] name ...\n\n"
                   "Kill processes by image name or regular expression pattern.\n"
                   "  -v      Be verbose about what will be or has been killed.\n"
                   "  -f      Match against full command line / image name.\n"
                   "  -i      Case-insensitive pattern matching.\n");
            return 0;
        } else if (_stricmp(cmd, "pgrep") == 0) {
            printf("PGREP [-f] [-i] [-l] [-v] [-x] [-d delim] pattern\n\n"
                   "Look up processes based on name and attributes.\n"
                   "  -l      List process name in addition to PID.\n"
                   "  -f      Match pattern against full command name.\n"
                   "  -i      Case-insensitive pattern matching.\n"
                   "  -v      Invert matching sense.\n"
                   "  -d str  Specify output delimiter between PIDs (default: newline).\n");
            return 0;
        } else if (_stricmp(cmd, "time") == 0) {
            printf("TIME [-p] utility [argument ...]\n\n"
                   "Execute command and measure elapsed real, user, and system CPU time.\n"
                   "  -p      Write timing summary in standard POSIX format (real, user, sys).\n");
            return 0;
        } else if (_stricmp(cmd, "timeout") == 0) {
            printf("TIMEOUT [-s signal] [-k duration] duration utility [argument ...]\n\n"
                   "Run command with a time limit (e.g. 5, 5s, 5m, 1h).\n"
                   "  -s sig  Specify signal to send on timeout (default: TERM/15).\n"
                   "  -k dur  Send KILL signal if command is still running after delay.\n");
            return 0;
        } else if (_stricmp(cmd, "hexdump") == 0 || _stricmp(cmd, "hd") == 0) {
            printf("HEXDUMP [-b | -c | -C | -d | -o | -x] [-n length] [-s offset] [file ...]\n"
                   "HD [file ...]\n\n"
                   "Ascii, decimal, hexadecimal, octal dump.\n"
                   "  -C      Canonical hex+ASCII display.\n"
                   "  -b      One-byte octal display.\n"
                   "  -c      One-byte character display.\n"
                   "  -d      Two-byte decimal display.\n"
                   "  -o      Two-byte octal display.\n"
                   "  -x      Two-byte hexadecimal display.\n"
                   "  -n len  Interpret only length bytes of input.\n"
                   "  -s off  Skip offset bytes from the beginning.\n");
            return 0;
        } else if (_stricmp(cmd, "strings") == 0) {
            printf("STRINGS [-a] [-o] [-t format] [-n min_len] [file ...]\n\n"
                   "Find printable strings in files.\n"
                   "  -n min  Locate printable strings of at least min length (default: 4).\n"
                   "  -o      Print octal offset before each string.\n"
                   "  -t fmt  Print offset in specified format (o=octal, d=decimal, x=hex).\n");
            return 0;
        } else if (_stricmp(cmd, "base64") == 0 || _stricmp(cmd, "b64encode") == 0 || _stricmp(cmd, "b64decode") == 0) {
            printf("BASE64 [-d | --decode] [-i | --input file] [-o | --output file] [-w cols] [file]\n"
                   "B64ENCODE [file] [name]\n"
                   "B64DECODE [-p] [file]\n\n"
                   "Base64 encode or decode data and print to standard output.\n"
                   "  -d      Decode data.\n"
                   "  -w cols Wrap encoded lines after cols characters (default: 76, 0 to disable).\n");
            return 0;
        } else if (_stricmp(cmd, "split") == 0) {
            printf("SPLIT [-b byte_count[k|m|g]] [-l line_count] [-a suffix_length] [-d] [file [prefix]]\n\n"
                   "Split a file into pieces.\n"
                   "  -b num  Split by byte count (supports k, m, g suffixes).\n"
                   "  -l num  Split by line count (default: 1000 lines).\n"
                   "  -a len  Use suffix_length letters (default: 2).\n"
                   "  -d      Use numeric suffixes instead of alphabetic.\n");
            return 0;
        } else if (_stricmp(cmd, "cmp") == 0) {
            printf("CMP [-l | -s] file1 file2 [skip1 [skip2]]\n\n"
                   "Compare two files byte by byte.\n"
                   "  -l      Print byte number (decimal) and differing byte values (octal).\n"
                   "  -s      Silent mode; do not write anything for differing files, return status only.\n");
            return 0;
        } else if (_stricmp(cmd, "mktemp") == 0) {
            printf("MKTEMP [-d] [-q] [-u] [-p tmpdir] [-t prefix] [template]\n\n"
                   "Make temporary file or directory safely.\n"
                   "  -d      Make a directory instead of a file.\n"
                   "  -u      Dry run (generate name without creating file).\n"
                   "  -q      Fail silently if an error occurs.\n"
                   "  -p dir  Use specified directory as temporary directory base.\n");
            return 0;
        } else if (_stricmp(cmd, "realpath") == 0) {
            printf("REALPATH [-q] file ...\n\n"
                   "Return resolved physical canonical path.\n"
                   "  -q      Quiet mode; suppress error messages on nonexistent paths.\n");
            return 0;
        } else if (_stricmp(cmd, "uuidgen") == 0) {
            printf("UUIDGEN [-n count] [-o filename] [-1 | -r]\n\n"
                   "Generate unique UUIDs (RFC 4122 v4).\n"
                   "  -n num  Generate count UUIDs (default: 1).\n"
                   "  -o file Output results to specified file.\n"
                   "  -r      Generate random UUID (v4).\n");
            return 0;
        } else if (_stricmp(cmd, "mkfifo") == 0) {
            printf("MKFIFO [-m mode] fifo_name ...\n\n"
                   "Make FIFO special file (Windows Named Pipe \\\\.\\pipe\\name).\n"
                   "  -m mode Set file permission bits (POSIX compatibility).\n");
            return 0;
        } else if (_stricmp(cmd, "nl") == 0) {
            printf("NL [-b type] [-d delim] [-i incr] [-s sep] [-v start] [-w width] [file ...]\n\n"
                   "Line numbering filter.\n"
                   "  -b type Numbering style: a (all lines), t (non-empty lines), n (no lines).\n"
                   "  -i num  Increment line counter by num (default: 1).\n"
                   "  -s sep  Separator string between number and line (default: tab).\n"
                   "  -v num  Initial line number on each page (default: 1).\n"
                   "  -w num  Line number field width (default: 6).\n");
            return 0;
        } else if (_stricmp(cmd, "join") == 0) {
            printf("JOIN [-1 field] [-2 field] [-t char] [-v filenum] [-a filenum] file1 file2\n\n"
                   "Relational database operator: join lines of two files on a common field.\n"
                   "  -1 n    Join on the nth field of file 1.\n"
                   "  -2 n    Join on the nth field of file 2.\n"
                   "  -t c    Use character c as field delimiter.\n");
            return 0;
        } else if (_stricmp(cmd, "rev") == 0) {
            printf("REV [file ...]\n\nReverse lines characterwise.\n");
            return 0;
        } else if (_stricmp(cmd, "fmt") == 0) {
            printf("FMT [-c] [-s] [-w width] [goal [max]] [file ...]\n\n"
                   "Simple optimal text formatter.\n"
                   "  -c      Crown margin mode (preserve indentation of first two lines).\n"
                   "  -s      Split lines only (do not join short lines).\n"
                   "  -w num  Maximum line width (default: 72).\n");
            return 0;
        } else if (_stricmp(cmd, "look") == 0) {
            printf("LOOK [-d] [-f] string [file]\n\n"
                   "Display lines beginning with a given string in sorted file (or system dictionary).\n"
                   "  -d      Dictionary order (alphanumeric and whitespace only).\n"
                   "  -f      Case-insensitive fold.\n");
            return 0;
        } else if (_stricmp(cmd, "jot") == 0) {
            printf("JOT [-r] [-b word] [-w format] [-s sep] [-p prec] [reps [begin [end [step]]]]\n\n"
                   "Print sequential or random data.\n"
                   "  -r      Generate random data between begin and end.\n"
                   "  -b word Print word repeatedly.\n"
                   "  -w fmt  Use printf-style format string.\n"
                   "  -s sep  String separating output values (default: newline).\n");
            return 0;
        } else if (_stricmp(cmd, "nc") == 0 || _stricmp(cmd, "netcat") == 0) {
            printf("NC [-l] [-u] [-z] [-v] [-w timeout] [-p port] [host] [port]\n\n"
                   "TCP and UDP connection Swiss Army knife.\n"
                   "  -l      Listen mode, for inbound connections.\n"
                   "  -u      Use UDP instead of default TCP.\n"
                   "  -z      Zero-I/O mode (scanning / port probing).\n"
                   "  -v      Verbose mode; output diagnostics to stderr.\n"
                   "  -w sec  Timeout for connections and reads (in seconds).\n"
                   "  -p port Specify local source or listen port.\n");
            return 0;
        } else if (_stricmp(cmd, "fetch") == 0) {
            printf("FETCH [-q] [-s] [-o file] URL\n\n"
                   "Retrieve files or query HTTP/HTTPS/FTP headers via network.\n"
                   "  -o file Save output to file ('-' for stdout).\n"
                   "  -q      Quiet mode; suppress download progress.\n"
                   "  -s      Show HTTP status / response header size without downloading.\n");
            return 0;
        } else if (_stricmp(cmd, "tsort") == 0) {
            printf("TSORT [file]\n\n"
                   "Topological sort of directed graph pairs (Kahn's algorithm).\n"
                   "Resolves build dependencies or invocation order from node pairs.\n");
            return 0;
        } else if (_stricmp(cmd, "colrm") == 0) {
            printf("COLRM start [stop]\n\n"
                   "Remove selected character/tab columns from standard input.\n"
                   "  start   First 1-based column to remove.\n"
                   "  stop    Last column to remove (omitted: removes to end of line).\n");
            return 0;
        } else if (_stricmp(cmd, "lam") == 0) {
            printf("LAM [-s sep] file ...\n\n"
                   "Laminate (merge) lines from multiple files side-by-side.\n"
                   "  -s sep  Specify delimiter string between file columns (default: space).\n");
            return 0;
        } else if (_stricmp(cmd, "lockf") == 0) {
            printf("LOCKF [-k] [-s] [-t secs] lockfile utility [argument ...]\n\n"
                   "Execute utility with exclusive or shared file lock (LockFileEx).\n"
                   "  -k      Keep lock file upon utility exit.\n"
                   "  -s      Acquire shared lock instead of exclusive lock.\n"
                   "  -t sec  Timeout in seconds waiting for lock before failing.\n");
            return 0;
        } else if (_stricmp(cmd, "banner") == 0) {
            printf("BANNER [-w width] string ...\n\n"
                   "Print ASCII large 5x7 block banners for headers and scripts.\n"
                   "  -w cols Maximum banner display width (default: 80).\n");
            return 0;
        } else if (_stricmp(cmd, "pbcopy") == 0) {
            printf("PBCOPY [-help] [-pboard {general | ruler | find | font}]\n\n"
                   "Copy standard input to the clipboard (pasteboard).\n"
                   "  -pboard Specifier for target pasteboard (default: general/Windows clipboard).\n"
                   "  -help   Display command usage and options.\n");
            return 0;
        } else if (_stricmp(cmd, "pbpaste") == 0) {
            printf("PBPASTE [-help] [-pboard {general | ruler | find | font}] [-Prefer {txt | rtf | ps}]\n\n"
                   "Write clipboard (pasteboard) contents to standard output.\n"
                   "  -pboard Specifier for source pasteboard (default: general/Windows clipboard).\n"
                   "  -Prefer Prefer data type format ('txt', 'rtf', 'ps'; default: txt).\n"
                   "  -help   Display command usage and options.\n");
            return 0;
        } else if (_stricmp(cmd, "ifconfig") == 0) {
            printf("IFCONFIG [-a] [-l] [-u] [-d] [-v] [interface]\n\n"
                   "Configure and inspect network interface parameters.\n"
                   "  -a      Display all configured interfaces (default).\n"
                   "  -l      List interface names only.\n"
                   "  -u      Display interfaces that are up.\n"
                   "  -d      Display interfaces that are down.\n"
                   "  -v      Display verbose details and description.\n");
            return 0;
        } else if (_stricmp(cmd, "vis") == 0) {
            printf("VIS [-c] [-l] [-o] [-w] [-t] [-f | -F foldwidth] [file ...]\n\n"
                   "Display non-printable characters in visual format.\n"
                   "  -c      Use C-style backslash escapes (\\n, \\t, etc.).\n"
                   "  -l      Mark end of lines explicitly with \\$.\n"
                   "  -o      Display non-printable characters as octal (\\ddd).\n"
                   "  -w      Encode white space characters.\n"
                   "  -t      Encode tab characters.\n"
                   "  -F num  Fold output lines to foldwidth (default: 80).\n");
            return 0;
        } else if (_stricmp(cmd, "unvis") == 0) {
            printf("UNVIS [file ...]\n\n"
                   "Revert visual representations back to original raw binary/characters.\n");
            return 0;
        } else if (_stricmp(cmd, "apply") == 0) {
            printf("APPLY [-#] [-a c] [-d] command [args ...]\n\n"
                   "Apply a command to sets of arguments.\n"
                   "  -#      Number of arguments to supply to command each time (default: 1).\n"
                   "  -a c    Specify replacement magic character (default: '%%').\n"
                   "  -d      Debug mode: display commands without executing.\n");
            return 0;
        } else if (_stricmp(cmd, "rs") == 0) {
            printf("RS [-t | -T] [-c x] [-C x] [-g gutter] [rows [cols]]\n\n"
                   "Reshape a data array between rows and columns.\n"
                   "  -t, -T  Transpose rows and columns.\n"
                   "  -c x    Input column delimiter character.\n"
                   "  -C x    Output column delimiter character.\n"
                   "  -g n    Inter-column gutter width.\n");
            return 0;
        } else if (_stricmp(cmd, "sum") == 0) {
            printf("SUM [-o 1 | 2] [-r] [-s] [file ...]\n\n"
                   "Calculate 16-bit or 32-bit checksum and block count.\n"
                   "  -o 1, -r  Historic BSD 16-bit algorithm (1024-byte blocks).\n"
                   "  -o 2, -s  Historic System V 32-bit algorithm (512-byte blocks).\n");
            return 0;
        } else if (_stricmp(cmd, "shuf") == 0) {
            printf("SHUF [-n count] [-o file] [-e] [-i lo-hi] [-z] [file | args ...]\n\n"
                   "Generate random permutations of lines or numbers.\n"
                   "  -n count Limit output to count lines.\n"
                   "  -o file  Write output to file instead of stdout.\n"
                   "  -e       Treat command-line arguments as input lines.\n"
                   "  -i lo-hi Permute range of numbers from lo to hi.\n"
                   "  -z       Line delimiter is NUL instead of newline.\n");
            return 0;
        } else if (_stricmp(cmd, "script") == 0) {
            printf("SCRIPT [-a] [-q] [file [command ...]]\n\n"
                   "Make typescript record of terminal session.\n"
                   "  -a      Append output to file instead of overwriting.\n"
                   "  -q      Quiet mode: omit start and finish notices.\n");
            return 0;
        } else if (_stricmp(cmd, "ncal") == 0) {
            printf("NCAL [-w] [-j] [-e] [[month] year]\n\n"
                   "Display calendar in BSD vertical month layout.\n"
                   "  -w      Display week numbers below each week column.\n"
                   "  -j      Display Julian day of the year.\n"
                   "  -e      Display the date of Easter Sunday.\n");
            return 0;
        } else if (_stricmp(cmd, "units") == 0) {
            printf("UNITS [-q] [-v] [count] from-unit to-unit\n\n"
                   "Convert quantities expressed in various scales to other equivalents.\n"
                   "Supports length, mass, digital bytes, and time.\n");
            return 0;
        } else if (_stricmp(cmd, "pagesize") == 0) {
            printf("PAGESIZE\n\n"
                   "Print the system memory page size in bytes (GetSystemInfo).\n");
            return 0;
        } else if (_stricmp(cmd, "more") == 0 || _stricmp(cmd, "less") == 0) {
            printf("MORE [-s] [-e] [-#] [file ...]\n"
                   "LESS [-s] [-e] [file ...]\n\n"
                   "File perusal filter for CRT screens.\n"
                   "  -s      Squeeze multiple blank lines into a single line.\n"
                   "  -e      Exit immediately at end-of-file.\n"
                   "  -#      Set number of lines per screenful.\n");
            return 0;
        } else if (_stricmp(cmd, "caesar") == 0) {
            printf("CAESAR [rotation]\n\n"
                   "Decrypt or rotate Caesar ciphers (default: rot13).\n");
            return 0;
        } else if (_stricmp(cmd, "whois") == 0) {
            printf("WHOIS [-h server] [-p port] query\n\n"
                   "Internet domain and network number directory lookup.\n"
                   "  -h host Specify whois server to query.\n"
                   "  -p port Port number to connect to (default: 43).\n");
            return 0;
        } else if (_stricmp(cmd, "host") == 0) {
            printf("HOST [-t type] [-v] [-a] name\n\n"
                   "DNS lookup utility for resolving names and IP addresses.\n"
                   "  -t type Query resource record type (A, AAAA, MX, CNAME, TXT, NS, SOA).\n"
                   "  -v      Verbose output format.\n"
                   "  -a      Equivalent to setting query type to ANY.\n");
            return 0;
        } else if (_stricmp(cmd, "csplit") == 0) {
            printf("CSPLIT [-k] [-s] [-f prefix] [-n number] file pattern ...\n\n"
                   "Split file according to context / regular expression lines.\n"
                   "  -f str  File prefix for split chunks (default: 'xx').\n"
                   "  -n num  Number of decimal digits for suffixes (default: 2).\n"
                   "  -s      Silent mode: suppress chunk byte counts.\n"
                   "  -k      Keep previously generated chunks on error.\n");
            return 0;
        } else if (_stricmp(cmd, "shar") == 0) {
            printf("SHAR file ...\n\n"
                   "Create a self-extracting shell archive containing files.\n");
            return 0;
        } else if (_stricmp(cmd, "diff3") == 0) {
            printf("DIFF3 [-m] [-e] file1 file2 file3\n\n"
                   "3-way file comparison and reconciliation.\n"
                   "  -m      Merge files directly with conflict conflict markers.\n"
                   "  -e      Output an ed script incorporating changes.\n");
            return 0;
        } else if (_stricmp(cmd, "sysctl") == 0) {
            printf("SYSCTL [-a] [-n] [name]\n\n"
                   "Get or inspect Windows system state and hardware MIB metrics.\n"
                   "  -a      Display all available variables (hw.ncpu, hw.physmem, etc.).\n"
                   "  -n      Suppress variable name and print only value.\n");
            return 0;
        } else if (_stricmp(cmd, "vmstat") == 0) {
            printf("VMSTAT [-w wait] [-c count] [wait [count]]\n\n"
                   "Report virtual memory, memory paging, processor, and CPU statistics.\n"
                   "  -w sec  Pause wait seconds between periodic updates.\n"
                   "  -c num  Number of periodic reports before terminating.\n");
            return 0;
        } else if (_stricmp(cmd, "netstat") == 0) {
            printf("NETSTAT [-a] [-n] [-r] [-s] [-p proto]\n\n"
                   "Display active network connections, routing tables, and interface stats.\n"
                   "  -a      Show all listening and non-listening sockets.\n"
                   "  -n      Show network addresses and ports as numbers.\n"
                   "  -r      Display the kernel routing table.\n"
                   "  -s      Display statistical counters by protocol.\n"
                   "  -p pr   Limit display to protocol (tcp, udp, icmp, ip).\n");
            return 0;
        } else if (_stricmp(cmd, "ping") == 0) {
            printf("PING [-c count] [-t timeout] [-s packetsize] [-i interval] [-q] host\n\n"
                   "Send ICMP ECHO_REQUEST packets to network hosts.\n"
                   "  -c cnt  Stop after sending cnt ECHO_REQUEST packets (default: 4).\n"
                   "  -t sec  Specify socket timeout in seconds (default: 1.0).\n"
                   "  -s sz   Specify payload byte count (default: 56).\n"
                   "  -i sec  Wait interval seconds between sending packets.\n"
                   "  -q      Quiet output: print only summary lines at start and finish.\n");
            return 0;
        } else if (_stricmp(cmd, "traceroute") == 0) {
            printf("TRACEROUTE [-m max_ttl] [-w wait] [-q nqueries] [-n] host\n\n"
                   "Trace the route packets take to network host using ICMP TTL probes.\n"
                   "  -m ttl  Set maximum time-to-live hops (default: 30).\n"
                   "  -w sec  Wait time in seconds for a probe response (default: 3).\n"
                   "  -q nq   Number of probe queries per hop (default: 3).\n"
                   "  -n      Print hop IP addresses numerically without DNS lookup.\n");
            return 0;
        } else if (_stricmp(cmd, "arp") == 0) {
            printf("ARP [-a] [-d host]\n\n"
                   "Display and control Address Resolution Protocol cache.\n"
                   "  -a      Display all current ARP entries.\n"
                   "  -d host Delete entry for specified IP host.\n");
            return 0;
        } else if (_stricmp(cmd, "od") == 0) {
            printf("OD [-A address_base] [-t type_string] [-j skip] [-N length] [-v] [file ...]\n\n"
                   "Octal, decimal, hex, and character byte dump filter.\n"
                   "  -A fmt  Output address format: d (decimal), o (octal), x (hex), n (none).\n"
                   "  -t type Output type specifier: c (char), x (hex), u/d (decimal), o (octal).\n"
                   "  -b      Single-byte octal display (equivalent to -t o1).\n"
                   "  -c      Character display with C escapes (equivalent to -t c).\n"
                   "  -x      Two-byte hex display (equivalent to -t x2).\n"
                   "  -j cnt  Skip cnt input bytes before formatting.\n"
                   "  -N cnt  Dump at most cnt bytes.\n");
            return 0;
        } else if (_stricmp(cmd, "pr") == 0) {
            printf("PR [-h header] [-l length] [-w width] [-d] [-n] [-t] [file ...]\n\n"
                   "Paginate and print text files with headers and line numbers.\n"
                   "  -h str  Replace filename with string in header title.\n"
                   "  -l num  Page length in lines (default: 66).\n"
                   "  -w num  Page width in columns (default: 72).\n"
                   "  -d      Double-space the output.\n"
                   "  -n      Prepend lines with 5-digit line numbers.\n"
                   "  -t      Suppress top and bottom 5-line headers and footers.\n");
            return 0;
        } else if (_stricmp(cmd, "col") == 0) {
            printf("COL [-b] [-f] [-x]\n\n"
                   "Filter reverse line feeds and backspaces from input stream.\n"
                   "  -b      Do not output any backspaces; strip overstruck characters.\n"
                   "  -f      Allow forward half-line feeds in output.\n"
                   "  -x      Output multiple spaces instead of tabs.\n");
            return 0;
        } else if (_stricmp(cmd, "colcrt") == 0) {
            printf("COLCRT [-] [-2] [file ...]\n\n"
                   "Filter underline characters and format half-lines for CRT screens.\n"
                   "  -       Suppress all underlining.\n"
                   "  -2      Double-space the output.\n");
            return 0;
        } else if (_stricmp(cmd, "factor") == 0) {
            printf("FACTOR [number ...]\n\n"
                   "Factorize positive integers into prime factors using wheel factorization.\n"
                   "Reads numbers from command arguments or standard input.\n");
            return 0;
        } else if (_stricmp(cmd, "primes") == 0) {
            printf("PRIMES [start [stop]]\n\n"
                   "Generate prime numbers in range from start to stop.\n"
                   "If stop is omitted, generates primes starting from start.\n");
            return 0;
        } else if (_stricmp(cmd, "dc") == 0) {
            printf("DC [-e expression] [file ...]\n\n"
                   "Reverse-Polish notation (RPN) desk calculator.\n"
                   "  -e expr Evaluate expression string and exit.\n"
                   "Commands: + - * / %% ^ p (print top) n (print pop) f (dump stack) c (clear) d (dup) r (reverse) q (quit).\n");
            return 0;
        } else if (_stricmp(cmd, "sponge") == 0) {
            printf("SPONGE [-a] [file]\n\n"
                   "Soak up standard input in memory and write to file.\n"
                   "Allows in-place reading and writing to the same file in a pipeline.\n"
                   "  -a      Append to file instead of overwriting.\n");
            return 0;
        } else if (_stricmp(cmd, "ts") == 0) {
            printf("TS [-r] [-s] [format]\n\n"
                   "Timestamp standard input lines.\n"
                   "  -r      Output relative time elapsed since the previous line.\n"
                   "  -s      Output elapsed time since execution start.\n"
                   "  format  Custom strftime(3) format string.\n");
            return 0;
        } else if (_stricmp(cmd, "calendar") == 0) {
            printf("CALENDAR [-a] [-f file] [-A days] [-B days]\n\n"
                   "Reminder and appointment calendar service.\n"
                   "Scans calendar file for lines beginning with month/day dates.\n"
                   "  -f file Specify calendar file path (default: 'calendar').\n"
                   "  -A days Check days ahead into the future (default: 1).\n"
                   "  -B days Check days behind in the past (default: 0).\n");
            return 0;
        } else if (_stricmp(cmd, "morse") == 0) {
            printf("MORSE [-d] [-s] [string ...]\n\n"
                   "Translate text to and from Morse code.\n"
                   "  -d      Decode Morse code dots and dashes back into characters.\n"
                   "  -s      Display spaces between encoded words.\n");
            return 0;
        } else if (_stricmp(cmd, "sockstat") == 0) {
            printf("SOCKSTAT [-4] [-6] [-c] [-l] [-p ports] [-P proto]\n\n"
                   "List open network sockets and process ownership.\n"
                   "  -4      Show IPv4 sockets only.\n"
                   "  -6      Show IPv6 sockets only.\n"
                   "  -c      Show connected sockets.\n"
                   "  -l      Show listening sockets.\n"
                   "  -p port Filter by local or foreign port number.\n"
                   "  -P pr   Filter by protocol (tcp or udp).\n");
            return 0;
        } else if (_stricmp(cmd, "dig") == 0 || _stricmp(cmd, "drill") == 0) {
            printf("DIG [@server] [-t type] [-x ip] [+short] name\n\n"
                   "DNS lookup utility for querying domain nameservers.\n"
                   "  @server Specify nameserver IP address to query.\n"
                   "  -t type Query resource record type (A, AAAA, MX, TXT, NS, CNAME, SOA).\n"
                   "  -x ip   Perform reverse IPv4 PTR lookup.\n"
                   "  +short  Display brief answer values only.\n");
            return 0;
        } else if (_stricmp(cmd, "curl") == 0) {
            printf("CURL [-o file] [-s] [-v] [-I] [-L] [-A agent] URL\n\n"
                   "Command-line tool for transferring data from network URLs.\n"
                   "  -o file Write output to destination file instead of stdout.\n"
                   "  -s      Silent or quiet mode.\n"
                   "  -v      Make the operation more talkative / verbose.\n"
                   "  -I      Fetch the HTTP headers only.\n"
                   "  -L      Follow server HTTP redirects.\n"
                   "  -A str  Send custom User-Agent string to server.\n");
            return 0;
        } else if (_stricmp(cmd, "fuser") == 0) {
            printf("FUSER [-k] [-s] [-u] [-v] [-signal] file ...\n\n"
                   "Identify and signal processes using or locking files or sockets via Restart Manager.\n"
                   "  -k      Kill processes accessing the named file.\n"
                   "  -s      Silent mode: suppress warning outputs.\n"
                   "  -u      Display user/process context for locking handles.\n"
                   "  -v      Verbose table output (USER, PID, ACCESS, COMMAND).\n");
            return 0;
        } else if (_stricmp(cmd, "dos2unix") == 0 || _stricmp(cmd, "unix2dos") == 0) {
            printf("%s [-k] [-q] [-v] [-f] [-s] [-m] [-r] [-n infile outfile] [file ...]\n\n"
                   "Convert line endings between DOS (CRLF) and Unix (LF) formats.\n"
                   "  -k, --keepdate    Keep output file date same as input.\n"
                   "  -q, --quiet       Quiet mode: suppress all warnings.\n"
                   "  -v, --verbose     Verbose operation: report converted files.\n"
                   "  -f, --force       Force conversion of binary files.\n"
                   "  -s, --safe        Skip binary files if null bytes detected (default).\n"
                   "  -m, --add-bom     Add UTF-8 Byte Order Mark.\n"
                   "  -r, --remove-bom  Remove UTF-8 Byte Order Mark.\n"
                   "  -n, --newfile     Write to new file (requires pairs of infile outfile).\n"
                   "  -o, --oldfile     Convert and replace file in-place (default).\n",
                   (_stricmp(cmd, "dos2unix") == 0) ? "DOS2UNIX" : "UNIX2DOS");
            return 0;
        } else if (_stricmp(cmd, "devinfo") == 0) {
            printf("DEVINFO [-v] [-u]\n\n"
                   "Print Windows system hardware device and CPU tree.\n"
                   "  -v      Display detailed verbose system metrics and core architectures.\n"
                   "  -u      Display resource allocation hierarchy.\n");
            return 0;
        } else if (_stricmp(cmd, "sha512") == 0 || _stricmp(cmd, "sha512sum") == 0) {
            printf("SHA512 [-q] [-r] [-s string] [file ...]\n\n"
                   "Calculate 512-bit cryptographic hash digest.\n"
                   "  -q      Quiet mode: print only the digest string.\n"
                   "  -r      Reverse format: output hash followed by filename.\n"
                   "  -s str  Calculate hash directly on string argument.\n");
            return 0;
        } else if (_stricmp(cmd, "sha384") == 0 || _stricmp(cmd, "sha384sum") == 0) {
            printf("SHA384 [-q] [-r] [-s string] [file ...]\n\n"
                   "Calculate 384-bit cryptographic hash digest.\n"
                   "  -q      Quiet mode: print only the digest string.\n"
                   "  -r      Reverse format: output hash followed by filename.\n"
                   "  -s str  Calculate hash directly on string argument.\n");
            return 0;
        } else if (_stricmp(cmd, "signify") == 0) {
            printf("SIGNIFY -S|-V|-G [-p pubkey] [-s seckey] [-m message] [-x sigfile]\n\n"
                   "Cryptographic signature creation and verification utility.\n"
                   "  -G      Generate new Ed25519 keypair.\n"
                   "  -S      Sign message file using secret key.\n"
                   "  -V      Verify signature of message file using public key.\n");
            return 0;
        } else if (_stricmp(cmd, "leave") == 0) {
            printf("LEAVE [[+]hhmm]\n\n"
                   "Remind you when you have to leave with terminal alarm.\n"
                   "  +min    Number of minutes from now.\n"
                   "  hhmm    Time of day to trigger alarm (e.g. 1730 for 5:30 PM).\n");
            return 0;
        } else if (_stricmp(cmd, "rot13") == 0) {
            printf("ROT13 [file ...]\n\n"
                   "Rotate characters by 13 positions (standard Caesar cipher filter).\n");
            return 0;
        } else if (_stricmp(cmd, "deroff") == 0) {
            printf("DEROFF [-w] [file ...]\n\n"
                   "Remove roff, nroff, and troff formatting macros from text files.\n"
                   "  -w      Output word list only.\n");
            return 0;
        } else if (_stricmp(cmd, "lookbib") == 0) {
            printf("LOOKBIB keyword [database ...]\n\n"
                   "Search bibliographic reference databases for matching keyword records.\n");
            return 0;
        } else if (_stricmp(cmd, "chop") == 0) {
            printf("CHOP [-b bytes] [-p prefix] [file]\n\n"
                   "Split binary or stream files into precision byte chunks.\n"
                   "  -b sz   Size of each chunk in bytes (default: 1048576).\n"
                   "  -p str  Prefix for output chunk filenames (default: 'x').\n");
            return 0;
        } else if (_stricmp(cmd, "diff") == 0) {
            printf("DIFF [-u | -U num] [-c] [-i] [-w] [-b] [-B] [-q] [-r] [-N] [-s] file1 file2\n\n"
                   "Compare files line by line.\n"
                   "  -u, -U num   Output unified diff with num lines of context (default: 3).\n"
                   "  -c           Output context diff format.\n"
                   "  -i           Ignore case distinctions.\n"
                   "  -w           Ignore all whitespace.\n"
                   "  -b           Ignore changes in amount of whitespace.\n"
                   "  -B           Ignore changes that insert/delete blank lines.\n"
                   "  -q           Brief mode: report only whether files differ.\n"
                   "  -s           Report identical files.\n"
                   "  -r           Recursively compare subdirectories.\n"
                   "  -N           Treat absent files as empty in directory diffs.\n");
            return 0;
        } else if (_stricmp(cmd, "patch") == 0) {
            printf("PATCH [-p num] [-R] [-i patchfile] [-s] [-b] [-E] [target]\n\n"
                   "Apply a diff file to an original.\n"
                   "  -p num  Strip num leading path components from file names.\n"
                   "  -R      Reverse patch: undo the changes.\n"
                   "  -i file Read patch from specified file (default: stdin).\n"
                   "  -s      Silent mode: suppress non-error output.\n"
                   "  -b      Create backup of original file (.orig).\n"
                   "  -E      Remove file if empty after patching.\n");
            return 0;
        } else if (_stricmp(cmd, "truncate") == 0) {
            printf("TRUNCATE [-c] -s [+|-|%%]size[K|M|G|T] file ...\n\n"
                   "Shrink or extend the size of files to the specified size.\n"
                   "  -c           Do not create files that do not exist.\n"
                   "  -s size      Target size in bytes or with K, M, G, T suffixes.\n"
                   "               +size extends, -size shrinks, %%size rounds up to multiple.\n"
                   "  -r ref_file  Reference file to copy size from.\n");
            return 0;
        } else if (_stricmp(cmd, "tree") == 0) {
            printf("TREE [-L depth] [-d] [-a] [-f] [-s] [-h] [-p] [--noreport] [dir ...]\n\n"
                   "Visual directory hierarchy tree with ANSI colored output.\n"
                   "  -L depth     Max display depth of directory tree.\n"
                   "  -d           List directories only.\n"
                   "  -a           All files are listed (including hidden files).\n"
                   "  -f           Print full relative path prefix for each file.\n"
                   "  -s           Print file size in bytes.\n"
                   "  -h           Print file size in human-readable units (K, M, G).\n"
                   "  -p           Print file permission attributes.\n");
            return 0;
        } else if (_stricmp(cmd, "watch") == 0) {
            printf("WATCH [-n seconds] [-d] [-t] command [args ...]\n\n"
                   "Execute a program periodically, displaying the output fullscreen.\n"
                   "  -n seconds   Specify refresh interval in seconds (default: 2.0).\n"
                   "  -d           Highlight differences between successive updates.\n"
                   "  -t           Turn off title/header display.\n"
                   "  Press 'q' or ESC to exit watch mode.\n");
            return 0;
        } else if (_stricmp(cmd, "chflags") == 0) {
            printf("CHFLAGS [-R] [-v] flags file ...\n\n"
                   "Change file system attributes and security flags.\n"
                   "  -R           Recursively traverse directories.\n"
                   "  -v           Verbose output.\n"
                   "  flags:       [no]hidden, [no]system, [no]readonly, [no]archive\n"
                   "               unblock / safe (removes Windows Zone.Identifier stream)\n");
            return 0;
        } else if (_stricmp(cmd, "nice") == 0 || _stricmp(cmd, "renice") == 0) {
            printf("NICE [-n priority_adj] command [args ...]\n"
                   "RENICE [-n priority] pid ...\n\n"
                   "Execute command or modify process with adjusted scheduling priority.\n"
                   "  Priority maps to Win32 priority classes (Idle, Below Normal, Normal, Above Normal, High).\n");
            return 0;
        } else if (_stricmp(cmd, "xxd") == 0) {
            printf("XXD [-c cols] [-p] [-r] [-i] [-l len] [-s seek] [-u] [infile [outfile]]\n\n"
                   "Make a hex dump or do the reverse.\n"
                   "  -c cols      Format cols octets per line (default: 16).\n"
                   "  -p           Continuous plain hex style.\n"
                   "  -r           Reverse operation: convert hex dump back to binary data.\n"
                   "  -i           Output in C include header array format.\n"
                   "  -u           Use uppercase hex letters.\n"
                   "  -l len       Stop after len octets.\n"
                   "  -s seek      Start at seek byte offset.\n");
            return 0;
        } else if (_stricmp(cmd, "shred") == 0) {
            printf("SHRED [-u] [-n iterations] [-z] [-v] [-f] file ...\n\n"
                   "Overwrite a file to hide its contents, and optionally delete it.\n"
                   "  -n num       Overwrite num iterations with cryptographic random data (default: 3).\n"
                   "  -z           Add a final overwrite with zeros to hide shredding.\n"
                   "  -u           Truncate and remove file after overwriting.\n"
                   "  -f           Force change permissions to enable writing.\n"
                   "  -v           Show progress.\n");
            return 0;
        } else if (_stricmp(cmd, "robocopy") == 0) {
            printf("ROBOCOPY source destination [file [file ...]] [options]\n\n"
                   "Robust File Copy for Windows with authentic logging and statistics.\n"
                   "  /S           Copy subdirectories, excluding empty ones.\n"
                   "  /E           Copy subdirectories, including empty ones.\n"
                   "  /LEV:n       Only copy the top n levels of the source directory tree.\n"
                   "  /MOV         Move files (delete from source after copying).\n"
                   "  /MOVE        Move files and dirs (delete from source after copying).\n"
                   "  /PURGE       Delete destination files/dirs that no longer exist in source.\n"
                   "  /MIR         Mirror a directory tree (equivalent to /E plus /PURGE).\n"
                   "  /L           List only - don't copy, timestamp or delete any files.\n"
                   "  /XF file ... Exclude files matching given names/paths/wildcards.\n"
                   "  /XD dir ...  Exclude directories matching given names/paths.\n"
                   "  /NFL         No File List - don't log file names.\n"
                   "  /NDL         No Directory List - don't log directory names.\n");
            return 0;
        } else if (_stricmp(cmd, "xcopy") == 0) {
            printf("XCOPY source destination [options]\n\n"
                   "Copies files and directory trees.\n"
                   "  /S           Copies directories and subdirectories except empty ones.\n"
                   "  /E           Copies directories and subdirectories, including any empty ones.\n"
                   "  /Y           Suppresses prompting to confirm you want to overwrite a file.\n"
                   "  /-Y          Causes prompting to confirm you want to overwrite a file.\n"
                   "  /Q           Quiet mode; does not display file names while copying.\n"
                   "  /F           Displays full source and destination file names while copying.\n"
                   "  /L           Displays files that would be copied.\n"
                   "  /H           Copies hidden and system files also.\n"
                   "  /R           Overwrites read-only files.\n"
                   "  /T           Creates directory structure, but does not copy files.\n"
                   "  /U           Copies only files that already exist in destination.\n"
                   "  /K           Copies attributes (preserves read-only status).\n"
                   "  /D[:date]    Copies files changed on or after date, or newer than dest.\n");
            return 0;
        } else if (_stricmp(cmd, "rsync") == 0) {
            printf("RSYNC [options] <source ...> <destination>\n\n"
                   "Fast, versatile, remote/local file copying and synchronization tool.\n"
                   "  -a, --archive         Archive mode: equivalent to -r and timestamp preservation.\n"
                   "  -v, --verbose         Increase verbosity.\n"
                   "  -q, --quiet           Quiet mode: suppress non-error messages.\n"
                   "  -r, --recursive       Recurse into directories.\n"
                   "  -u, --update          Skip files that are newer on destination.\n"
                   "  -n, --dry-run         Perform a trial run with no changes made.\n"
                   "  --delete              Delete extraneous files from dest directories.\n"
                   "  --exclude=pattern     Exclude files matching pattern.\n"
                   "  --include=pattern     Don't exclude files matching pattern.\n"
                   "  -P, --progress        Show progress during transfer.\n");
            return 0;
        } else if (_stricmp(cmd, "tar") == 0) {
            printf("TAR [-c|-x|-t] [-v] [-z] [-f archive] [-C dir] [-k] [--strip-components=n] [files ...]\n\n"
                   "Manipulate tape and POSIX USTAR archives (with RFC 1952 Gzip compression).\n"
                   "  -c           Create a new archive containing the specified items.\n"
                   "  -x           Extract copies of archive entries to disk.\n"
                   "  -t           List the contents of an archive to standard output.\n"
                   "  -v           Produce verbose output.\n"
                   "  -z           Compress with Gzip (or decompress .tar.gz / .tgz).\n"
                   "  -f archive   Read/write archive from specified file.\n"
                   "  -C dir       Change to directory before processing.\n"
                   "  -k           Do not overwrite existing files.\n"
                   "  --strip-components=n  Strip n leading directory components.\n");
            return 0;
        } else if (_stricmp(cmd, "zip") == 0) {
            printf("ZIP [-r] [-q] [-j] [-u] zipfile [files ...]\n\n"
                   "Package and compress files into PKZIP archive (RFC 1951 Deflate method 8).\n"
                   "  -r           Recurse into directories.\n"
                   "  -q           Quiet mode: eliminate informational messages.\n"
                   "  -j           Junk paths: store only file names, not directory paths.\n"
                   "  -u           Update: replace changed entries in zip archive.\n");
            return 0;
        } else if (_stricmp(cmd, "unzip") == 0) {
            printf("UNZIP [-l] [-q] [-o] [-n] [-d outdir] [-p] zipfile\n\n"
                   "List, test and extract compressed files in a ZIP archive (supports Stored & Deflate).\n"
                   "  -l           List archive contents (size, date, time, name).\n"
                   "  -q           Quiet mode: perform operations silently.\n"
                   "  -o           Overwrite existing files without prompting.\n"
                   "  -n           Never overwrite existing files.\n"
                   "  -d outdir    Extract files into specified directory.\n"
                   "  -p           Pipe extracted file contents to standard output.\n");
            return 0;
        } else if (_stricmp(cmd, "gzip") == 0 || _stricmp(cmd, "gunzip") == 0 || _stricmp(cmd, "zcat") == 0) {
            printf("GZIP [-d] [-c] [-k] [-f] [file ...]\n"
                   "GUNZIP [-c] [-k] [-f] [file ...]\n"
                   "ZCAT [file ...]\n\n"
                   "Compress or decompress files using RFC 1952 Gzip and RFC 1951 Deflate.\n"
                   "  -d      Decompress.\n"
                   "  -c      Write output on standard output; keep original files unchanged.\n"
                   "  -k      Keep (do not delete) input files.\n"
                   "  -f      Force overwrite of output files.\n");
            return 0;
        } else if (_stricmp(cmd, "wt") == 0 || _stricmp(cmd, "terminal") == 0) {
            printf("WT [-s|--status] [profile_name]\n"
                   "TERMINAL [-s|--status] [profile_name]\n\n"
                   "Windows Terminal profile detection and instance launcher.\n"
                   "  -s, --status   Check and display active Windows Terminal session (WT_SESSION).\n"
                   "  profile_name   Launch a new Windows Terminal window/tab with specified profile.\n");
            return 0;
        } else if (_stricmp(cmd, "jq") == 0) {
            printf("JQ [-r|--raw-output] [-c|--compact-output] [filter] [file]\n\n"
                   "Lightweight and flexible command-line JSON processor and filter.\n"
                   "  -r, --raw-output      Output raw strings without double quotes.\n"
                   "  -c, --compact-output  Output each JSON object on a single compact line.\n"
                   "  Filters:              . (identity/pretty-print), .field, .field.subfield\n"
                   "                        .items[], .items[0], .items[-1], keys, length\n");
            return 0;
        } else if (_stricmp(cmd, "compdef") == 0 || _stricmp(cmd, "compctl") == 0) {
            printf("COMPDEF [-d] [command [word1 word2 ...]]\n"
                   "COMPCTL [-d] [command [word1 word2 ...]]\n\n"
                   "Define or query programmable command tab completion words and options.\n"
                   "  compdef                  List all defined custom command completions.\n"
                   "  compdef cmd word1 word2  Define completion words/flags for cmd.\n"
                   "  compdef -d cmd           Delete custom completion for cmd.\n");
            return 0;
        }
    }

    printf("%sntzsh " NTZSH_VERSION " - Windows Z-Shell Clone\x1b[0m\n",
           light ? "\x1b[1;38;2;25;125;50m" : "\x1b[1;32m");
    printf("%s\n\n", NTZSH_COPYRIGHT);

    help_banner(light, "ZSH & POSIX BUILT-IN COMMANDS:");
    printf("  \x1b[33mcd [-L|-P] [dir|-|~|-N]\x1b[0m  Change working directory (supports / and \\, 'cd -N', 'cd old new')\n");
    printf("  \x1b[33mpushd [dir]\x1b[0m            Push directory onto directory stack\n");
    printf("  \x1b[33mpopd\x1b[0m                   Pop directory from directory stack\n");
    printf("  \x1b[33mdirs [-v|-c]\x1b[0m           Display directory stack (-v numbered, -c clear)\n");
    printf("  \x1b[33mbindkey [-v|-e|-s|-r]\x1b[0m  Query or configure ZLE keymap (Vi/Emacs) and custom key macros\n");
    printf("  \x1b[33mpwd [-L|-P]\x1b[0m            Print current working directory (logical or physical)\n");
    printf("  \x1b[33mecho [-n] [-e] [msg]\x1b[0m   Write arguments to standard output (escape/ANSI support)\n");
    printf("  \x1b[33mcat [file ...]\x1b[0m         Concatenate and display contents of one or more files\n");
    printf("  \x1b[33mexport [-p|-n] [VAR]\x1b[0m   Set, display, or unexport environment variables\n");
    printf("  \x1b[33munset [-v|-f] [VAR]\x1b[0m    Remove variables from shell environment\n");
    printf("  \x1b[33malias [-p] [name=cmd]\x1b[0m  Define, query, or print command aliases\n");
    printf("  \x1b[33munalias [-a] [name]\x1b[0m    Remove command aliases (-a removes all)\n");
    printf("  \x1b[33mwhich [-a|-s|-p] [cmd]\x1b[0m Locate command path, alias, function, or built-in\n");
    printf("  \x1b[33mhistory [-c|-r|-t|-d]\x1b[0m  Display (with timestamps), reverse, delete, or clear history\n");
    printf("  \x1b[33msource / . <file> [args]\x1b[0m Execute script with AST control flow and arguments\n");
    printf("  \x1b[33msetopt [opt|+o opt]\x1b[0m    Enable shell options (autocd, correct, posix/psox)\n");
    printf("  \x1b[33munsetopt [opt]\x1b[0m         Disable shell options\n");
    printf("  \x1b[33mzmodload [-u|-l] [dll]\x1b[0m      Load or unload dynamic Win32 C extension modules\n");
    printf("  \x1b[33memulate [sh|zsh]\x1b[0m       Switch between Zsh and POSIX (PSOX) emulation mode\n");
    printf("  \x1b[33mpsox [on|off]\x1b[0m          Quick toggle for POSIX scripting mode\n");
    printf("  \x1b[33mread [-r|-s|-p|-n|-t|-a] [v]\x1b[0m Read line from stdin into variables or array\n");
    printf("  \x1b[33mgetopts optstr name [args]\x1b[0m   Parse command options ($OPTIND, $OPTARG)\n");
    printf("  \x1b[33mclear [-x]\x1b[0m             Clear console screen & scrollback buffer\n");
    printf("  \x1b[33mhelp [command]\x1b[0m         Display general or command-specific documentation\n");
    printf("  \x1b[33mexit [code]\x1b[0m            Terminate ntzsh session with status code\n\n");

    help_banner(light, "JOB CONTROL & ASYNCHRONOUS EXECUTION:");
    printf("  \x1b[33mjobs [-l|-p|-r|-s] [%%n]\x1b[0m List active background and stopped jobs\n");
    printf("  \x1b[33mfg [%%job_id]\x1b[0m           Bring background or stopped job to foreground\n");
    printf("  \x1b[33mbg [%%job_id ...]\x1b[0m       Resume suspended jobs in the background\n");
    printf("  \x1b[33mstop [%%job_id ...]\x1b[0m     Suspend running jobs using native NT process suspension\n");
    printf("  \x1b[33mwait [pid|%%job_id ...]\x1b[0m Wait for background jobs to complete and return exit status\n");
    printf("  \x1b[33m<command> &\x1b[0m            Execute command or pipeline asynchronously in background\n");
    printf("  \x1b[36m$!\x1b[0m                     PID of the most recently backgrounded process\n\n");

    help_banner(light, "BSD CORE UTILITIES:");
    printf("  \x1b[1;34m[Process Management & Timing]\x1b[0m\n");
    printf("    \x1b[33mps [-aAefjlLuvx] [-o fmt] [-p pid]\x1b[0m Process status display (BSD aux/Windows metrics)\n");
    printf("    \x1b[33mkill [-s sig|-sig] pid ...\x1b[0m         Send signal to processes (kill -l to list signals)\n");
    printf("    \x1b[33mpkill / killall [-signal] name\x1b[0m     Kill processes by image name or regex pattern\n");
    printf("    \x1b[33mpgrep [-f|-i|-l|-v|-x] pattern\x1b[0m     Search processes by name and pattern\n");
    printf("    \x1b[33mtime [-p] command ...\x1b[0m              Measure real, user, and kernel CPU time\n");
    printf("    \x1b[33mtimeout [-s sig] duration cmd\x1b[0m      Run command with execution deadline\n");
    printf("    \x1b[33mwatch [-n sec] [-d] [-t] command\x1b[0m   Execute command periodically with live screen refresh\n");
    printf("    \x1b[33mnice [-n prio] / renice [-n prio]\x1b[0m  Process scheduling priority control (Win32 classes)\n");
    printf("  \x1b[1;34m[Binary, Encoding & Chunks]\x1b[0m\n");
    printf("    \x1b[33mod [-A fmt] [-t type] [-j n] [-N n]\x1b[0m Octal, decimal, hex, and byte dump filter\n");
    printf("    \x1b[33mpr [-h hdr] [-l len] [-d] [-n] [-t]\x1b[0m Paginate and format text files for printing\n");
    printf("    \x1b[33mcol [-b] [-f] [-x] / colcrt [-] [-2]\x1b[0m Filter backspaces, half-lines, and CRT formatting\n");
    printf("    \x1b[33mfactor [num ...] / primes [st [sp]]\x1b[0m  Integer prime factorization & prime sequence generator\n");
    printf("    \x1b[33mdc [-e expr] [file ...]\x1b[0m            Arbitrary RPN desk stack calculator\n");
    printf("    \x1b[33msponge [-a] [file]\x1b[0m                 Soak standard input into memory before writing to file\n");
    printf("    \x1b[33mts [-r] [-s] [format]\x1b[0m              Prepend timestamps to standard input lines\n");
    printf("    \x1b[33mcalendar [-a] [-f file] [-A d] [-B d]\x1b[0m Appointment and reminder scanner\n");
    printf("    \x1b[33mmorse [-d] [-s] [str ...]\x1b[0m          Translate text to and from Morse code\n");
    printf("    \x1b[33mhexdump / hd [-C|-b|-c|-d|-o|-x]\x1b[0m   Ascii, decimal, hexadecimal, octal dump\n");
    printf("    \x1b[33mstrings [-a|-o|-t format] [-n len]\x1b[0m Find printable strings in binary files\n");
    printf("    \x1b[33mbase64 [-d] / b64encode / b64decode\x1b[0m RFC 4648 Base64 stream encoding and decoding\n");
    printf("    \x1b[33msplit [-b bytes|-l lines] [-d]\x1b[0m     Split a file into pieces\n");
    printf("    \x1b[33mcmp [-l|-s] file1 file2\x1b[0m            Compare two files byte by byte\n");
    printf("  \x1b[1;34m[Scripting & Path Primitives]\x1b[0m\n");
    printf("    \x1b[33mmktemp [-d|-u|-q] [template]\x1b[0m       Create safe temporary file or directory\n");
    printf("    \x1b[33mrealpath [-q] file ...\x1b[0m             Resolve physical canonical path\n");
    printf("    \x1b[33mwhich / whereis [-a] cmd ...\x1b[0m       Locate executable binaries across PATH\n");
    printf("    \x1b[33muuidgen [-n num] [-o file] [-r]\x1b[0m    Generate unique RFC 4122 v4 UUIDs\n");
    printf("    \x1b[33mmkfifo [-m mode] name ...\x1b[0m          Create FIFO special file / Windows Named Pipe\n");
    printf("    \x1b[33mpbcopy [-pboard board]\x1b[0m             Copy standard input to Windows clipboard / pasteboard\n");
    printf("    \x1b[33mpbpaste [-pboard] [-Prefer fmt]\x1b[0m   Paste Windows clipboard / pasteboard data to stdout\n");
    printf("    \x1b[33mlockf [-k|-s|-t sec] file cmd\x1b[0m     Execute utility with Win32 LockFileEx advisory lock\n");
    printf("    \x1b[33mbanner [-w cols] string ...\x1b[0m        Print classic ASCII 5x7 block banners\n");
    printf("    \x1b[33mscript [-a|-q] [file [cmd]]\x1b[0m        Record typescript of terminal session\n");
    printf("    \x1b[33mpagesize\x1b[0m                           Print system memory page size in bytes\n");
    printf("  \x1b[1;34m[Network Primitives]\x1b[0m\n");
    printf("    \x1b[33msockstat [-4] [-6] [-c] [-l] [-p port]\x1b[0m List open sockets and active process ownership\n");
    printf("    \x1b[33mdig / drill [@srv] [-t type] name\x1b[0m   Advanced DNS resolver and nameserver interrogator\n");
    printf("    \x1b[33mcurl [-o file] [-s] [-v] [-I] URL\x1b[0m   HTTP/HTTPS/FTP transfer utility\n");
    printf("    \x1b[33mnetstat [-a] [-n] [-r] [-s] [-p pr]\x1b[0m Network connections, routing table, and protocol stats\n");
    printf("    \x1b[33mping [-c cnt] [-t sec] [-s sz] host\x1b[0m Send ICMP echo request packets to network host\n");
    printf("    \x1b[33mtraceroute [-m ttl] [-w sec] host\x1b[0m   Trace route path to network host using ICMP TTL probes\n");
    printf("    \x1b[33marp [-a] [-d host]\x1b[0m                 Display and control Address Resolution Protocol cache\n");
    printf("    \x1b[33mifconfig [-a|-l|-u|-d|-v] [if]\x1b[0m      Query network interface configurations, MAC & IPs\n");
    printf("    \x1b[33mwhois [-h server] [-p port] query\x1b[0m   Internet domain and network number directory service\n");
    printf("    \x1b[33mhost [-t type] [-v|-a] name\x1b[0m         DNS lookup utility for resolving IP and records\n");
    printf("    \x1b[33mnc / netcat [-l|-u|-z|-v|-w] [h] [p]\x1b[0m Winsock TCP/UDP probe, server & streaming Swiss Army knife\n");
    printf("    \x1b[33mfetch [-q|-s|-o file] URL\x1b[0m          Lightweight WinINet HTTP/HTTPS/FTP retriever\n");
    printf("  \x1b[1;34m[Text Processing & Formatters]\x1b[0m\n");
    printf("    \x1b[33mmore / less [-s] [-e] [-#] [file]\x1b[0m   Interactive CRT terminal text pager\n");
    printf("    \x1b[33mcaesar [rotation]\x1b[0m                  Decrypt or rotate Caesar ciphers (default: rot13)\n");
    printf("    \x1b[33mcsplit [-k|-s] [-f pfx] file pat\x1b[0m   Split file based on context or regular expression lines\n");
    printf("    \x1b[33mshar file ...\x1b[0m                      Create self-extracting shell archive script\n");
    printf("    \x1b[33mdiff3 [-m|-e] f1 f2 f3\x1b[0m             3-way file comparison, merge, and reconciliation\n");
    printf("    \x1b[33mdiff [-u|-c|-i|-w|-b|-q|-r|-s] f1 f2\x1b[0m Standard 2-way unified or context diff\n");
    printf("    \x1b[33mpatch [-p n|-R|-i file] [target]\x1b[0m    Apply or reverse unified diff patches\n");
    printf("    \x1b[33mxxd [-c n|-p|-r|-i|-u] [in [out]]\x1b[0m   Hexadecimal dumper and reverse binary patcher\n");
    printf("    \x1b[33mvis [-c|-l|-o|-w|-t|-F width]\x1b[0m     Visually encode non-printable/control characters\n");
    printf("    \x1b[33munvis [file ...]\x1b[0m                   Decode visual representations back to raw binary\n");
    printf("    \x1b[33mapply [-#|-a c|-d] cmd args\x1b[0m        Apply command to sets of arguments\n");
    printf("    \x1b[33mrs [-t|-T|-c c|-C c|-g gutter]\x1b[0m     Reshape and transpose data arrays and columns\n");
    printf("    \x1b[33mshuf [-n cnt|-o out|-e|-i lo-hi]\x1b[0m   Random permutations and line sampling\n");
    printf("    \x1b[33msum [-o 1|2|-r|-s] [file ...]\x1b[0m      Calculate BSD or SysV checksum and block counts\n");
    printf("    \x1b[33mncal [-w|-j|-e] [[month] year]\x1b[0m     Display calendar in BSD vertical month layout\n");
    printf("    \x1b[33munits [cnt] from-unit to-unit\x1b[0m      Multi-scale dimensional unit converter\n");
    printf("    \x1b[33mgrep [-E|-F|-i|-v|-c|-l|-n|-o|-q|-r|-w|-x]\x1b[0m Pattern search (BRE, ERE, fixed)\n");
    printf("    \x1b[33msed [-E|-i|-n] -e 'cmd'\x1b[0m            Stream editor (s///, addresses, in-place edit)\n");
    printf("    \x1b[33mawk [-F fs] [-v var=val] 'prog'\x1b[0m        One True AWK interpreter (fields, associative arrays)\n");
    printf("    \x1b[33mtsort [file]\x1b[0m                       Topological sort of dependency graph pairs (Kahn's algo)\n");
    printf("    \x1b[33mcolrm start [stop]\x1b[0m                 Remove selected character/tab column ranges from stdin\n");
    printf("    \x1b[33mlam [-s sep] file ...\x1b[0m              Laminate lines from multiple files side-by-side\n");
    printf("    \x1b[33mnl [-b type] [-i incr] [-s sep]\x1b[0m    Line numbering filter\n");
    printf("    \x1b[33mjoin [-1 n] [-2 n] [-t c] f1 f2\x1b[0m    Relational database join on common fields\n");
    printf("    \x1b[33mrev [file ...]\x1b[0m                     Reverse lines characterwise\n");
    printf("    \x1b[33mfmt [-c|-s] [-w width] [file ...]\x1b[0m  Simple optimal text formatter\n");
    printf("    \x1b[33mlook [-d|-f] string [file]\x1b[0m         Display lines beginning with prefix\n");
    printf("    \x1b[33mjot [-r] [-b word] [-w fmt] reps\x1b[0m   Print sequential or random data\n");
    printf("    \x1b[33mcut [-d delim] [-f|-c|-b list]\x1b[0m         Extract sections from lines\n");
    printf("    \x1b[33mtr [-c|-d|-s] set1 [set2]\x1b[0m          Translate, squeeze, or delete characters\n");
    printf("    \x1b[33msort [-n|-h|-r|-u|-k field]\x1b[0m            Sort lines of text files\n");
    printf("    \x1b[33muniq [-c|-d|-u|-i]\x1b[0m                 Report or omit repeated lines\n");
    printf("    \x1b[33mwc [-l|-w|-c|-m]\x1b[0m                   Print newline, word, and byte counts\n");
    printf("    \x1b[33mhead / tail [-n lines|-c bytes] [-f]\x1b[0m Output beginning or end of files (with follow)\n");
    printf("    \x1b[33mtee [-a]\x1b[0m                           Duplicate standard input to files and stdout\n");
    printf("    \x1b[33mcomm / column / paste / fold / expand\x1b[0m  Stream comparison, tabular layout, formatting\n");
    printf("    \x1b[33mdos2unix / unix2dos [-k|-q|-v|-m|-r]\x1b[0m In-place and pipe DOS/Unix line ending conversion\n");
    printf("  \x1b[1;34m[File & Filesystem Operations]\x1b[0m\n");
    printf("    \x1b[33mls [-l|-a|-A|-h|-1|-F|-R|-t|-S|-G]\x1b[0m List directory contents with BSD formatting\n");
    printf("    \x1b[33mfind <path> [-name|-type|-size|-exec]\x1b[0m Search for files in a directory hierarchy\n");
    printf("    \x1b[33mxargs [-n num] [-I str]\x1b[0m            Build and execute command lines from standard input\n");
    printf("    \x1b[33mbasename / dirname <path>\x1b[0m          Strip non-directory suffix or directory path\n");
    printf("    \x1b[33mtouch / stat / file\x1b[0m                Change timestamps, query file status, identify magic types\n");
    printf("    \x1b[33mln [-s] / readlink [-f]\x1b[0m            Create links and resolve canonical symlinks/junctions\n");
    printf("    \x1b[33mdu [-h|-d] / df [-h]\x1b[0m               Disk usage and filesystem disk space\n");
    printf("    \x1b[33mchmod / chown / sync\x1b[0m               Change permissions/attributes, ownership, flush buffers\n");
    printf("    \x1b[33mtree [-L depth] [-d] [-a] [-h]\x1b[0m      Visual directory hierarchy tree with ANSI formatting\n");
    printf("    \x1b[33mtruncate [-c] -s [+|-|%%]size file\x1b[0m  Shrink or extend file size (supports K, M, G suffixes)\n");
    printf("    \x1b[33mchflags [-R] flags file ...\x1b[0m        Set NTFS attributes and unblock Zone.Identifier stream\n");
    printf("    \x1b[33mshred [-u] [-n iter] [-z] file\x1b[0m     Secure multi-pass cryptographic file wiper\n");
    printf("  \x1b[1;34m[File Transfer, Sync & Archives]\x1b[0m\n");
    printf("    \x1b[33mrobocopy src dst [opts]\x1b[0m            Robust file copy with mirrors (/MIR) and statistics\n");
    printf("    \x1b[33mxcopy src dst [/S /E /Y /Q /H /R]\x1b[0m   Extended recursive file and directory copying\n");
    printf("    \x1b[33mrsync [-avunP] src dst\x1b[0m             Fast remote/local incremental directory sync\n");
    printf("    \x1b[33mtar [-c|-x|-t] [-v] [-z] [-f arch]\x1b[0m USTAR tape archive with RFC 1952 Gzip compression\n");
    printf("    \x1b[33mzip [-r] / unzip [-l|-d dir]\x1b[0m        PKZIP archive compression (Deflate) and extraction\n");
    printf("    \x1b[33mgzip / gunzip / zcat [file ...]\x1b[0m     RFC 1952 Gzip compression & decompression filter\n");
    printf("    \x1b[33mwt / terminal [-s] [profile]\x1b[0m        Windows Terminal profile launcher and session check\n");
    printf("    \x1b[33mcompdef / compctl [cmd words]\x1b[0m       Programmable command & option tab completion\n");
    printf("    \x1b[33mjq [-r|-c] [filter] [file]\x1b[0m          Lightweight pure C command-line JSON processor\n");
    printf("  \x1b[1;34m[Cryptographic Hashes & System Tools]\x1b[0m\n");
    printf("    \x1b[33msha512 / sha384 / sha256 / md5\x1b[0m   Cryptographic digests (supports -q, -r, -s string)\n");
    printf("    \x1b[33msignify -S|-V|-G\x1b[0m                   Ed25519 cryptographic key generation, signing, and verification\n");
    printf("    \x1b[33mdevinfo [-v] [-u]\x1b[0m                  Inspect Windows hardware device and CPU tree\n");
    printf("    \x1b[33mfuser [-k] [-s] [-u] file\x1b[0m          Identify and signal processes locking target files\n");
    printf("    \x1b[33mleave [[+]hhmm]\x1b[0m                    Terminal departure alarm and desktop reminder\n");
    printf("    \x1b[33mrot13 / deroff / lookbib / chop\x1b[0m    Text rotation, macro removal, biblio scan, and byte slicer\n");
    printf("    \x1b[33mcksum [file ...]\x1b[0m                   POSIX CRC32 checksum and byte counter\n");
    printf("    \x1b[33muname [-a|-s|-n|-r|-v|-m|-p]\x1b[0m        Print system information\n");
    printf("    \x1b[33msysctl [-a|-n] [name]\x1b[0m              Inspect Windows hardware and kernel MIB metrics\n");
    printf("    \x1b[33mtop [-b] [-d sec] [-n iter]\x1b[0m        Real-time dynamic system and process monitor\n");
    printf("    \x1b[33mvmstat [-w wait] [-c cnt]\x1b[0m          Report virtual memory, processor and paging statistics\n");
    printf("    \x1b[33mfree [-h|-m|-g|-t]\x1b[0m                 Display amount of free and used memory\n");
    printf("    \x1b[33mid / whoami / uptime\x1b[0m               User token, identity, system uptime and load\n");
    printf("    \x1b[33mdoas [-n|-N|-s] [-u user] cmd\x1b[0m      Execute command elevated (UAC) or as another user\n");
    printf("    \x1b[33menv / printenv\x1b[0m                     Environment inspection and customized command execution\n");
    printf("    \x1b[33msleep / yes / seq / printf / cal\x1b[0m       Delay execution, sequence generation, calendar\n\n");

    help_banner(light, "WINDOWS CMD.EXE BUILT-IN COMMANDS:");
    printf("  \x1b[1;34m[File Operations]\x1b[0m\n");
    printf("    \x1b[33mcopy <src> <dst>\x1b[0m     Copy files (supports wildcards, directory targets)\n");
    printf("    \x1b[33mdel / erase [/f/q/s]\x1b[0m Delete one or more files or directory contents\n");
    printf("    \x1b[33mmove <src> <dst>\x1b[0m     Move files or rename files/directories\n");
    printf("    \x1b[33mren / rename <s> <d>\x1b[0m Rename files within current directory\n");
    printf("    \x1b[33mtype <file ...>\x1b[0m      Display contents of text or binary files\n");
    printf("    \x1b[33mattrib [+/-r/h/s/a]\x1b[0m  Display or change file attributes (supports wildcards)\n");
    printf("  \x1b[1;34m[Directory Operations]\x1b[0m\n");
    printf("    \x1b[33mdir [/b/w/d/s/p/q/r/a/o/t/4/c]\x1b[0m List directory contents with authentic CMD output\n");
    printf("    \x1b[33mmd / mkdir <path>\x1b[0m    Create directory trees recursively\n");
    printf("    \x1b[33mrd / rmdir [/s] [/q]\x1b[0m Remove directory trees (/s recursive, /q quiet)\n");
    printf("  \x1b[1;34m[Process & System Management]\x1b[0m\n");
    printf("    \x1b[33mtasklist [/fo/nh/v/svc/m/fi]\x1b[0m Display running processes (TABLE, CSV, LIST)\n");
    printf("    \x1b[33mtaskkill [/pid/im/t/f/fi]\x1b[0m    Terminate processes by PID, Image Name, or Tree\n");
    printf("    \x1b[33mcls\x1b[0m                  Clear Windows console screen and attribute buffer\n");
    printf("    \x1b[33mpause\x1b[0m                Suspend execution and wait for keypress\n");
    printf("    \x1b[33mtimeout [/t sec] [/nobreak]\x1b[0m Pause for specified seconds or keypress\n");
    printf("    \x1b[33mver\x1b[0m                  Display authentic Microsoft Windows OS version\n");
    printf("    \x1b[33mvol [drive:]\x1b[0m         Display disk volume label and serial number\n\n");

    help_banner(light, "BATCH SCRIPTING & ENVIRONMENT:");
    printf("  \x1b[33mset [VAR[=VAL]]\x1b[0m        Display all, prefix match ('set PRO'), or assign variables\n");
    printf("  \x1b[33mset /a <expr>\x1b[0m          Evaluate arithmetic expressions and assign results\n");
    printf("  \x1b[33mset /p VAR=<prompt>\x1b[0m    Prompt user for console input and store into variable\n");
    printf("  \x1b[33mchoice [/c/n/cs/t/d/m]\x1b[0m Interactive single-key user selection with timeout & errorlevel\n");
    printf("  \x1b[33mshift [/n]\x1b[0m             Shift batch script parameter positions (%%0-%%9, shift /1)\n");
    printf("  \x1b[33mif [/i] [not] ...\x1b[0m      defined, exist, errorlevel, ==, EQU/NEQ, ( ... ) else ( ... )\n");
    printf("  \x1b[33mfor [/l|/r|/d|/f] %%i\x1b[0m  Numeric steps (/l), recursive search (/r), dirs (/d), tokens (/f)\n");
    printf("  \x1b[33m%%~ modifiers\x1b[0m           %%~dp0 (dir), %%~f0 (full), %%~nx0 (name.ext), %%~z1 (size), %%~t1 (time)\n");
    printf("  \x1b[33m%%VAR:~off,len%%\x1b[0m        Substring slicing (%%DATE:~0,4%%, %%STR:~-3%%, %%STR:~2,-2%%)\n");
    printf("  \x1b[33m%%VAR:find=rep%%\x1b[0m        Substring replacement (%%PATH:\\=/%%, %%VAR:*match=rep%%)\n");
    printf("  \x1b[33mcall :label / <file>\x1b[0m   Invoke batch subroutines or call batch scripts\n");
    printf("  \x1b[33mgoto <label|:eof>\x1b[0m      Jump to label in batch script or exit script (:eof)\n");
    printf("  \x1b[33msetlocal / endlocal\x1b[0m    Lexical environment rollback stack & delayed variable expansion (!VAR!)\n");
    printf("  \x1b[33mrem [comment]\x1b[0m          Batch script comment line\n\n");

    help_banner(light, "WINDOWS REGISTRY SUBSYSTEM:");
    printf("  \x1b[33mregistry <cmd> ...\x1b[0m     Read, write, delete, or list Registry keys (run 'help registry')\n\n");

    help_banner(light, "SCRIPTING & MATHEMATICS:");
    printf("  \x1b[36m$(( expr ))\x1b[0m            IEEE 754 64-bit float math (+, -, *, /, %%, **, sin, cos, sqrt)\n");
    printf("  \x1b[36m(( expr ))\x1b[0m             Arithmetic conditional evaluation\n");
    printf("  \x1b[36mParameter Expansion\x1b[0m    ${var:-def}, ${var:=def}, ${var:+alt}, ${var:?err}, ${var:off:len}\n");
    printf("  \x1b[36mZsh Modifiers\x1b[0m          ${var:t} (tail/basename), ${var:h} (head/dir), ${var:r} (root), ${var:e} (ext), :u, :l\n");
    printf("  \x1b[36mPattern Substitution\x1b[0m   ${var#pat}, ${var##pat}, ${var%%pat}, ${var%%%%pat}, ${var/find/rep}, ${var//find/rep}\n");
    printf("  \x1b[36mProcess Substitution\x1b[0m   <(command) and >(command) via Win32 temporary FIFOs/pipes\n");
    printf("  \x1b[36mPipeline Exit Status\x1b[0m   $pipestatus (Zsh 1-based array) and $PIPESTATUS (Bash 0-based array)\n");
    printf("  \x1b[36mDynamic Variables\x1b[0m     $RANDOM (0..32767), $SECONDS, $LINENO, $EPOCHSECONDS, $EPOCHREALTIME\n");
    printf("  \x1b[36mZsh Array Operations\x1b[0m  arr=(a b c), ${arr[1]}, ${arr[-1]}, ${#arr[@]} (length), ${arr[1,2]} (slice)\n");
    printf("  \x1b[36mBatch Extensions\x1b[0m      %%RANDOM%%, %%DATE%%, %%TIME%%, %%CD%%, %%ERRORLEVEL%%, ( cmd1 & cmd2 ) > file\n");
    printf("  \x1b[36mRedirection & Here-Docs\x1b[0m > , >> , < , 2>&1 , 1>&2 , << EOF , <<- EOF , <<< \"string\"\n");
    printf("  \x1b[36mSubshells\x1b[0m              ( commands ) with isolated working directory and environment\n");
    printf("  \x1b[36mtrap 'action' SIG\x1b[0m      Execute action string on EXIT (0), INT (2), or TERM (15)\n");
    printf("  \x1b[36mControl Flow\x1b[0m           if-then-elif-else-fi, case-in-esac, for-in-do-done, while/until-do-done\n");
    printf("  \x1b[36mFunctions\x1b[0m              func() { ... } with local variables and return\n");
    printf("  \x1b[36mPath Support\x1b[0m           Native support for UNIX / (e.g. /c/Users) and Windows \\\n\n");

    help_banner(light, "ZSH LINE EDITOR (ZLE) & UI FEATURES:");
    printf("  \x1b[36mVi Keymap Mode\x1b[0m        'bindkey -v' with normal/insert modes, modal cursor shapes and [INS]/[NOR]\n");
    printf("  \x1b[36mBracketed Paste\x1b[0m        Safe terminal paste mode (\\x1b[?2004h) preventing premature execution\n");
    printf("  \x1b[36mMagic Space\x1b[0m            ZLE history expansion on Space (!!, !$, !^, !*, !-n, !prefix)\n");
    printf("  \x1b[36mCategory Headers\x1b[0m       zstyle-formatted completion categories (-- commands --, -- files --, etc.)\n");
    printf("  \x1b[36mAuto-Closing Pairs\x1b[0m     Automatic matching quotes/brackets with center positioning & step-over\n");
    printf("  \x1b[36mExecution Timing\x1b[0m       Live execution duration measurement ([took 1.2s]) in prompt/RPROMPT\n");
    printf("  \x1b[36mDirectory Stack\x1b[0m        pushd, popd, dirs, and 'cd -<Tab>' interactive stack navigation\n");
    printf("  \x1b[36mProgrammable Bindings\x1b[0m  'bindkey -s <seq> <macro>' user keybinding injection\n");
    printf("  \x1b[36mSyntax Highlighting\x1b[0m   Real-time token coloring (green cmds, red unknown, yellow quotes, cyan flags)\n");
    printf("  \x1b[36mMenu Select (Tab)\x1b[0m     Interactive 2D candidate grid with arrow-key navigation and highlight\n");
    printf("  \x1b[36mAutosuggestions\x1b[0m       Dimmed history ghost text completed with Right or End\n");
    printf("  \x1b[36mReverse-i-search\x1b[0m      Interactive history search with Ctrl+R\n");
    printf("  \x1b[36mpush-line (Ctrl+Q)\x1b[0m    Stash current buffer, run intermediate command, auto-restore\n");
    printf("  \x1b[36mContinuation (PS2)\x1b[0m    Multiline editing on unclosed quotes ('quote>', 'dquote>') or blocks ('do>')\n");
    printf("  \x1b[36medit-command-line\x1b[0m     Ctrl+X Ctrl+E opens line buffer in %%EDITOR%% or notepad.exe\n");
    printf("  \x1b[36mSpelling Correction\x1b[0m   setopt correct prompts 'zsh: correct to ... [nyae]?' on typos\n");
    printf("  \x1b[36mRPROMPT / VCS Branch\x1b[0m  Right-hand prompt with Git branch '(main)' and time [HH:MM:SS]\n");
    printf("  \x1b[36mKill-Ring & Nav\x1b[0m       Ctrl+W, Ctrl+U, Ctrl+K, Ctrl+Y, Ctrl+Left/Right, Ctrl+A/E, Ctrl+L\n");
    return 0;
}
