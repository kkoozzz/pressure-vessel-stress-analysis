param(
    [string]$PythonExecutable = "python",
    [string]$CalculixExecutable = $env:CCX_EXECUTABLE,
    [string]$OutputDirectory = (Join-Path $PSScriptRoot "runs")
)
$ErrorActionPreference = "Stop"
if ([string]::IsNullOrWhiteSpace($CalculixExecutable)) { $CalculixExecutable = "ccx" }
$script = Join-Path $PSScriptRoot "..\..\SourceCode\OperatorsModel\calculix_solver.py"
$config = Join-Path $PSScriptRoot "dn500_closed_end.json"
New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
& $PythonExecutable $script $config --executable $CalculixExecutable --work-directory $OutputDirectory --job-name dn500 --output (Join-Path $OutputDirectory "dn500_result.json")
if ($LASTEXITCODE -ne 0) { throw "CalculiX analysis failed. Review the reported error and ccx.log." }
