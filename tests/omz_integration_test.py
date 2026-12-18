import ctypes
import os
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from conpty_zle_test import ConPtySession, WAIT_OBJECT_0, kernel32, wt


def build_omz_fixture(root_dir):
    omz_dir = os.path.join(root_dir, "oh-my-zsh")
    themes_dir = os.path.join(omz_dir, "themes")
    git_dir = os.path.join(omz_dir, "plugins", "git")
    zle_dir = os.path.join(omz_dir, "plugins", "zle_sim")
    fpath_dir = os.path.join(omz_dir, "completions")
    for d in (themes_dir, git_dir, zle_dir, fpath_dir):
        os.makedirs(d, exist_ok=True)

    with open(os.path.join(fpath_dir, "_git"), "w", encoding="utf-8") as f:
        f.write(
            "#compdef git\n"
            "_arguments '(-h)-h[show help]' '(-v)-v[verbose]' "
            "'*:subcommand:->cmds'\n"
            "if [[ \"$state\" == \"cmds\" ]]; then\n"
            "  local -a subcmds\n"
            "  subcmds=(status commit checkout branch)\n"
            "  compadd -a subcmds\n"
            "fi\n"
        )

    with open(os.path.join(git_dir, "git.plugin.zsh"), "w", encoding="utf-8") as f:
        f.write(
            "alias gst='git status'\n"
            "alias gco='git checkout'\n"
            "zstyle ':completion:*' menu select\n"
        )

    with open(os.path.join(zle_dir, "zle_sim.plugin.zsh"), "w", encoding="utf-8") as f:
        f.write(
            "_omz_pre_redraw() {\n"
            "  if [[ \"$BUFFER\" == \"git\" ]]; then\n"
            "    export POSTDISPLAY=' status'\n"
            "    region_highlight=('0 3 fg=green,bold')\n"
            "  else\n"
            "    export POSTDISPLAY=''\n"
            "    region_highlight=()\n"
            "  fi\n"
            "}\n"
            "zle -N zle-line-pre-redraw _omz_pre_redraw\n"
        )

    with open(os.path.join(themes_dir, "robbyrussell_like.zsh-theme"), "w", encoding="utf-8") as f:
        f.write(
            "_omz_precmd() { export OMZ_THEME_PRECMD=1; }\n"
            "add-zsh-hook precmd _omz_precmd\n"
            "export PROMPT='%B%F{cyan}OMZ_PROMPT%f%b %(?.ok.err) > '\n"
        )

    with open(os.path.join(omz_dir, "oh-my-zsh.sh"), "w", encoding="utf-8") as f:
        omz_posix = omz_dir.replace("\\", "/")
        f.write(
            f"fpath=({omz_posix}/completions)\n"
            "autoload -Uz compinit colors add-zsh-hook\n"
            "colors\n"
            "compinit\n"
            "for p in $plugins; do\n"
            f"  if [[ -f \"{omz_posix}/plugins/$p/$p.plugin.zsh\" ]]; then\n"
            f"    source \"{omz_posix}/plugins/$p/$p.plugin.zsh\"\n"
            "  fi\n"
            "done\n"
            "if [[ -n \"$ZSH_THEME\" ]]; then\n"
            f"  source \"{omz_posix}/themes/$ZSH_THEME.zsh-theme\"\n"
            "fi\n"
        )

    zshrc_path = os.path.join(root_dir, ".zshrc")
    omz_posix = omz_dir.replace("\\", "/")
    with open(zshrc_path, "w", encoding="utf-8") as f:
        f.write(
            f"export ZSH=\"{omz_posix}\"\n"
            "export ZSH_THEME=\"robbyrussell_like\"\n"
            "plugins=(git zle_sim)\n"
            "source \"$ZSH/oh-my-zsh.sh\"\n"
        )
    return omz_dir, zshrc_path


