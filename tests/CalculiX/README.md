# 成员 4 求解器测试与复现

## 已执行范围

压力修复后在 `dc6ea33` 上执行 **125 项，全部通过，0 项跳过**，其中 10 项实际调用 CalculiX 2.22。新增 [4 项受压面与里程测试](test_pressure_faces.py)和 [6 项压力来源与校核测试](test_pressure_result.py)，后者包括 REAL08～10。见[专项回归](../../03_软件测试报告/成员4-压力映射与理论校核回归-20261225.md)、[逐项清单](evidence/pressure-mapping-results.json)和[实测摘要](evidence/pressure-mapping-summary.json)。以下为前一阶段归档。

V1.0 交付基线含 107 项 Python 测试，其中 6 项调用真实 CalculiX。V2.0 结果字段扩展阶段共 115 项通过，含 7 项真实调用，0 项跳过。完整逐项输出见 [python-tests.txt](evidence/python-tests.txt)，机器可读结果见 [test-results.json](evidence/test-results.json)。Qt 另有 5 个功能用例，QtTest 总数含初始化与清理为 7，见 [Qt 记录](evidence/qt-tests.txt)。

原始的 [32 项测试记录](unit-test-run.txt)作为早期版本证据保留，其测试范围与当前版本不同。

上述总数包含 9 项 PressureResult 接口契约测试，夹具位于 contract/。夹具是合成数据，仅验证标准压力 CSV 的表头、字段关系、逐段编号、位置单调性和错误输入拒绝，不代表 5 号真实流体计算，也不替代流体到 CalculiX 的真实联调。

总数还包含 9 项结构侧读取测试，覆盖 11 字段、单位和压力关系校验、`PV-E005` 输入错误、`PV-E007` 缺失结果，以及均匀和非均匀压力状态。`--pressure-result` 入口拒绝非均匀压力，不会对各段压力静默平均。界面的 `pressure_profile` 逐段映射属于另一条输入路径。

弯头和三通相关输入回归为 `INP17`～`INP26` 共 10 项，检查参考模式拒绝、显式端面、异径闭口端推力及开口端处理等规则。它们使用合成端面集合，不代表真实三通网格。`REAL06` 使用真实直管网格比较配置模式与原参考模式的计算结果，验证等效端推力的符号和面积换算。`REAL07` 使用真实 C3D10 弯头网格，验证范围见文末。合成端面集合测试不覆盖真实三通整机验收。

## Windows 启动与 Qt 验证

从完整仓库根目录执行。首条命令使用随包 Python 3.11.9 和 CalculiX 2.22，已有的显式参数和环境变量优先。第二条命令独立检查启动行为，将输出写入被忽略的 `runs` 子目录，并恢复原工作目录和运行时变量。

~~~powershell
& ./tests/CalculiX/run_dn500.ps1
& ./tests/CalculiX/test_launcher.ps1
~~~

在 `7507890` 上，Windows PowerShell 5.1 和 PowerShell 7.7 均通过 3 项启动检查，覆盖随包运行与相对输出、错误路径 PV-E004、显式参数覆盖及绝对输出。另用[Qt 验证脚本](../../src/PVSolver/verify.ps1)分别构建 Qt 测试和带 FITK 操作器对象的测试，两次均为 7 项通过、0 项跳过。详细步骤见[部署说明](../../src/PVSolver/README.md)，实测数据见[日志摘录](evidence/deployment-checks.txt)。PowerShell、Qt 与 Python 分别统计。

## Python 回归与历史对照

下列命令使用 PATH 中的 Python 3.10+。未设置 `CCX_EXECUTABLE` 时真实求解用例会显示 SKIP。完整复跑请使用以下两行命令。

```powershell
$env:CCX_EXECUTABLE = (Resolve-Path 'dist/PV_UI_V1.2/runtime/CalculiX/ccx.exe').Path
python -m unittest discover -s "tests/CalculiX" -p "test_*.py" -v
```

需要更新归档时，`python tests/CalculiX/run_tests.py` 会改写 `evidence/python-tests.txt` 和 `evidence/test-results.json`。日常复算建议保留原始证据，继续在同一窗口执行以下命令。

