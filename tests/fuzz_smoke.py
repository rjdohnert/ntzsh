"""Deterministic parser-smoke fuzzing for ntzsh's expression and quoting paths."""

from __future__ import annotations

import random
import subprocess
import sys
from pathlib import Path


ALPHABET = "abcXYZ0123 _-'\\\"\\\\;|&()[]{}"


def payload(seed: int) -> str:
    rng = random.Random(seed)
    value = "".join(rng.choice(ALPHABET) for _ in range(1 + rng.randrange(80)))
    return value.replace("\\", "\\\\").replace("'", "'\\''")


def main() -> int:
    executable = Path(sys.argv[1]).resolve()
    failures: list[str] = []
    for seed in range(60):
        cases = (
            f"echo '{payload(seed)}'",
            f"echo $(( {seed % 7} ? {seed % 13} : (1 / 0) ))",
            f"echo '{payload(seed + 1000)}' | tr a-z A-Z",
        )
        for command in cases:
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
            if completed.returncode not in (0, 1):
                failures.append(
                    f"exit {completed.returncode}: {command!r}: "
                    f"{completed.stderr.decode(errors='replace')[:200]}"
                )

    if failures:
        print("\n".join(failures[:20]), file=sys.stderr)
        return 1
    print("fuzz smoke: 180 deterministic parser/execution cases passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
