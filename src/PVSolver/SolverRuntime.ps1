# Shared by the DN500 launcher and the standalone Qt verification build.
function Resolve-PVSolverExecutable {
    param([string]$Requested, [string]$Bundled, [string]$CommandName)
    if ([string]::IsNullOrWhiteSpace($Requested)) {
        if (Test-Path -LiteralPath $Bundled -PathType Leaf) { return $Bundled }
        $Requested = $CommandName
    }
    if (Test-Path -LiteralPath $Requested -PathType Leaf) {
        return (Get-Item -LiteralPath $Requested).FullName
    }
    if ($Requested -notmatch '[\\/:*?\[\]]') {
        $app = Get-Command -Name $Requested -CommandType Application -ErrorAction SilentlyContinue |
            Select-Object -First 1
        if ($app) { return $app.Source }
    }
    throw "PV-E004 Cannot find $CommandName executable: $Requested"
}

function Get-PVSolverRuntime {
    param([string]$PythonExecutable, [string]$CalculixExecutable)
    $root = (Get-Item -LiteralPath "$PSScriptRoot\..\..").FullName
    $runtime = Join-Path $root 'dist\PV_UI_V1.2\runtime'
    $python = Resolve-PVSolverExecutable $PythonExecutable "$runtime\Python\python.exe" 'python'
    $ccx = Resolve-PVSolverExecutable $CalculixExecutable "$runtime\CalculiX\ccx.exe" 'ccx'
    & $python -c 'import sys; sys.exit(int(sys.version_info < (3, 10)))'
    if ($LASTEXITCODE -ne 0) { throw 'PV-E004 Python 3.10 or newer is required.' }
    $adapter = Join-Path $root 'src\OperatorsModel\calculix_solver.py'
    $config = Join-Path $root 'tests\CalculiX\dn500_closed_end.json'
    foreach ($file in $adapter, $config) {
        if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { throw "PV-E005 Missing file: $file" }
    }
    return [PSCustomObject]@{ Python = $python; Ccx = $ccx; Adapter = $adapter; Config = $config }
}
