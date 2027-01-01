# ISeeYou integrated Bukkit build; -Original selects the upstream Kotlin build.
# Requires Windows PowerShell 5.1 or PowerShell 7 on Windows.
[CmdletBinding()]
param(
    [ValidateSet('8', '11', '17', '21', '24', '25')]
    [string]$JavaVersion = '21',
    [string]$JavaHome,
    [ValidateSet('Auto', 'Maven', 'Gradle')]
    [string]$BuildTool = 'Gradle',
    [string]$LeavesHome = $env:LEAVES_HOME,
    [string]$GradlePath,
    [switch]$Original,
    [string]$MavenPath,
    [string[]]$BuildArguments,
    [switch]$CheckEnvironment
)

if ($MyInvocation.InvocationName -eq '.') {
    throw 'Invoke build.ps1 with & or -File; dot-sourcing is not supported.'
}
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
# Native stderr is not an exit status (java -version writes to stderr).
$PSNativeCommandUseErrorActionPreference = $false


$savedJavaHome = $env:JAVA_HOME
$savedPath = $env:PATH
$savedGradle = $env:GRADLE_USER_HOME
$locationPushed = $false

function Invoke-CheckedNative {
    param([string]$Executable, [string[]]$Arguments)
    & $Executable @Arguments
    $nativeExitCode = $LASTEXITCODE
    if ($nativeExitCode -ne 0) {
        throw "Command failed with exit code ${nativeExitCode}: $Executable"
    }
}

try {
    $jdkHome = if ($JavaHome) { $JavaHome } else { $env:JAVA_HOME }
    if (!$jdkHome) { throw 'Specify -JavaHome or set JAVA_HOME to the required JDK.' }
    $jdkHome = (Resolve-Path -LiteralPath $jdkHome -ErrorAction Stop).ProviderPath
    foreach ($exe in @('java.exe', 'javac.exe')) {
        if (-not (Test-Path -LiteralPath (Join-Path $jdkHome "bin\$exe") -PathType Leaf)) {
            throw "Missing JDK executable: $jdkHome\bin\$exe"
        }
    }
    $env:JAVA_HOME = $jdkHome
    $env:PATH = "$jdkHome\bin;$savedPath"
    Push-Location -LiteralPath $PSScriptRoot
    $locationPushed = $true


    $hasPom = Test-Path -LiteralPath (Join-Path $PSScriptRoot 'pom.xml') -PathType Leaf
    $hasGradle = (Test-Path -LiteralPath (Join-Path $PSScriptRoot 'build.gradle') -PathType Leaf) -or
        (Test-Path -LiteralPath (Join-Path $PSScriptRoot 'build.gradle.kts') -PathType Leaf) -or
        (Test-Path -LiteralPath (Join-Path $PSScriptRoot 'settings.gradle') -PathType Leaf) -or
        (Test-Path -LiteralPath (Join-Path $PSScriptRoot 'settings.gradle.kts') -PathType Leaf)
    if ($BuildTool -eq 'Auto') {
        if ($hasPom -and $hasGradle) { throw 'Both Maven and Gradle files exist; specify -BuildTool.' }
        if ($hasPom) { $BuildTool = 'Maven' }
        elseif ($hasGradle) { $BuildTool = 'Gradle' }
        else { throw 'No Maven or Gradle project found beside build.ps1.' }
    }

    if ($BuildTool -eq 'Maven') {
        if (-not $hasPom) { throw 'Maven build requires pom.xml beside build.ps1.' }
        $wrapper = Join-Path $PSScriptRoot 'mvnw.cmd'
        $toolPath = if (Test-Path -LiteralPath $wrapper -PathType Leaf) { $wrapper } else { $MavenPath }
        $defaultArguments = @('clean', 'package')
    }
    else {
        if (-not $hasGradle) { throw 'Gradle build requires build/settings.gradle(.kts) beside build.ps1.' }
        $toolPath = Join-Path $PSScriptRoot 'gradlew.bat'
        if ($GradlePath) { $toolPath = $GradlePath }
        $defaultArguments = if ($Original) { @('build') } else { @('clean', 'build') }
    }
    if (-not (Test-Path -LiteralPath $toolPath -PathType Leaf)) {
        throw "Build tool not found: $toolPath. Restore the project wrapper or configure MavenPath."
    }
    $toolPath = (Resolve-Path -LiteralPath $toolPath).ProviderPath
    Write-Host "Project: $PSScriptRoot"
    Write-Host "JAVA_HOME: $jdkHome"
    Write-Host "Build tool: $BuildTool ($toolPath)"
    Invoke-CheckedNative -Executable (Join-Path $jdkHome 'bin\java.exe') -Arguments @('-version')
    Invoke-CheckedNative -Executable (Join-Path $jdkHome 'bin\javac.exe') -Arguments @('-version')
    $compiler = & (Join-Path $jdkHome 'bin\javac.exe') -version 2>&1
    if ($LASTEXITCODE -ne 0 -or $compiler -notmatch "^javac $JavaVersion(?:[.]|$)") { throw "Expected JDK $JavaVersion" }

    $toolArguments = if ($CheckEnvironment) { @('--version') }
        elseif ($BuildArguments -and $BuildArguments.Count -gt 0) { $BuildArguments }
        else { $defaultArguments }
    if ($BuildTool -eq 'Gradle') {
        # Pin the Gradle build JVM; Java toolchains still follow project config.
        $toolArguments = @("-Dorg.gradle.java.home=$jdkHome") + @($toolArguments)
    }
    if ($BuildTool -eq 'Gradle' -and !$Original) {
        if (!$CheckEnvironment) {
            if (!$LeavesHome) { throw 'Supply -LeavesHome or set LEAVES_HOME to an initialized Leaves 1.21.8 directory.' }
            $leaves = (Resolve-Path -LiteralPath $LeavesHome).ProviderPath
            $toolArguments = @('-p','inventory',"-PleavesHome=$leaves",'--no-daemon','--no-watch-fs','--max-workers=2') + $toolArguments
        }
        Invoke-CheckedNative -Executable $toolPath -Arguments @('--version')
        if ($CheckEnvironment) { return }
    }
    Invoke-CheckedNative -Executable $toolPath -Arguments $toolArguments
    if (-not $CheckEnvironment) {
        Write-Host 'Build succeeded. Check main artifacts and test results for every module.'
        $outputDirectory = if ($BuildTool -eq 'Maven') { 'target' } elseif ($Original) { 'build\libs' } else { 'inventory/build/libs' }
        $outputPath = Join-Path $PSScriptRoot $outputDirectory
        if (Test-Path -LiteralPath $outputPath -PathType Container) {
            Get-ChildItem -LiteralPath $outputPath -Filter '*.jar' -File |
                Select-Object FullName, Length, LastWriteTime
        }
    }
}
finally {
    if ($locationPushed) { Pop-Location }
    $env:JAVA_HOME = $savedJavaHome
    $env:PATH = $savedPath
    $env:GRADLE_USER_HOME = $savedGradle
}
