# PVSolver 求解进程与部署验证

成员 4 维护 Qt 异步进程、FastCAE 操作器、Python 适配器和 DN500 验证入口。以下命令从仓库根目录执行。两个 PowerShell 脚本均按脚本位置定位仓库，在其他目录也可用脚本完整路径调用。

## 选择运行方式

| 目标 | 入口 | 需要准备 |
|---|---|---|
| 启动已打包的界面 | [run.bat](../../dist/PV_UI_V1.2/run.bat) | 完整 Windows 运行包，保留 runtime 目录 |
| 复算 4 MPa 闭口直管 | [run_dn500.ps1](../../tests/CalculiX/run_dn500.ps1) | 完整仓库、Windows PowerShell 5.1 或 PowerShell 7 |
| 编译并测试 Qt 求解进程 | [verify.ps1](verify.ps1) | 上述算例、CMake 3.16+、Qt 5.14 的 Core 和 Test、匹配的 MinGW |
| 加编 FastCAE 操作器对象 | 同一脚本，增加 `-FastCAESourceDirectory` | 含 `FITK_Kernel/FITKCore` 的 FastCAE 应用源码根目录 |

### 运行 DN500

~~~powershell
& .\tests\CalculiX\run_dn500.ps1
$result = Get-Content -Raw -Encoding UTF8 .\tests\CalculiX\runs\dn500_result.json | ConvertFrom-Json
$result.reference_check
$result.nodal_file
~~~

该算例使用[配置](../../tests/CalculiX/dn500_closed_end.json)和[网格](../../models/CalculiX/pipe_dn500_508x10_L3000.inp)。预计最大合位移约 0.291110 mm，最大等效应力约 89.014243 MPa，2112 个节点。验收看 Lamé 主校核 `reference_check.passed`。外径薄壁辅助检查的轴向误差约 5.86%，所以 `theory_check.passed` 为 false。两种公式和取值范围见[适配器说明](../OperatorsModel/README.md)。

`-OutputDirectory` 接受绝对路径或相对当前工作目录的路径，默认在 `tests/CalculiX/runs`。每次成功写入该目录的 `dn500_result.json`，各次原始输入卡、FRD、DAT、日志与节点 CSV 存在独立子目录。请先确认命令成功，再查看最新摘要。

### 选择 Python 和 CalculiX

两个脚本共用 [SolverRuntime.ps1](SolverRuntime.ps1)。按下表从左向右分别查找两个程序。

| 参数 | 进程环境变量 | 仓库随包程序 | PATH 命令 |
|---|---|---|---|
| `-PythonExecutable` | `PV_PYTHON_EXECUTABLE` | `dist/PV_UI_V1.2/runtime/Python/python.exe` | `python` |
| `-CalculixExecutable` | `CCX_EXECUTABLE` | `dist/PV_UI_V1.2/runtime/CalculiX/ccx.exe` | `ccx` |

指定的非空参数或环境变量无效时直接报错，防止误用其他版本。完整运行包已有 Python 3.11.9 和 CalculiX 2.22。自行配置时使用 Python 3.10+，保留 ccx 发行包的配套 DLL。脚本使用 `src/OperatorsModel` 下的源码及同目录依赖，界面默认使用运行包内的副本。

### 构建与验证 Qt

选取同一套 Qt 和编译器，实测 Qt 5.14.2、MinGW GCC 7.3.0 x64、CMake 4.3.1。下列命令会提示输入本机目录，无须改仓库文件。

~~~powershell
$qt = Read-Host 'Qt root containing bin and lib/cmake/Qt5'
$compiler = Read-Host 'MinGW bin containing g++.exe and mingw32-make.exe'
& .\src\PVSolver\verify.ps1 -QtRoot $qt -CompilerBin $compiler
~~~

如需检查 FITK 头文件和操作器注册代码，在同一窗口继续执行。

~~~powershell
$fastcae = Read-Host 'Application root containing FITK_Kernel'
& .\src\PVSolver\verify.ps1 -QtRoot $qt -CompilerBin $compiler -FastCAESourceDirectory $fastcae
~~~

脚本复制本模块到独立的 ASCII 临时目录，按启动时打印的路径查找 `build.txt` 和 `qt-tests.txt`。测试进程使用仓库内的适配器和真实算例。退出后恢复 PATH、Python、ccx、适配器和算例环境变量。FastCAE 源码保持原样。

检查输出中是否出现 `PASS ... ProcessTests::realSolver()`，并确认没有失败或跳过。5 项功能测试覆盖无效参数、真实求解、缺少执行文件、损坏 JSON 和取消进程树。QtTest 加初始化与清理共 7 项。提供 FastCAE 源码时还应出现 `Built target PVSolverFITK`。该目标检查对象编译，完整应用的链接和界面联调另行验证。

## 故障定位

| 现象 | 先检查 |
|---|---|
| PV-E004 | 检查显式路径和上述两个环境变量，确认 Python 版本、ccx 与 DLL |
| PV-E005 | 检查配置、网格和适配器路径。若仅界面失败，检查启动它的进程是否设置了失效的 `PV_ADAPTER_SCRIPT` |
| PV-E006 | 查看工作目录的进程日志和作业目录的 `ccx.log`，检查求解失败、取消或超时 |
| PV-E007 | 核对当前作业的 JSON、FRD 和节点 CSV，排查缺失或损坏 |
| CMake、moc 或临时目录报错 | 核对编译器与 Qt 架构，确保系统临时目录可写且路径仅含 ASCII 字符 |

## 开发接口

[CalculiXProcess](CalculiXProcess.h) 接受 `PV::SolverOptions`，由 `start()` 异步启动，`cancel()` 请求取消，结果和错误分别通过 `finished`、`failed` 信号返回。[OperatorCalculiXSolve](OperatorCalculiXSolve.cpp) 注册为 `actionCalculiXSolve`，必填参数为 `pythonExecutable`、`adapterScript`、`calculixExecutable`、`configFile`、`workDirectory`，可选 `jobName` 和 `timeoutSeconds`。成功回传 `result`，失败回传 `errorCode` 和 `errorMessage`。

[脚本及模块回归说明](../../tests/CalculiX/README.md) · [部署验证日志摘录](../../tests/CalculiX/evidence/deployment-checks.txt)
