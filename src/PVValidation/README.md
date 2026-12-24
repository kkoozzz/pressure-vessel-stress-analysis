# PVValidation —— 压力管道输入校验与异常处理模块

对应需求：`需求规格` §6（IH-01～IH-15）、FR-12；对应测试：T-010～T-012、T-017（汽蚀告警走 E009）。
负责人：模块负责人（见仓库根 `README.md` 分工表）。
编译验证：MSVC 14.44 + Qt 5.14.2，**单元测试 32 项全通过**。

## 1. 模块构成

| 文件 | 职责 |
|---|---|
| `PVValidationTypes.h/.cpp` | 错误码 `PV-E001~E008`、严重级别、`CheckResult` 聚合、参数规则常量 `Rules` |
| `PVValidator.h/.cpp` | 字段级校验（数字/范围）、几何/材料/内压/网格/弯头校验、求解前置条件 `precheck` |
| `PVLog.h/.cpp` | 统一日志 `logs/pv_YYYYMMDD_HHMMSS.log`，记录错误码 + 输入快照，满足 §6.5 可追溯 |
| `PVSolverGuard.h/.cpp` | 求解器存在性探测、`.inp` 生成/语法失败判定、超时与失败回滚、结果文件校验 |
| `tests/main.cpp` | 32 项断言，覆盖 T-010（非法输入）、T-011（参数缺失）、T-012（求解失败） |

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

## 3. 构建与自测

```powershell
cmake -S . -B D:/PVBuild -G "Visual Studio 17 2022" -A x64 `
  -DCMAKE_PREFIX_PATH=D:/Qt/5.14.2/msvc2017_64
cmake --build D:/PVBuild --config Release --parallel 8
# 运行时需 Qt5Core.dll 在 PATH
env:PATH = "D:Qt5.14.2msvc2017_64bin;env:PATH"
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

- 全角数字（`０．８`）归一化不在本模块内做：由界面入口 `PVCase/PipeWizardDialog.cpp::normalizeNumberText()` 先转半角再交本模块校验（评审 R-004 / 缺陷 B-004，2026-12-24 复核已关闭；自动化用例 T-011b 待补）。
- 超时判定目前依赖调用方的 `timedOut` 标志，进程级监控由 5 号在 `QProcess` 侧实现。
