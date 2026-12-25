# 软件缺陷清单

> 只记录**真实发现**的问题（评审、测试、交叉测试、联调自测），不得编造。修复后填写「修复提交」「回归结果」。
> 当前已登记 16 条：B-001～B-004 来自 V1.0 阶段；B-005～B-008 来自 RV-02 设计评审；B-009 来自 V1.1 界面联调；B-010～B-016 来自 V1.1/V1.2 集成、弯管全流程和打包隔离测试（2026-12-23）。
> 2026-12-24 复核同步：B-004 的全角数字归一化已由 2 号界面入口实现（`src/PVCase/PipeWizardDialog.cpp`，`699694f`），台账关闭（自动化用例 T-011b 待补）。
> 2026-12-24 V2.0 开发线（`develop`）同步：B-009 已关闭——5 号 PVFluid v2.2.0 补齐 seawater/crude_oil 物性（`3abc4bb`，物性库 8 种），2 号 `PVFluidBridge.cpp` 介质映射改表驱动收录 8 种（`6d0ddc5`），PVFluid 测试 77/77 通过；**16 条缺陷全部关闭，修复率 16/16 = 100%**。V1.0 基线时点为 15/16（93.75%，仅 B-009 开放），历史记录保留。

| 缺陷号 | 标题 | 发现来源 | 发现版本 | 严重程度 | 复现步骤 | 根因分析 | 修复提交 | 回归结果 | 状态 |
|---|---|---|---|---|---|---|---|---|---|
| B-001 | 中文源文件导致 MSVC 编译报 C2001/C2059，无法生成库 | 开发自查（第 1 天） | v1.0-dev | 致命 | 1.新建 PVValidation 工程 2.编译含中文字符串的 .cpp | 源文件为 UTF-8 无 BOM，MSVC 默认按 GBK 解析，中文串常量被截断 | `3921309`（CMake 加 `/utf-8`） | 重编译 0 error | 已关闭 |
| B-002 | 测试输出重定向到文件后中文全部乱码，执行记录不可交付 | 测试执行 | v1.0-dev | 一般 | 1.运行 PVValidationTests.exe 2.将 stdout 重定向到 .txt | `QTextStream(stdout)` 未设置编码，按本地 ANSI 输出；另函数名 `emit` 与 Qt 宏冲突导致编译失败 | `3921309`（改用 printLine + `setCodec("UTF-8")`） | 重新生成记录，中文正常 | 已关闭 |
| B-003 | 需求与实现对 `-5` 的判定口径不一致（判为非法字符而非越界） | 自查（需求复核） | v1.0 | 严重 | 对照需求 §6.1 与 `Validator::validateNumber` 的返回值 | 需求写作时把“负数”和“非数字”合并表述，未区分 PV-E001/PV-E002 | `687a0fc`（需求 §6.1 修正口径） | 代码行为不变，用例 T-010 按 E001 断言 | 已关闭 |
| B-004 | 中文输入法全角数字（`０．８`）被判为非法字符，用户正常输入被拒 | 评审 RV-01（R-004） | v1.0 | 一般 | 1.切中文输入法 2.壁厚输入 `０．８` 3.确认 | `PVValidation` 校验前未做全角→半角归一化；2 号工作台界面骨架已自带 `normalizeNumberText()` 归一化，但 V1.0 阶段未核对登记 | `699694f`（2 号界面 `src/PVCase/PipeWizardDialog.cpp::normalizeNumberText`：全角数字 `０-９`、`．`/`。`、`－`、`＋` 统一转半角，全部数值入口先归一化再交 `PVValidation` 校验；5 号 `demo_pressure_solver.py` 同步） | 代码核对：界面 13 个数值入口（D/t/L、弯头、支管、E/ν/[σ]、p_ext、Q 等）均经 `normalizeNumberText`；`src/PVCase/README.md` 交互约束已验证；**自动化用例 T-011b 待补** | 已关闭（用例待补） |
| B-005 | 流体模块输出点压力场 `PressureField`，与接口约定逐段 `PressureResult` 不一致 | 评审 RV-02（R-001） | v1.0-dev | 严重 | 1.查看旧 `fluid_condition/fluid/pressure_field.py` 输出字段 2.与接口规范 §4.3 逐段字段对照 | 规范与 5 号原型并行开发时未约定逐段结构，原型按二维点场输出且无转换层 | `38f2a96`（合入 5 号 PVFluid 整改，`src/PVFluid` 输出逐段 `PressureResult`/CSV） | `PVFluid` Python 测试 69/69 PASS；PVUI 桥接读取 `rows` 成功 | 已关闭 |
| B-006 | 网格尺寸 h 口径冲突：校验按 `0<h≤t/2`，T-002 却用 `h=20mm` | 评审 RV-02（R-002） | v1.0-dev | 严重 | 1.查看 `PVValidation/PVValidator.cpp` 的 `validateMesh` 规则 2.对照 `docs/测试用例-T.md` T-002 | 校验先按壁厚径向尺寸定义 `h`，T-002 按弯头 gmsh 特征尺寸取值，两处口径未统一 | `e84ece0`（接口规范 Q-10 改口径）；`20e2e59`（PVGeometry v0.3 拆分直管径向 h 与 gmsh 特征尺寸）；`1a1eb8e`（合入最新 PVGeometry） | `PVGeometryTests` 152/152 PASS；`PVGeometryFITKMeshTests` 14/14 PASS | 已关闭 |
| B-007 | V-001~V-003 理论基准用薄壁外径公式，与三维解差约 6%，超 ≤5% 判据 | 评审 RV-02（R-003） | v1.0-dev | 严重 | 按 σθ=pD/2t、σz=pD/4t 算薄壁外径参考值，与三维解/Lamé 解比对 | 基准沿用薄壁外径公式，其 σz、ur 与三维解有系统性偏差，未校核判据可达性 | `e84ece0`（接口规范改 Lamé 厚壁解基准）；`296712b`（4 号 FRD 张量解析与封闭端压力基准整改） | PVUI 直管自测参考校核=通过（`max σ_vm=0.33 MPa`，`σ_θ=0.38 MPa`，`max|u|=0.0172 mm`，Q=2000 m³/h、L=50000 mm 退出端工况） | 已关闭 |
| B-008 | 5 号流体代码放在 `fluid_condition/` 非 `src/PVFluid`，远端分支名多一层 `origin/` | 评审 RV-02（R-005） | v1.0-dev | 一般 | 1.查看旧目录 `05_软件开发成果/`（现 `src/`） 2.`git branch -v` 查看分支 | 5 号从个人目录直接提交，未按协作规范的分支命名与 `src/<模块>` 布局 | `38f2a96`（5 号模块归位 `src/PVFluid`，统一接口与测试） | PVFluid 69/69 PASS，PVUI 从 runtime/PVFluid 正常加载 | 已关闭 |
| B-009 | 5 号 PVFluid 液体库与 2 号界面介质表不一致：界面有“海水/原油”，PVFluid 库无对应介质 | V1.1 界面联调（P-02） | v1.1-integration | 一般 | 1.界面介质选“海水”2.触发压力预览，观察数据源标注 | 两模块介质清单各自维护，未对齐（原库仅 water、diesel_0、gasoline_92、glycol_50、heat_transfer_oil、hydraulic_oil_hl46） | `3abc4bb`（PVFluid v2.2.0 补 `seawater.json` / `crude_oil.json`，库内 8 种并含温度插值、10~60 ℃ 范围）；`6d0ddc5`（`PVCase/PVFluidBridge.cpp` 介质映射改表驱动，8 种全部取库值，告警与回退提示删除） | `tests/PVFluid/unit-test-run.txt` 77/77 PASS（含 `test_seawater_and_crude_oil_solve` 与海水 5 ℃/80 ℃ 超温用例）；PVUI 离屏自测 海水/原油 均 exit=0（`tests/V2.0_正确性回归测试记录_20261224.md` §3，d8e5ba6 快照；3abc4bb 替换物性后 PVFluid 77 项全过） | 已关闭 |
| B-010 | PVProject/PVGeometry/PVPostView 同名 `PV::MeshData`/`PressureRow` 发生 ODR 冲突，PVUI 启动崩溃 | V1.1 界面联调（P-01） | v1.1-integration | 致命 | 1.把 PVProject 与 PVGeometry/PVPostView 链接进同一个 PVUI.exe 2.启动程序 | 三个模块都在 `namespace PV` 下定义同名但布局不同的结构，链接器 COMDAT 合并了内联析构函数 | `bb50c8b`（PVProject 全部改名 `namespace PVProj`） | PVUI 启动正常；`PVProjectTests` 61/61 PASS；PVUI `--selftest` exit 0 | 已关闭 |
| B-011 | 弯管粗网格内外壁面误分类，外壁面被标成 `inner_wall`，导致位移/应力出现数量级错误 | V1.2 弯管联调自测 | v1.2 | 严重 | 1.勾选单弯管（D=508、t=10、L=50000、90°、Rb=762、h=100）2.求解并查看 max\|u\|/σ_vm | 按三角面形心到中心线距离 `rr<Rm` 分类；粗网格下外壁大三角形形心因弦高落入 Rm 内（18323 个 inner_wall 面中 87 个实为外壁） | `a4e62b2`（改为三顶点到中心线距离均值判定） | 弯管自测 exit 0；泵扬程 3.9939 MPa 工况修复前 max\|u\|≈26 m、σ≈5000 MPa，修复后 max\|u\|=27.6765 mm、max σ_vm=107.17 MPa；新默认弯管工况 max σ_vm=0.60 MPa | 已关闭 |
| B-012 | C3D4 网格导出 HDF5 时按 8 列写入 4 列数据，7 号导出失败 PV-E011 | 弯管全流程自测导出 | v1.2 | 严重 | 1.用单弯管 C3D4 网格（4 节点/单元）运行全流程 2.执行 7 号 HDF5 导出 | `PVProjectTypes.h::elementWidth()` 对 `nodesPerElement<=8` 固定返回 8，H5Dwrite 越界/失败 | `a4e62b2`（节点数 ≥4 时按实际列宽写入） | `PVProjectTests` 61/61 PASS；弯管自测导出 h5/csv/md 全部成功 | 已关闭 |
| B-013 | 弯管 σ_θ 为空值时 CSV 输出空字段，6 号 PVPostView 读取判为 PV-E007 损坏 | 弯管全流程自测后处理 | v1.2 | 严重 | 1.弯管 configured 工况求解 2.result CSV 中 sigma_theta_MPa 为空 3.6 号读取 | 非直管工况 `sigma_theta_MPa=None`，CSV 写出空字符串，6 号读取器按非法浮点拒绝 | `a4e62b2`（非直管 σ_θ 写 0.0 占位，界面日志/结果标注“弯管不定义直管 σ_θ”） | 弯管自测 6 号读取 2047 节点，max σ_eq=0.60 MPa，无 PV-E007；PVPostViewTests 100/100 PASS | 已关闭 |
| B-014 | 可运行版未附带 gmsh；且中文安装路径下启动 gmsh 崩溃（C++ 异常） | V1.2 可运行版打包隔离验证 | v1.2 | 严重 | 1.在 `dist/PV_UI_V1.2` 中运行弯管自测 2.将可执行包放在含中文的目录（`工程软件过程与质量课程设计`）再次运行 | ① runtime 缺少 gmsh.exe；② `PVModelBent.cpp` 用逐字节转 `wchar_t` 处理 UTF-8 路径，`_wspawnv` 得到乱码 gmsh 路径并触发异常 | `a4e62b2`（随包加入 `runtime/gmsh/gmsh.exe`；路径改用 UTF-8→UTF-16 正确解码） | 在中文目录 + 仅 `dist/PV_UI_V1.2` 与系统 PATH 的隔离环境下，`PVUI.exe --selftest` exit 0（弯管 2047 节点/6066 单元，导出成功） | 已关闭 |
| B-015 | 默认泵扬程工况下修改流量 Q，应力云图完全不变 | V1.2 联调复查（用户反馈） | v1.2 | 严重 | 1.默认参数（泵扬程 H=408 m）2.把 Q 从 200 改到 400 3.重新计算压力并求解 | 泵扬程/高位槽/入口表压模式下入口压力=ρgH 与 Q 无关，结构侧又把入口净压作为均匀内压施加；加弯头只改几何，不会让固定载荷随 Q 变 | `a4e62b2`（默认改“出口接外部环境”+Q=2000），`dc205f8`（默认 Q=3000 且默认 90° 单弯管） | 弯管 L=50000 工况 Q=2000→3000：max σ_vm 0.40→0.90 MPa、max\|u\| 0.1045→0.2329 mm；新默认 L=5000、Q=3000：max σ_vm=0.60 MPa、max\|u\|=0.0061 mm，退出端压力 0.022086 MPa | 已关闭（默认演示口径）；逐段压力梯度映射列为后续改进 |
| B-016 | “出口接外部环境”工况顶部误报“存在告警”（PV-E010） | V1.2 默认工况回归（用户截图反馈） | v1.2 | 一般 | 1.压力来源选“出口接外部环境”2.计算压力，查看顶部横幅/报告告警清单 | 5 号契约把 `dp ≤ 0` 都记为外压告警，而出口通环境时出口表压=0 是正常开口边界 | `1f49b75`（PVUI 桥接层仅在来源为出口通环境且被标记节点全部位于出口端 x=总长、dp=0 时豁免该边界告警；上游负压仍报 PV-E010） | PVUI 直管自测 exit 0，顶部绿色“计算完成”，导出报告“告警清单：无”；PVFluid 69/69（含原 PV-E010 契约测试）仍通过 | 已关闭 |

## 统计口径（供质量改进报告使用）

| 指标 | V1.0（B-001～B-004） | V1.0 基线时点（B-001～B-016） | V2.0 开发线（12-24 同步） |
|---|---|---|---|
| 发现缺陷总数 | 4 | 16 | 16 |
| 已修复/已关闭 | 3 | 15 | 16 |
| 未解决（开放） | 1（B-004） | 1（B-009，一般） | 0 |
| 缺陷修复率 = 已修复/已发现 | 75% | 93.75% | **100%** |
| 致命/严重缺陷遗留 | 0 | 0 | 0 |

> V1.0 数据取自 V1.0 阶段冻结记录；V1.0 基线时点数据按 2026-12-23 分支 `feature/fastcae-integration`（`dc205f8`）实测回填，2026-12-24 复核并同步：内容已并入 V1.0 交付基线 `release/v1.0`（`0fde856`），B-004 已关闭、B-009 当时开放，修复率 93.75%。2026-12-24 V2.0 开发线（`develop`）补齐海水/原油物性并改桥接表驱动后 B-009 关闭，16/16 = 100% 达到质量计划 QG-4"≥95%"目标（见 [软件质量改进报告 §10](../04_软件质量改进报告/软件质量改进报告-V1.0至V2.0.md)）。