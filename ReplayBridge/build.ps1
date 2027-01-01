param([switch]$Test,[switch]$LinuxCLI)
$ErrorActionPreference='Stop'
Push-Location $PSScriptRoot
try {
    if ($LinuxCLI) {
        & python -u linux/build.py
        if ($LASTEXITCODE -ne 0) { throw "Linux build failed: $LASTEXITCODE" }
        return
    }
    $vs = $env:VSINSTALLDIR
    if (!$vs) {
        $vswhere = "${env:ProgramFiles(x86)}/Microsoft Visual Studio/Installer/vswhere.exe"
        if (Test-Path -LiteralPath $vswhere) {
            $vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        }
    }
    if (!$vs) {throw 'Install Visual Studio with MSVC x64 and Windows SDK.'}
    $env:RB_VC = Join-Path $vs 'VC/Auxiliary/Build/vcvars64.bat'
    $env:RB_TEST = if ($Test) {'yes'} else {'no'}
    New-Item -ItemType Directory -Force build/obj,dist/v2.3.0 | Out-Null
    & cmd.exe /d /c 'call build.cmd'
    if($LASTEXITCODE -ne 0){throw "Build failed: $LASTEXITCODE"}
    Get-FileHash dist/v2.3.0/ReplayBridge.exe
} finally {Pop-Location}
