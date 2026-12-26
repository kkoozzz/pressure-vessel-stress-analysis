param(
    [string]$PythonExecutable = $env:PV_PYTHON_EXECUTABLE,
    [string]$CalculixExecutable = $env:CCX_EXECUTABLE,
    [string]$OutputDirectory = (Join-Path $PSScriptRoot 'runs')
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\..\..\src\PVSolver\SolverRuntime.ps1"
$runtime = Get-PVSolverRuntime $PythonExecutable $CalculixExecutable
$directory = (New-Item -ItemType Directory -Force -Path $OutputDirectory).FullName
$summary = Join-Path $directory 'dn500_result.json'
& $runtime.Python -X utf8 $runtime.Adapter $runtime.Config --executable $runtime.Ccx --work-directory $directory --job-name dn500 --output $summary
if ($LASTEXITCODE -ne 0) { throw 'CalculiX analysis failed. Review the reported error and ccx.log.' }
