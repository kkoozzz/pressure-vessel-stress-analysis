# Smoke test for a complete Windows checkout. Does not require Qt development tools.
$ErrorActionPreference = 'Stop'
$root = (Get-Item -LiteralPath "$PSScriptRoot\..\..").FullName
$python = Join-Path $root 'dist\PV_UI_V1.2\runtime\Python\python.exe'
$ccx = Join-Path $root 'dist\PV_UI_V1.2\runtime\CalculiX\ccx.exe'
$run = Join-Path $PSScriptRoot 'run_dn500.ps1'
$work = Join-Path $PSScriptRoot ('runs\launcher_' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work | Out-Null
$oldPython = $env:PV_PYTHON_EXECUTABLE
$oldCcx = $env:CCX_EXECUTABLE

function Test-PVDn500Result([string]$Directory) {
    $file = Join-Path $Directory 'dn500_result.json'
    $r = Get-Content -LiteralPath $file -Raw -Encoding UTF8 | ConvertFrom-Json
    if (-not $r.reference_check.passed -or $r.applied_pressure.uniform_MPa -ne 4 -or
        [math]::Abs($r.max_displacement_mm - 0.291110) -gt 0.00001 -or
        [math]::Abs($r.max_von_mises_stress_MPa - 89.014243) -gt 0.001 -or
        -not (Test-Path -LiteralPath $r.frd_file -PathType Leaf) -or
        @(Import-Csv -LiteralPath $r.nodal_file).Count -ne 2112) {
        throw "Unexpected DN500 result: $file"
    }
}

Push-Location -LiteralPath $work
try {
    $env:PV_PYTHON_EXECUTABLE = $null
    $env:CCX_EXECUTABLE = $null
    & $run -OutputDirectory 'package result' | Out-Null
    Test-PVDn500Result 'package result'
    'PASS bundled runtime, relative output, DN500 reference and 2112 nodes'

    $env:PV_PYTHON_EXECUTABLE = $python
    $env:CCX_EXECUTABLE = Join-Path $work 'missing-ccx.exe'
    try {
        & $run -OutputDirectory 'invalid' | Out-Null
        throw 'Expected a missing solver error.'
    }
    catch {
        if ($_.Exception.Message -notmatch '^PV-E004') { throw }
    }
    'PASS invalid override reports PV-E004 without fallback'

    $target = Join-Path $work 'explicit result'
    & $run -CalculixExecutable $ccx -OutputDirectory $target | Out-Null
    Test-PVDn500Result $target
    'PASS explicit solver overrides environment, absolute output'
}
finally {
    Pop-Location
    [Environment]::SetEnvironmentVariable('PV_PYTHON_EXECUTABLE', $oldPython, 'Process')
    [Environment]::SetEnvironmentVariable('CCX_EXECUTABLE', $oldCcx, 'Process')
}
