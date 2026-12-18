# ntzsh Copyright (C) 2026, PC/OpenSystems LLC

$ErrorActionPreference = "Stop"

& .\build.ps1
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& .\bin\zsh.exe --self-test
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& .\build.ps1 -Sanitize -OutFile bin/zsh_ubsan.exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& .\bin\zsh_ubsan.exe --self-test
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& python .\tests\fuzz_smoke.py .\bin\zsh.exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& python .\tests\conpty_zle_test.py .\bin\zsh.exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& python .\tests\omz_integration_test.py .\bin\zsh.exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$sources = Get-ChildItem .\src -Recurse -Filter *.c
$ErrorActionPreference = "Continue"
foreach ($source in $sources) {
    $aout = & clang.exe --analyze -Xclang -analyzer-output=text -Wall -Wextra `
        -Wno-unused-parameter -Isrc $source.FullName -o NUL 2>&1
    if ($LASTEXITCODE -ne 0) {
        $aout | Write-Host
        exit $LASTEXITCODE
    }
    $warns = $aout | Select-String -Pattern ":\d+:\d+: warning:"
    if ($warns) {
        $aout | Write-Host
        Write-Error "Static analyzer warnings detected in $($source.FullName)"
        exit 1
    }
}
$ErrorActionPreference = "Stop"

Write-Host "Audit complete: build, tests, fuzz smoke, and $($sources.Count) analyzer targets passed."
