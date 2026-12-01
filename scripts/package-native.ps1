param(
    [string]$QtRoot = '',
    [string]$CompilerRoot = '',
    [string]$NsisRoot = '',
    [string]$BuildDirectory = '',
    [string]$OutputDirectory = '',
    [switch]$SkipBuild,
    [switch]$PortableOnly,
    [switch]$SingleExe
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (-not $QtRoot) { $QtRoot = Join-Path $root '.toolchain\6.8.3\mingw_64' }
if (-not $CompilerRoot) { $CompilerRoot = Join-Path $root '.toolchain\Tools\mingw1310_64' }
if (-not $NsisRoot) { $NsisRoot = Join-Path $root '.toolchain\nsis\nsis-3.11' }

$cmake = Join-Path $root '.venv\Lib\site-packages\cmake\data\bin\cmake.exe'
if (-not (Test-Path -LiteralPath $cmake)) { $cmake = (Get-Command cmake -ErrorAction Stop).Source }
$needsNsis = -not $PortableOnly
if ($needsNsis -and -not (Test-Path -LiteralPath "$NsisRoot\makensis.exe")) {
    throw 'NSIS missing. Install NSIS 3 and pass -NsisRoot, or place it under .toolchain\nsis.'
}
if (-not $SkipBuild) {
    if ($BuildDirectory) { throw 'For an alternate build directory, build and test it first and use -SkipBuild.' }
    & "$PSScriptRoot\build-native.ps1" -QtRoot $QtRoot -CompilerRoot $CompilerRoot
}
$env:PATH = "$CompilerRoot\bin;$QtRoot\bin;$env:PATH"
$build = if ($BuildDirectory) { [System.IO.Path]::GetFullPath($BuildDirectory) } else { Join-Path $root 'build\native' }
if (-not (Test-Path -LiteralPath "$build\bin\CAD.exe")) { throw 'CAD.exe is missing. Build first.' }
$cache = Get-Content -LiteralPath "$build\CMakeCache.txt"
$versionLine = $cache | Where-Object { $_ -match '^CMAKE_PROJECT_VERSION:STATIC=' }
if (-not $versionLine) { throw 'Could not determine project version from CMake.' }
$version = ($versionLine -split '=', 2)[1]

# Create a fresh generated staging directory. Never package tests or stale build executables.
if (-not (Test-Path -LiteralPath $build)) { throw 'Invalid build directory.' }
$stage = Join-Path $build ('package-' + [guid]::NewGuid().ToString('N'))
$stageRoot = Join-Path $stage 'CAD'
New-Item -ItemType Directory -Path $stageRoot -Force | Out-Null
& $cmake --install $build --prefix $stageRoot --config Release
if ($LASTEXITCODE -ne 0) { throw 'CMake install failed.' }
& "$QtRoot\bin\windeployqt.exe" --release --compiler-runtime --no-translations --no-opengl-sw "$stageRoot\CAD.exe"
if ($LASTEXITCODE -ne 0) { throw 'Runtime deployment failed.' }
& "$PSScriptRoot\prepare-dwg-reader.ps1" -Destination (Join-Path $stageRoot 'tools\libredwg')
$stepSource=Join-Path $root 'tools\step\StepReader.py';$stepStamp=Join-Path $build 'bin\tools\step-v2\source.sha256'
if(-not (Test-Path -LiteralPath "$build\bin\tools\step-v2\cad-step-reader.exe") -or -not (Test-Path -LiteralPath $stepStamp)){throw 'STEP helper missing: run scripts/prepare-step-reader.ps1 for this build first.'}
if((Get-Content -LiteralPath $stepStamp -Raw).Trim() -ne (Get-FileHash -LiteralPath $stepSource -Algorithm SHA256).Hash){throw 'STEP helper is stale; rebuild it before packaging.'}
New-Item -ItemType Directory -Path "$stageRoot\tools\step-v2" -Force | Out-Null
Copy-Item -Path "$build\bin\tools\step-v2\*" -Destination "$stageRoot\tools\step-v2" -Recurse -Force
# Content-address the complete payload, not just the public version, so rebuilt
# releases cannot silently run an earlier extraction of the same version.
$payloadFiles = @(Get-ChildItem -LiteralPath $stageRoot -Recurse -File | Sort-Object FullName)
$fingerprints = foreach ($file in $payloadFiles) {
    $relative = $file.FullName.Substring($stageRoot.Length + 1).Replace('\','/')
    "$relative $((Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash)"
}
$hasher = [System.Security.Cryptography.SHA256]::Create()
try { $payloadHash = ([BitConverter]::ToString($hasher.ComputeHash([Text.Encoding]::UTF8.GetBytes(($fingerprints -join "`n"))))).Replace('-','').ToLowerInvariant() } finally { $hasher.Dispose() }
# Generate exact-file uninstall instructions. Never recursively remove a folder
# that may contain user drawings or other files.
$manifest = Join-Path $stage 'uninstall-files.nsh'
$uninstall = foreach ($file in $payloadFiles) {
    $relative = $file.FullName.Substring($stageRoot.Length + 1)
    if ($relative.Contains('"') -or $relative.Contains('$')) { throw "Unsupported installed filename: $relative" }
    '    Delete "$INSTDIR\' + $relative + '"'
}
$dirs = @(Get-ChildItem -LiteralPath $stageRoot -Recurse -Directory | Sort-Object { $_.FullName.Length } -Descending)
foreach ($dir in $dirs) { $relative=$dir.FullName.Substring($stageRoot.Length + 1); if($relative.Contains('"') -or $relative.Contains('$')) { throw "Unsupported installed directory: $relative" }; $uninstall += '    RMDir "$INSTDIR\' + $relative + '"' }
[System.IO.File]::WriteAllLines($manifest,[string[]]$uninstall,(New-Object System.Text.UTF8Encoding($false)))
if (-not (Test-Path -LiteralPath $root)) { throw 'Invalid project root.' }
$dist = if ($OutputDirectory) { [System.IO.Path]::GetFullPath($OutputDirectory) } else { Join-Path $root 'dist' }
New-Item -ItemType Directory -Path $dist -Force | Out-Null
$archive = Join-Path $dist "CAD-$version-Windows-x64.zip"
if (Test-Path -LiteralPath $archive) { Remove-Item -LiteralPath $archive -Force }
# Prefer Windows tar: it reads deployed DLLs without taking an exclusive handle.
# Compress-Archive can intermittently fail with "file in use" while antivirus or
# windeployqt is still releasing a freshly copied Qt DLL.
$tar = Get-Command tar.exe -ErrorAction SilentlyContinue
if ($tar) {
    & $tar.Source -a -c -f $archive -C (Split-Path -Parent $stageRoot) (Split-Path -Leaf $stageRoot)
}
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $archive)) {
    if (Test-Path -LiteralPath $archive) { Remove-Item -LiteralPath $archive -Force }
    Compress-Archive -LiteralPath $stageRoot -DestinationPath $archive -Force
}
if (-not (Test-Path -LiteralPath $archive)) { throw 'Portable archive creation failed.' }
# bsdtar on Windows can write non-ASCII names in the local code page while
# setting the UTF-8 flag, so Chinese documentation filenames extract as mojibake.
# Repair the central directory with the actual characters before shipping.
$python = Join-Path $root '.venv\Scripts\python.exe'
if (Test-Path -LiteralPath $python) {
    & $python (Join-Path $PSScriptRoot 'repair-zip-names.py') $archive
    if ($LASTEXITCODE -ne 0) { throw 'Portable archive filename repair failed.' }
}
$single = $null
if ($needsNsis) {
    $single = Join-Path $dist "CAD-$version.exe"
    & "$NsisRoot\makensis.exe" /V3 /WX /INPUTCHARSET UTF8 "/DINPUT_DIR=$stageRoot" "/DOUTPUT_FILE=$single" "/DVERSION=$version" "/DPAYLOAD_HASH=$payloadHash" "/DICON_FILE=$build\generated\branding\qiao.ico" "$root\resources\windows\portable.nsi"
    if ($LASTEXITCODE -ne 0) { throw 'Single-file portable compilation failed.' }
}
if ($needsNsis -and -not $SingleExe) {
    $setup = Join-Path $dist "CAD-$version-Setup.exe"
    & "$NsisRoot\makensis.exe" /V3 /WX /INPUTCHARSET UTF8 "/DINPUT_DIR=$stageRoot" "/DOUTPUT_FILE=$setup" "/DVERSION=$version" "/DUNINSTALL_MANIFEST=$manifest" "/DICON_FILE=$build\generated\branding\qiao.ico" "$root\resources\windows\installer.nsi"
    if ($LASTEXITCODE -ne 0) { throw 'Installer compilation failed.' }
}

# Execute the exact staged application with deployed libraries, not an SDK copy.
$process = Start-Process -FilePath "$stageRoot\CAD.exe" -ArgumentList '--smoke-test' -PassThru -Wait
if ($process.ExitCode -ne 0) { throw 'Packaged application startup failed.' }
Write-Host "Portable package: $archive"
if ($single) { Write-Host "Single-file portable executable: $single" }
if ($needsNsis -and -not $SingleExe) { Write-Host "Setup executable: $setup" }
Write-Host "Staged application: $stageRoot\CAD.exe"

# Reaching this point means every verification above succeeded. Exit explicitly
# so a benign stderr warning from a native helper (for example windeployqt's
# missing-translations notice) cannot make CI report a failed package.
exit 0
