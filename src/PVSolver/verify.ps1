param(
    [Parameter(Mandatory=$true)][string]$QtRoot,
    [Parameter(Mandatory=$true)][string]$CompilerBin,
    [string]$FastCAESourceDirectory = '',
    [string]$PythonExecutable = $env:PV_PYTHON_EXECUTABLE,
    [string]$CalculixExecutable = $env:CCX_EXECUTABLE
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\SolverRuntime.ps1"
$runtime = Get-PVSolverRuntime $PythonExecutable $CalculixExecutable
$QtRoot = (Get-Item -LiteralPath $QtRoot).FullName
$CompilerBin = (Get-Item -LiteralPath $CompilerBin).FullName
$required = @("$QtRoot\lib\cmake\Qt5\Qt5Config.cmake", "$CompilerBin\mingw32-make.exe", "$CompilerBin\g++.exe")
if ($FastCAESourceDirectory) {
    $FastCAESourceDirectory = (Get-Item -LiteralPath $FastCAESourceDirectory).FullName
    $required += "$FastCAESourceDirectory\FITK_Kernel\FITKCore\FITKOperatorRepo.h"
}
foreach ($file in $required) {
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { throw "Missing build prerequisite: $file" }
}
$cmake = (Get-Command cmake -CommandType Application -ErrorAction Stop | Select-Object -First 1).Source

# Qt 5.14 MinGW/MOC needs an ASCII build path. Stage only this module.
$stage = Join-Path ([System.IO.Path]::GetTempPath()) ("pvsolver_build_" + [guid]::NewGuid().ToString('N'))
if ($stage -match '[^\x00-\x7F]') { throw 'Set TEMP to a writable ASCII directory before building with Qt 5.14 MinGW.' }
$source = Join-Path $stage 'src'
$build = Join-Path $stage 'build'
$buildLog = Join-Path $stage 'build.txt'
$testLog = Join-Path $stage 'qt-tests.txt'
New-Item -ItemType Directory -Path $source -Force | Out-Null
Write-Output "Build and test evidence retained in $stage"
Get-ChildItem -LiteralPath $PSScriptRoot -File |
    Where-Object { $_.Extension -in '.cpp','.h' -or $_.Name -eq 'CMakeLists.txt' } |
    Copy-Item -Destination $source
Copy-Item -LiteralPath "$PSScriptRoot\tests" -Destination $source -Recurse

# The staged CMake project cannot infer the real checkout from its parent.
$overrides = @{
    PATH = "$CompilerBin;$QtRoot\bin;$env:PATH"
    PV_PYTHON_EXECUTABLE = $runtime.Python
    CCX_EXECUTABLE = $runtime.Ccx
    PV_ADAPTER_SCRIPT = $runtime.Adapter
    PV_BENCHMARK_CONFIG = $runtime.Config
}
$saved = @{}
try {
    foreach ($name in $overrides.Keys) {
        $saved[$name] = [Environment]::GetEnvironmentVariable($name, 'Process')
        [Environment]::SetEnvironmentVariable($name, $overrides[$name], 'Process')
    }
    $arguments = @('-S',$source,'-B',$build,'-G','MinGW Makefiles',"-DCMAKE_PREFIX_PATH=$QtRoot",'-DCMAKE_BUILD_TYPE=Release')
    if ($FastCAESourceDirectory) { $arguments += "-DPV_FASTCAE_SOURCE_DIR=$FastCAESourceDirectory" }
    & $cmake @arguments 2>&1 | Tee-Object -FilePath $buildLog
    if ($LASTEXITCODE -ne 0) { throw "CMake configuration failed. See $buildLog" }
    & $cmake --build $build --parallel 4 2>&1 | Tee-Object -FilePath $buildLog -Append
    if ($LASTEXITCODE -ne 0) { throw "Build failed. See $buildLog" }
    & (Join-Path $build 'pv_solver_tests.exe') -o "$testLog,txt" -v1
    $testExitCode = $LASTEXITCODE
    $lines = Get-Content -LiteralPath $testLog -Encoding UTF8
    $lines
    if ($testExitCode -ne 0 -or ($lines -match '^SKIP\s*:') -or
        -not ($lines -match '^PASS\s*:\s*ProcessTests::realSolver\(\)')) {
        throw "Qt tests failed, skipped or missing realSolver. See $testLog"
    }
}
finally {
    foreach ($name in $saved.Keys) {
        [Environment]::SetEnvironmentVariable($name, $saved[$name], 'Process')
    }
}
