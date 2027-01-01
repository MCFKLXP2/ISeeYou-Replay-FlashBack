param([string]$JavaHome=$env:JAVA_HOME, [string]$ClasspathFile="",
      [string]$LoomRoot="$env:USERPROFILE/.gradle/caches/fabric-loom/minecraftMaven/net/minecraft/minecraft-merged-intermediary",
      [ValidateRange(1,11)][int[]]$Profiles=@(1,2,3,4,5,6,7,8,9,10,11))
$ErrorActionPreference='Stop'
$oldJava=$env:JAVA_HOME; $oldPath=$env:PATH
Push-Location $PSScriptRoot
try {
  if (!$JavaHome) {throw 'Provide -JavaHome or set JAVA_HOME to a JDK 21 directory.'}
  $env:JAVA_HOME=$JavaHome; $env:PATH="$JavaHome/bin;$oldPath"
  foreach ($n in "java","javac","jar") { if (!(Test-Path "$JavaHome/bin/$n.exe")) {throw "Missing $n"} }
  & "$JavaHome/bin/java.exe" -version; if ($LASTEXITCODE) {throw "java"}
  & "$JavaHome/bin/javac.exe" -version; if ($LASTEXITCODE) {throw "javac"}
  if (!$ClasspathFile) {throw 'Supply -ClasspathFile as described in ICUViewer/README.md.'}
  $argfile=(Resolve-Path $ClasspathFile).Path
  # One javac argument file: -cp "...". Drop the reference client before binding the target.
  $argline=[IO.File]::ReadAllText($argfile).Trim()
  if ($argline -notmatch '^-cp "([^"]+)"$') { throw "Expected a -cp argument file" }
  $libs=($Matches[1].Split(";") | Where-Object {$_ -notmatch "(client-intermediary|minecraft-merged-intermediary[^/\\]*)[.]jar$"}) -join ";"
  $base=(New-Item -ItemType Directory -Force -Path ("build/"+[guid]::NewGuid().ToString("N"))).FullName
  $idx=0
  foreach ($i in $Profiles) {
    $game = @(Get-ChildItem -LiteralPath $LoomRoot -Directory -Filter "1.21.$i-*" | ForEach-Object {Get-ChildItem -LiteralPath $_.FullName -Filter "minecraft-merged-intermediary-1.21.$i-*.jar" -File})
    if ($game.Count -ne 1) {throw "Expected one intermediary jar for 1.21.$i"}
    $folder=New-Item -ItemType Directory -Path (Join-Path $base "$i")
    $cp=Join-Path $folder.FullName "compile.txt"
    [IO.File]::WriteAllText($cp,'-cp "'+($game[0].FullName.Replace("\","/")+";"+$libs)+'"')
    $files=@((Get-ChildItem src -File -Filter *.java | Where-Object { $_.Name -notin @("Keys.java","Local.java") }).FullName)
    if ($i -ge 9) { $files+=@("src/modern/Keys.java","src/modern/Inputs.java") } else { $files+=@("src/Keys.java","src/classic/Inputs.java") }
    if ($i -ge 11) { $files+="src/latest/Local.java" } else { $files+="src/Local.java" }
    if ($i -ge 5) { $files+="src/current/NativeTags.java" } else { $files+="src/legacy/NativeTags.java" }
    $classes=New-Item -ItemType Directory -Path (Join-Path $folder.FullName classes)
    & "$JavaHome/bin/javac.exe" --release 21 -encoding UTF-8 -proc:none "@$cp" -d $classes.FullName @files
    if ($LASTEXITCODE) {throw "Viewer compiler 1.21.$i"}
    $meta=[IO.File]::ReadAllText((Resolve-Path src/fabric.mod.json).Path) | ConvertFrom-Json
    $meta.depends.minecraft=if ($i -eq 1) {">=1.21 <=1.21.1"} else {"1.21.$i"}
    [IO.File]::WriteAllText((Join-Path $classes.FullName fabric.mod.json),($meta | ConvertTo-Json -Depth 8))
    Copy-Item -LiteralPath ../LICENSE -Destination (Join-Path $classes.FullName LICENSE)
    $out="build/ICUViewer-$($meta.version)-mc1.21.$i.jar"
    & "$JavaHome/bin/jar.exe" cf $out -C $classes.FullName . -C src icu-view.mixins.json
    if ($LASTEXITCODE) {throw "Viewer jar 1.21.$i"}
    $idx++; Write-Host "$([int](100*$idx/$Profiles.Count))% PASS 1.21.$i $((Get-FileHash $out).Hash)"
  }
} finally { Pop-Location; $env:JAVA_HOME=$oldJava; $env:PATH=$oldPath }