~~~powershell
python tests/CalculiX/run_benchmark.py --evidence tests/CalculiX/runs/current
python tests/CalculiX/run_benchmark.py --baseline --evidence tests/CalculiX/runs/baseline
~~~

从 `7507890` 起，对照卡 `before.inp` 引用同一输出目录的 `baseline_mesh.inp`，可将两者一起复制。`--baseline` 需要完整 Git 历史，读取提交 `67fe49d` 的旧适配器。为复现旧数值错误，只对旧版输入路径采用 ASCII 临时副本，保留旧约束与旧解析代码。完整依赖部署见[模块说明](../../src/OperatorsModel/README.md)。

## 复现 3.9945 MPa 结构算例

在仓库根目录运行。沿用同一 DN500 网格、材料和闭口端约束，单独指定均匀净压，输出保存在 runs 下。

~~~powershell
python "tests/CalculiX/run_benchmark.py" --pressure 3.9945 --evidence "tests/CalculiX/runs/p39945"
~~~

[3.9945 MPa 归档](evidence/p39945)与 [4 MPa 归档](evidence)采用相同的文件名。核对输入卡中的 P6、端面负压、日志中的 Job finished 和 after.json 中的 section 即可复查两个工况。前者独立启动 ccx，压力取自团队基准，未运行流体模块。自定义压力须指定独立输出目录，避免覆盖原始 4 MPa 记录。两组早期归档使用 CalculiX 2.24。V2.0 复算使用运行包中的 CalculiX 2.22，两个工况的 Lamé 四项指标均与早期归档一致。

## 数据分类

| 路径 | 含义 |
|---|---|
| `dn500_closed_end.json` | 可移植算例输入 |
| `evidence/before.json` | 旧代码的真实运行摘要，以及用新解析器读取旧 FRD 的独立结果 |
| `evidence/baseline.frd/.dat` | 旧边界条件的真实原始输出 |
| `evidence/dn500-v2-summary.json` | `1c53ed2` 上 4 MPa 复算的节点表头、主应力、RF、利用率及理论校核摘要，已移除本机路径 |
| `evidence/after.json` | 修复后结果、薄壁比较、Lamé 比较和实际取值位置 |
| `evidence/dn500.frd/.dat/.sta` | 修复后原始输出，可供 6、7 号独立解析 |
| `evidence/result_dn500.csv` | 全部 2112 节点结果及六分量张量 |
| `evidence/after.inp`、`dn500_mesh.inp` | 计算输入与相对引用网格 |
| `evidence/before.inp` | 旧输入卡，绝对 INCLUDE 路径已改成仓库相对路径，数值卡片未改 |
| `runs/` | 日常运行产物，Git 忽略 |

真实模型由 3 号贡献。人工构造 FRD 仅用于解析器单元测试，进程桩仅用于故障注入，均与真实 `evidence` 文件分开。`test_REAL05` 对生成卡片注入非数字材料值后实际启动 CalculiX，验证失败与日志保留。

## 验收文档

- [求解器验证报告与关键用例表](../../03_软件测试报告/成员4-求解器验证报告.md)
- [直管联调阶段 78 项执行结果](../../03_软件测试报告/成员4-自动化测试执行表.md)
- [质量改进记录](../../04_软件质量改进报告/成员4-求解器质量改进记录.md)
- [Qt/FastCAE 编译与接口说明](../../src/PVSolver/README.md)

本目录记录成员 4 的模块测试，不代替团队正式技术评审、整套软件验收或组间交叉测试。

## C3D10 弯头真实求解回归

`test_c3d10_elbow.py` 从仓库中的 `models/pipe_bend_D100_t5_90deg_h20.msh` 生成 CalculiX C3D10 片段，检查 6609 节点、3273 单元及压力边界面映射。设置 `CCX_EXECUTABLE` 后还会实际求解一次 20 mm 特征尺寸的弯头网格，并检查静力步完成与求解日志无 `nonpositive jacobian`。记录与当前网格无关性验收的范围说明见[成员 4 C3D10 与网格回归补充](../../docs/test/成员4-C3D10与网格回归补充-20261225.md)。

弯头真实求解还断言节点 CSV 的 `sigma_theta_status=not_applicable`，防止将兼容字段中的 0.0 解释为实际环向应力。直管真实求解断言状态为 `available`。
