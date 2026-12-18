"""Deterministic + mutation-based parser and utility fuzzing for ntzsh."""

from __future__ import annotations

import random
import subprocess
import sys
from pathlib import Path


ALPHABET = "abcXYZ0123 _-'\\\"\\\\;|&()[]{}<>$%#*?/"


def payload(seed: int) -> str:
    rng = random.Random(seed)
    value = "".join(rng.choice(ALPHABET) for _ in range(1 + rng.randrange(80)))
    return value.replace("\\", "\\\\").replace("'", "'\\''")


def mutation_case(seed: int) -> str:
    rng = random.Random(seed + 50000)
    raw = "".join(rng.choice(ALPHABET) for _ in range(1 + rng.randrange(48)))
    safe = raw.replace("'", "'\\''")
    kind = seed % 6
    if kind == 0:
        # Parameter expansion & flags under random payloads
        return f"x='{safe}'; echo \"${{(U)x}}\" \"${{x:-fallback}}\" \"${{x#*}}\""
    if kind == 1:
        # Regex / grep / ReDoS guard (must not hang or crash)
        return f"echo 'aaaaaaaaaaaaaaaaaaaaaaaaaaaa' | grep -E '(a+)+b|{rng.choice(['[', '(', '*', 'a+'])}' >/dev/null 2>&1; true"
    if kind == 2:
        # Malformed / deeply nested JSON in jq
        depth = 1 + (seed % 20)
        js = ("[" * depth) + ("1," if seed % 2 else "") + ("]" * depth)
        return f"echo '{js}' | jq '.' >/dev/null 2>&1; true"
    if kind == 3:
        # sed / awk stream fuzzing
        return f"echo '{safe}' | sed 's/[a-z]/X/g' | awk '{{print $1}}' >/dev/null 2>&1; true"
    if kind == 4:
        # printf / strftime fuzzing (must reject invalid specs safely without CRT abort)
        return f"printf '%s\\n' '{safe}' >/dev/null 2>&1; strftime '%Q%Z%' 0 >/dev/null 2>&1; true"
    # AST / array / glob edge cases
    return f"a=('{safe}' ''); echo \"${{a:#*}}\" \"${{#a[@]}}\" >/dev/null 2>&1; true"


def main() -> int:
    executable = Path(sys.argv[1]).resolve()
    failures: list[str] = []
    total = 0

    for seed in range(60):
        cases = (
            f"echo '{payload(seed)}'",
            f"echo $(( {seed % 7} ? {seed % 13} : (1 / 0) ))",
            f"echo '{payload(seed + 1000)}' | tr a-z A-Z",
            mutation_case(seed),
            mutation_case(seed + 100),
            mutation_case(seed + 200),
        )
        for command in cases:
            total += 1
            try:
                completed = subprocess.run(
                    [str(executable), "-c", command],
                    capture_output=True,
                    timeout=5,
                    check=False,
                )
            except subprocess.TimeoutExpired:
                failures.append(f"timeout: {command!r}")
                continue
            if completed.returncode not in (0, 1, 2):
                failures.append(
                    f"exit {completed.returncode}: {command!r}: "
                    f"{completed.stderr.decode(errors='replace')[:200]}"
                )

    if failures:
        print("\n".join(failures[:20]), file=sys.stderr)
        return 1
    print(f"fuzz smoke: {total} deterministic + mutation fuzz cases passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
