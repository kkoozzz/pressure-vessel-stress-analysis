param(
    [Parameter(Mandatory=$true)][string]$QtRoot,
    [Parameter(Mandatory=$true)][string]$CompilerBin,
    [string]$FastCAESourceDirectory = "",
    [string]$PythonExecutable = "python",
    [string]$CalculixExecutable = $env:CCX_EXECUTABLE
)
$ErrorActionPreference = "Stop"
# Qt 5.14 MinGW/MOC cannot reliably build a source tree with Chinese paths.
# Copy only this module into a fresh ASCII directory. Never modify FastCAE.
$stage = Join-Path ([System.IO.Path]::GetTempPath()) ("pvsolver_build_" + [guid]::NewGuid().ToString("N"))
if ($stage -match '[^\x00-\x7F]') { throw "Set TEMP to a writable ASCII directory before building with Qt 5.14 MinGW." }
New-Item -ItemType Directory -Path $stage | Out-Null
$source = Join-Path $stage "src"
New-Item -ItemType Directory -Path $source | Out-Null
Get-ChildItem -LiteralPath $PSScriptRoot | Where-Object { $_.Name -ne 'verify.ps1' } | Copy-Item -Destination $source -Recurse
$env:PATH = "$CompilerBin;$(Join-Path $QtRoot 'bin');$env:PATH"
$build = Join-Path $stage "build"
$arguments = @('-S',$source,'-B',$build,'-G','MinGW Makefiles',"-DCMAKE_PREFIX_PATH=$QtRoot",'-DCMAKE_BUILD_TYPE=Release')
if ($FastCAESourceDirectory) { $arguments += "-DPV_FASTCAE_SOURCE_DIR=$FastCAESourceDirectory" }
& cmake @arguments 2>&1 | Tee-Object -FilePath (Join-Path $stage 'build.txt')
if ($LASTEXITCODE -ne 0) { throw "CMake configuration failed. Evidence retained in $stage" }
& cmake --build $build --parallel 4 2>&1 | Tee-Object -FilePath (Join-Path $stage 'build.txt') -Append
if ($LASTEXITCODE -ne 0) { throw "Build failed. Evidence retained in $stage" }
$env:PV_PYTHON_EXECUTABLE = (Get-Command $PythonExecutable -ErrorAction Stop).Source
$env:PV_ADAPTER_SCRIPT = (Resolve-Path (Join-Path $PSScriptRoot '..\OperatorsModel\calculix_solver.py')).Path
$env:PV_BENCHMARK_CONFIG = (Resolve-Path (Join-Path $PSScriptRoot '..\..\TestCases\CalculiX\dn500_closed_end.json')).Path
if ($CalculixExecutable) { $env:CCX_EXECUTABLE = $CalculixExecutable }
& (Join-Path $build 'pv_solver_tests.exe') -o "$(Join-Path $stage 'qt-tests.txt'),txt" -v1
$testExitCode = $LASTEXITCODE
Get-Content -LiteralPath (Join-Path $stage 'qt-tests.txt')
Write-Output "Build and test evidence retained in $stage"
if ($testExitCode -ne 0) { throw "Qt process tests failed." }
