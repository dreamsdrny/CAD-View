param([string]$Destination = '')
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
if(-not $Destination){$Destination=Join-Path $root 'build\native\bin\tools\step-v2'}
$python=Join-Path $root '.venv\Scripts\python.exe'
if(-not (Test-Path -LiteralPath $python)){throw 'STEP helper build requires the project .venv Python.'}
& $python -c "import OCP, PyInstaller; assert OCP.__version__.startswith('7.8.1')"
if($LASTEXITCODE -ne 0){throw 'Install cadquery-ocp==7.8.1.1.post1 and pyinstaller==6.22.3 into .venv before building the STEP helper.'}
# Skip the expensive PyInstaller run when nothing relevant changed: source hash,
# dependency versions and this script itself all feed the build stamp.
$sourceHash=(Get-FileHash -LiteralPath (Join-Path $root 'tools\step\StepReader.py') -Algorithm SHA256).Hash
$versions=(& $python -c "import OCP, PyInstaller; print(OCP.__version__, PyInstaller.__version__)") -join ' '
$stampInput=$sourceHash+'|'+$versions+'|'+(Get-FileHash -LiteralPath $PSCommandPath -Algorithm SHA256).Hash
$sha=[System.Security.Cryptography.SHA256]::Create()
$expectedStamp=[System.BitConverter]::ToString($sha.ComputeHash([System.Text.Encoding]::UTF8.GetBytes($stampInput))).Replace('-','')
$exePath=Join-Path $Destination 'cad-step-reader.exe'
$stampPath=Join-Path $Destination 'build-stamp.sha256'
if((Test-Path -LiteralPath $exePath) -and (Test-Path -LiteralPath $stampPath) -and ((Get-Content -LiteralPath $stampPath -Raw).Trim() -eq $expectedStamp)){
    Write-Host "STEP helper unchanged; skipping PyInstaller rebuild ($Destination)"
    return
}
$tag=[guid]::NewGuid().ToString('N');$dist=Join-Path $root ("build\step-helper-"+$tag);$work=Join-Path $root ("build\step-helper-work-"+$tag)
& $python -m PyInstaller --noconfirm --clean --onedir --console --name cad-step-reader --distpath $dist --workpath $work --specpath $work (Join-Path $root 'tools\step\StepReader.py')
if($LASTEXITCODE -ne 0){throw 'STEP helper compilation failed.'}
$built=Join-Path $dist 'cad-step-reader';if(-not (Test-Path -LiteralPath "$built\cad-step-reader.exe")){throw 'STEP helper executable missing.'}
New-Item -ItemType Directory -Path $Destination -Force | Out-Null
Copy-Item -Path "$built\*" -Destination $Destination -Recurse -Force
$licenses=Join-Path $Destination 'licenses';New-Item -ItemType Directory -Path $licenses -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $root '.venv\Lib\site-packages\cadquery_ocp\LICENSE') -Destination (Join-Path $licenses 'OCP-APACHE-2.0.txt')
Copy-Item -LiteralPath (Join-Path $root '.venv\Lib\site-packages\vtk-9.3.1.dist-info\LICENSE') -Destination (Join-Path $licenses 'VTK-LICENSE.txt')
Copy-Item -LiteralPath (Join-Path $root '.venv\Lib\site-packages\pyinstaller-6.22.3.dist-info\licenses\COPYING.txt') -Destination (Join-Path $licenses 'PYINSTALLER-LICENSE.txt')
Copy-Item -LiteralPath (Join-Path $root 'tools\step\StepReader.py') -Destination (Join-Path $licenses 'StepReader.py.txt')
Copy-Item -LiteralPath (Join-Path $root 'tools\step\THIRD-PARTY-NOTICE.txt') -Destination $licenses
$licenseRoot='https://raw.githubusercontent.com/Open-Cascade-SAS/OCCT/V7_8_1'
foreach($name in @('LICENSE_LGPL_21.txt','OCCT_LGPL_EXCEPTION.txt')){Invoke-WebRequest -Uri "$licenseRoot/$name" -OutFile (Join-Path $licenses $name)}
[System.IO.File]::WriteAllText((Join-Path $Destination 'source.sha256'),(Get-FileHash -LiteralPath (Join-Path $root 'tools\step\StepReader.py') -Algorithm SHA256).Hash)
[System.IO.File]::WriteAllText($stampPath,$expectedStamp)
Write-Host "STEP reader deployed to $Destination"
