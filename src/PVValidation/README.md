# PVValidation —— 压力管道输入校验与异常处理模块

对应需求：`需求规格` §6（IH-01～IH-15）、FR-12、FR-14；对应测试：T-010～T-012、T-017（汽蚀告警走 E009）、T-011b。
负责人：1 号（分工：项目规划、需求分析与校验模块）。
编译验证：VS2026 / MSVC 14.52 + Qt 5.14.2，**单元测试 59 项全通过**（2026-12-25；日志 `tests/PVValidation/unit-test-run.txt`）。

## 1. 模块构成

| 文件 | 职责 |
|---|---|
| `PVValidationTypes.h/.cpp` | 错误码 `PV-E001~E010`、严重级别、`CheckResult` 聚合、参数规则常量 `Rules`、全角归一化 `normalizeNumberText` |
| `PVValidator.h/.cpp` | 字段级校验（数字/范围）、几何/材料/内压/网格/弯头校验、流体（温度/粗糙度/高差/流量/p_ext）、弯头（数量/角度/R_b/间距）与支管参数校验、PV-E009/PV-E010 告警、求解前置条件 `precheck` |
| `PVLog.h/.cpp` | 统一日志 `logs/pv_YYYYMMDD_HHMMSS.log`，记录错误码 + 输入快照，满足 §6.5 可追溯 |
| `PVSolverGuard.h/.cpp` | 求解器存在性探测、`.inp` 生成/语法失败判定、超时与失败回滚、结果文件校验 |
| `tests/main.cpp` | 59 项断言，覆盖 T-010（非法输入）、T-011（参数缺失）、T-011b（全角归一化）、T-012（求解失败）、流体输入、多弯头/支管参数、PV-E009/PV-E010 |

## 2. 校验规则（与需求一一对应）

| 规则 | 实现 | 错误码 | 阻断 |
|---|---|---|---|
| 外径 60~2000 mm | `validateGeometry` | PV-E001 | 是 |
| 壁厚 1~50 mm | `validateGeometry` | PV-E001 | 是 |
| 壁厚 > D/20（薄壁假设） | `validateGeometry` | PV-E001 | 否（告警） |
| 内压 (0, 40] MPa | `validatePressure` | PV-E001 | 是 |
| E ∈ (0, 1e6]；0 < ν < 0.5 | `validateMaterial` | PV-E001 | 是 |
| 网格 h ≤ t/2 且径向 ≥ 2 层 | `validateMesh` | PV-E001 | 是 |
| 弯头 R_b < 1.0D | `validateElbow` | PV-E008 | 是 |
| 弯头 1.0D ≤ R_b < 1.5D | `validateElbow` | PV-E008 | 否（告警） |
| 非法字符 / 空值 / `1e` | `validateNumber` | PV-E002 | 是 |
| 材料/网格/工况/求解器缺失 | `precheck` | PV-E003 / E004 | 是 |
| `.inp` 生成或语法检查失败 | `SolverGuard::afterStarter` | PV-E005 | 是 |
| ccx 非 0 退出或超时 | `SolverGuard::afterEngine` | PV-E006 | 是（触发回滚） |
| 结果缺失/损坏 | `SolverGuard::validateResult` | PV-E007 | 是 |
| 全角数字/符号归一化（`１０．５`→`10.5`、`－`/`＋`/全角空格） | `normalizeNumberText`（`validateNumber` 内置调用） | — | — |
| 介质温度超出物性表范围（水/海水/原油 10~60 ℃，由调用方给上下限） | `validateFluid` | PV-E001 | 是 |
| 绝对粗糙度 ε ∈ [0, 20] mm；高差 Δz ∈ [-1000, 1000] m | `validateFluid` | PV-E001 | 是 |
| 体积流量 Q ∈ (0, 1e6] m³/h；外部环境压力 p_ext ∈ [0, 10000] kPa | `validateFluid` | PV-E001 | 是 |
| 弯头数量 1~3、角度 45°/90°、曲率半径、多弯头间距 | `validateBend` | PV-E001 / E008 | 是 |
| 支管外径 ≤ 主管外径、t_b < D_b/2、长度 >0、位置避开端面与管长 | `validateBranch` | PV-E001 | 是 |
| 汽蚀：p_abs,min < p_v + 30 kPa | `warnings` | PV-E009 | 否（告警） |
| 外压/负净压段 | `warnings` | PV-E010 | 否（告警） |

## 3. 构建与自测

```powershell
cmake -S . -B D:/PVBuild -G "Visual Studio 18 2026" -A x64 `
  -DCMAKE_PREFIX_PATH=D:/Qt/5.14.2/msvc2017_64
cmake --build D:/PVBuild --config Release --parallel 8
# 运行时需 Qt5Core.dll 在 PATH
$env:PATH = "D:\Qt\5.14.2\msvc2017_64\bin;$env:PATH"
D:\PVBuild\Release\PVValidationTests.exe
```

> 注意：源码为 UTF-8 无 BOM，MSVC 必须加 `/utf-8`（已在 CMakeLists 中配置），否则中文字符串常量报 C2001。

## 4. 集成到 FastCAE 基座的三个挂接点

1. **参数面板**（对应 2 号模块，`GUIDialog/`）：
   输入框 `editingFinished` 时调用 `validator.validateNumber(...)`，`hasBlocker()` 为真则标红 + `setToolTip(issue.message)`，并阻止"确定"按钮。
2. **求解入口**（对应 4 号模块，`OperatorsModel/OperatorCalculiXSolve::exec`）：
   先调 `Validator::precheck(hasMaterial, hasMesh, hasLoad, hasSolverPath)`，不通过直接返回并弹提示；
   再 `SolverGuard::beforeLaunch(solverExe)`。
3. **求解回包**：`ccx -i` 退出后 `afterEngine(rc, timedOut)`（CalculiX 单进程，无 starter/engine 两段）；
   读取结果前 `validateResult(exists, parseOk)`（校验 `.frd` 可解析）。回滚动作通过 `setRollback()` 注入（关闭结果视图、清理 `temp/`、恢复工程状态）。

所有提示统一走 `CheckResult::summary()`，格式为 `[PV-E00x] 原因 + 建议`，满足 NF-05。

## 5. 已知限制

- 全角归一化采用双层保证：界面入口 `PVCase/PipeWizardDialog.cpp::normalizeNumberText()` 先转半角，`PVValidation` 的 `validateNumber` 也内置同规则归一化；T-011b 已由单元测试覆盖（`１０` 通过、`０．８` 归一化后按 PV-E001 拦截而非 PV-E002）。
- 流体/弯头/支管规则的模块级断言已补齐；PVUI 界面层仍有 2 号实现的同规则入口校验与告警提示，T-011/T-012 的界面级异常交互走查仍为"部分通过"（见测试报告）。
- 超时判定目前依赖调用方的 `timedOut` 标志，进程级监控由 5 号在 `QProcess` 侧实现。
