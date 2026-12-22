# PVSolver Qt 与 FastCAE 接入

该目录包含 `CalculiXProcess` 异步组件和 `OperatorCalculiXSolve` 操作器。Qt 组件已真实调用 Python → CalculiX → FRD 解析并取得 DN500 结果。操作器已使用本机 FastCAE APPFlow 的真实头文件完成对象编译，整套 FastCAE 主程序尚未链接运行。

## Qt 调用

`PV::SolverOptions` 由宿主设置 Python、脚本、CalculiX、配置文件、结果目录和超时。路径通过本机设置传入，共享项目不保存这些安装路径。外部 Python 需要 3.10 或以上，宿主的 Python 3.7 不参与执行。

```cpp
auto solver = new PV::CalculiXProcess(mainWindow);
PV::SolverOptions options;
options.pythonExecutable = localSettings.pythonExecutable;
options.adapterScript = localSettings.adapterScript;
options.calculixExecutable = localSettings.calculixExecutable;
options.configFile = generatedConfigFile;
options.workDirectory = projectResultDirectory;
QObject::connect(solver, &PV::CalculiXProcess::finished, receiver,
                 [receiver](const QJsonObject &result) { /* deliver result */ });
QObject::connect(solver, &PV::CalculiXProcess::failed, receiver,
                 [receiver](const QString &code, const QString &message) { /* show error */ });
solver->start(options);
```

示例中的 `localSettings`、`receiver`、`generatedConfigFile` 和 `projectResultDirectory` 由宿主提供。`start()` 的 true 表示已发起，计算结束通过 `finished` 或 `failed` 回传。计算成功与理论校核成功分别判断，主要校核字段为 `reference_check`，薄壁比较位于 `theory_check`。

界面线程不等待求解完成。重复启动会返回 false，当前任务保持运行。默认超时 1800 秒，Python 超时后终止 ccx，Qt 另加 15 秒监视进程。取消或宿主退出时，Windows Job Object 终止 Python 与其子进程，已用实际子进程测试验证。当前进程终止保障验收范围为 Windows。

## FastCAE 操作器

操作器继承真实 `Core::FITKActionOperator`，通过 `actionCalculiXSolve` 注册，保留 FastCAE 原来的 CFD `actionRun`。用 `setArgs()` 设置以下键，再调用 `actionTriggered()` 或 `execProfession()`。

| 参数 | 类型 | 必填 |
|---|---|---|
| `pythonExecutable` | QString | 是 |
| `adapterScript` | QString | 是 |
| `calculixExecutable` | QString | 是 |
| `configFile` | QString | 是 |
| `workDirectory` | QString | 是 |
| `jobName` | QString | 否，默认 pipe_pressure |
| `timeoutSeconds` | int | 否，默认 1800 |

结果写入操作器参数 `result` 并通过 `operatorAbstractSig2` 回传。错误写入 `errorCode/errorMessage` 并回传同名 JSON 字段。缺少必要参数时启动返回 false，宿主应先检查参数。操作器没有创建参数面板或结果云图，供 2、6、7 号接入现有界面与工程数据。

将 PVSolver 加入宿主构建，并把 `OperatorCalculiXSolve.cpp/.h` 加入 OperatorsModel 的 source 列表，链接 PVSolver 和 FITKCore。操作器对象应直接编译进入目标，防止静态库的未引用注册对象被链接器丢弃。宿主 UI 的 QAction 对象名应为 `actionCalculiXSolve`，并使用 FastCAE 既有事件分发机制。

本机仓库中的 Qt 为 MinGW 7.3.0 构建，已完成 Qt 组件链接和运行。团队主程序采用 MSVC 时，须用匹配的 MSVC Qt 重建源码，不能直接链接本机 MinGW 静态库。

## 构建和验证

依赖 CMake ≥3.16、Qt 5.14 的 Core/Test 和匹配的 C++14 编译器。可通过 CMake 配置 `PV_FASTCAE_SOURCE_DIR`，指向包含 `FITK_Kernel` 的 FastCAE 应用源码根目录。`PVSolverFITK` 是对象编译检查目标，完整链接需要宿主 FITKCore。

```powershell
& "05_软件开发成果/SourceCode/PVSolver/verify.ps1" `
  -QtRoot $env:PV_QT_ROOT -CompilerBin $env:PV_COMPILER_BIN `
  -FastCAESourceDirectory $env:PV_FASTCAE_SOURCE `
  -PythonExecutable python -CalculixExecutable ccx
```

上述环境变量由本机填写。脚本把本模块复制到新建的 ASCII TEMP 目录，避开旧版 MinGW/MOC 的中文源码路径限制，保留构建与测试记录，不更改 FastCAE 源码。缺少真实求解环境变量时，QtTest 会将相关用例明确标为跳过，不能据此声称集成已通过。

错误按 PV-E004 求解器不可用、PV-E005 输入错误、PV-E006 求解失败或超时、PV-E007 结果缺失或损坏回传。本模块未链接团队 PVValidation 库，错误码按接口约定实现，后续统一文案需集成验证。
