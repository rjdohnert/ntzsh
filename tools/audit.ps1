# ntzsh Copyright (C) 2026, PC/OpenSystems LLC

$ErrorActionPreference = "Stop"

& .\build.ps1
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& .\bin\zsh.exe --self-test
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& python .\tests\fuzz_smoke.py .\bin\zsh.exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& python .\tests\conpty_zle_test.py .\bin\zsh.exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$sources = Get-ChildItem .\src -Recurse -Filter *.c
foreach ($source in $sources) {
    & clang.exe --analyze -Xclang -analyzer-output=text -Wall -Wextra `
        -Wno-unused-parameter -Isrc $source.FullName -o NUL
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

Write-Host "Audit complete: build, tests, fuzz smoke, and $($sources.Count) analyzer targets passed."
