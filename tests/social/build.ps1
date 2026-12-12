# Build and run the Social feed harnesses (host-only, no game needed).
#   tests\social\build.ps1            text harness: the posts, the rules, the save
#   tests\social\build.ps1 -Render    also the render harness -> build\social\render\f*.png
# vcvars64.bat is broken on this machine ("\Windows was unexpected at this time"), so the
# MSVC environment is set by hand, the way tools/build.ps1's Enable-MsvcEnvironment does.
param([switch]$Render)
$ErrorActionPreference = 'Stop'
$root = Resolve-Path "$PSScriptRoot\..\.."
$vs = 'F:\Program Files\Microsoft Visual Studio\2022\Community'
$msvc = Get-ChildItem "$vs\VC\Tools\MSVC" -Directory | Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
$k = 'C:\Program Files (x86)\Windows Kits\10'
$v = (Get-ChildItem "$k\Include" -Directory | Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1).Name
$env:PATH = "$($msvc.FullName)\bin\Hostx64\x64;$k\bin\$v\x64;$env:PATH"
$env:INCLUDE = "$($msvc.FullName)\include;$k\Include\$v\ucrt;$k\Include\$v\shared;$k\Include\$v\um;$k\Include\$v\winrt"
$env:LIB = "$($msvc.FullName)\lib\x64;$k\Lib\$v\ucrt\x64;$k\Lib\$v\um\x64"
$out = "$root\build\social"
New-Item -ItemType Directory -Force $out | Out-Null
Push-Location $root
try {
    cl /nologo /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Isrc /Fe:$out\social_harness.exe /Fo:$out\ tests\social\social_harness.c | Out-Null
    if ($LASTEXITCODE) { throw "social_harness did not compile" }
    & "$out\social_harness.exe"
    $rc = $LASTEXITCODE
    if ($Render) {
        cl /nologo /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Isrc /Fe:$out\social_render.exe /Fo:$out\ tests\social\social_render.c | Out-Null
        if ($LASTEXITCODE) { throw "social_render did not compile" }
        & "$out\social_render.exe" "$out\render-ops.txt" 2>$null
        python tools\social_render.py "$out\render-ops.txt" "$out\render" --every 8
    }
    exit $rc
} finally { Pop-Location }