def run_phase_a_scripted(exe, env, zshrc_path):
    zshrc_posix = zshrc_path.replace("\\", "/")
    script = (
        f"source \"{zshrc_posix}\"; "
        "alias gst; "
        "zstyle -s ':completion:*' menu mval; "
        "arr=(alpha.c beta.tmp gamma.c); "
        "echo \"RES:${mval}:${arr:#*.tmp}:${(M)arr:#*.c}\"; "
        "print -P \"$PROMPT\""
    )
    proc = subprocess.run(
        [exe, "-c", script],
        env=env,
        capture_output=True,
        text=True,
        timeout=10,
    )
    if proc.returncode != 0:
        raise AssertionError(f"Phase A exited with {proc.returncode}: {proc.stderr!r}")
    out = proc.stdout
    if "git status" not in out:
        raise AssertionError(f"Expected OMZ git alias 'gst' in output, got: {out!r}")
    if "RES:select:alpha.c gamma.c:alpha.c gamma.c" not in out:
        raise AssertionError(f"Expected zstyle + array filtering output, got: {out!r}")
    if "OMZ_PROMPT" not in out:
        raise AssertionError(f"Expected formatted OMZ theme prompt in output, got: {out!r}")


def run_phase_b_conpty(exe, env, zshrc_path):
    saved = {k: os.environ.get(k) for k in ("HOME", "USERPROFILE", "ZSH")}
    os.environ["HOME"] = env["HOME"]
    os.environ["USERPROFILE"] = env["USERPROFILE"]
    os.environ["ZSH"] = env["ZSH"]
    pty = None
    try:
        pty = ConPtySession(exe, cols=90, rows=28)
        # 1. Wait for default prompt, then source .zshrc -> oh-my-zsh.sh
        pty.wait_for("%", timeout=6.0)
        pty.clear_output()
        zshrc_posix = zshrc_path.replace("\\", "/")
        pty.send(f"source \"{zshrc_posix}\"\r")
        pty.wait_for("ok > ", timeout=6.0)
        time.sleep(0.1)

        # 2. Type 'git' and verify region_highlight + POSTDISPLAY ghost text render
        pty.clear_output()
        pty.send("git")
        out = pty.wait_for("status", timeout=5.0)
        if "\x1b[32m" not in out or "\x1b[1m" not in out:
            raise AssertionError(f"Expected region_highlight bold green SGR in output: {out!r}")
        if "\x1b[90m" not in out:
            raise AssertionError(f"Expected POSTDISPLAY dim ghost ANSI in output: {out!r}")

        # 3. Press space + Tab to trigger _git compsys completion menu
        pty.clear_output()
        pty.send(" \t")
        menu_out = pty.wait_for("commit", timeout=5.0)
        if "status" not in menu_out and "checkout" not in menu_out:
            raise AssertionError(f"Expected _git compsys candidates in menu, got: {menu_out!r}")

        # Cancel menu, clear line, and run an OMZ alias check
        pty.send("\x1b")
        time.sleep(0.15)
        pty.send("\x15")
        pty.clear_output()
        pty.send("echo OMZ_CONPTY_OK\r")
        pty.wait_for("OMZ_CONPTY_OK", timeout=5.0)

        # 4. Clean exit
        pty.send("exit\r")
        res = kernel32.WaitForSingleObject(pty.pi.hProcess, 3000)
        if res != WAIT_OBJECT_0:
            raise AssertionError("zsh.exe did not exit cleanly on exit command")
        code = wt.DWORD(1)
        kernel32.GetExitCodeProcess(pty.pi.hProcess, ctypes.byref(code))
        if code.value != 0:
            raise AssertionError(f"Expected exit code 0, got {code.value}")
    finally:
        if pty is not None:
            pty.close()
        for k, v in saved.items():
            if v is None:
                os.environ.pop(k, None)
            else:
                os.environ[k] = v


def main():
    exe = sys.argv[1] if len(sys.argv) > 1 else r".\bin\zsh.exe"
    with tempfile.TemporaryDirectory(prefix="ntzsh_omz_") as tmp:
        omz_dir, zshrc_path = build_omz_fixture(tmp)
        env = os.environ.copy()
        env["HOME"] = tmp
        env["USERPROFILE"] = tmp
        env["ZSH"] = omz_dir.replace("\\", "/")

        run_phase_a_scripted(exe, env, zshrc_path)
        run_phase_b_conpty(exe, env, zshrc_path)
        print("omz integration test: scripted bootstrap + live ConPTY OMZ plugins passed")


if __name__ == "__main__":
    main()
