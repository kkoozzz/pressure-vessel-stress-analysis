# CalculiX 求解与结果接口

本目录是 Windows 运行包内的求解适配器副本。仅使用运行包时，从[运行包根目录](../../README.md)启动 `run.bat`，并保留完整的 `runtime` 目录。下面的独立直管算例和源码验证命令需要完整仓库。

成员 4 的交付包含输入卡生成、CalculiX 调用、结果解析、异常处理、节点数据导出和直管理论验证。DN500 真实网格算例已运行通过，详细数据见[数值验证报告](../../../../03_软件测试报告/成员4-求解器验证报告.md)。

## 文件分工

| 文件 | 用途 |
|---|---|
| `calculix_solver.py` | 配置检查、输入卡、进程调用、日志、结果与校核汇总 |
| `calculix_mesh.py` | 检查成员 3 的 INP 网格片段、集合、连接关系与基准边界 |
| `calculix_results.py` | ASCII FRD 数据块、节点张量、圆柱坐标转换、完整 von Mises、DAT 积分点诊断 |
| `pressure_result.py` | 读取并校验 5 号输出的 11 列 `PressureResult` CSV，检查单位、压力关系和逐段状态 |
| `pipe_solver.py` | 独立 Lamé 理论参考 |
| `parameter_settings.py` | JSON 配置读取与辅助检查，保留早期参数编辑示例 |
| `analysis_config.json` | D100、p2 的旧参数测试夹具，模型路径为占位路径 |
| `../PVSolver` | Qt 异步进程组件与 FastCAE 操作器源码 |

Python 需要 3.10 或更高版本，仅使用标准库，已验证随包 Python 3.11.9 与外部 Python 3.14.6。FastCAE 内置 Python 3.7 与本模块隔离，由 Qt 启动外部 Python。正式参数界面由 2 号负责，正式压力由 5 号输出，本模块没有增加产品内压输入界面。

## 直接运行已提交算例

从完整仓库根目录执行下列 Windows PowerShell 命令。脚本先看显式参数和环境变量，再查找随包程序与 PATH。默认使用仓库提供的 Python 和 CalculiX，无须另行安装。程序选取、Qt 构建和排错见[部署说明](../../../../src/PVSolver/README.md)。

```powershell
& ./tests/CalculiX/run_dn500.ps1
```

输入采用[DN500 配置](../../../../tests/CalculiX/dn500_closed_end.json)，运行产物位于被 Git 忽略的 `tests/CalculiX/runs`。每次求解创建新子目录，保留 `.inp/.frd/.dat`、`ccx.log` 与节点 CSV。最新成功摘要为输出目录下的 `dn500_result.json`。`keep_files=False` 仅清理适配器自行创建的临时结果根目录，不删除调用方提供的目录。

```powershell
& ./dist/PV_UI_V1.2/runtime/Python/python.exe "src/OperatorsModel/calculix_solver.py" `
  "tests/CalculiX/dn500_closed_end.json" `
  --executable "./dist/PV_UI_V1.2/runtime/CalculiX/ccx.exe" --work-directory "tests/CalculiX/runs" `
  --output "tests/CalculiX/runs/summary.json"
```

接入流体压力表时，显式传入 CSV 和 JSON 侧车文件。以下示例需要先准备两份输入文件。命令行的 `pressure_result` 接口当前只接受整表相同的净压；组件化的逐段压力通过配置 `load_cases[].pressure_profile` 传入（V2-P0-01，PVUI 已接入），求解器按面心沿主管中心线里程线性插值后逐面写入 `*DLOAD`。

```powershell
& ./dist/PV_UI_V1.2/runtime/Python/python.exe "src/OperatorsModel/calculix_solver.py" `
  "tests/CalculiX/dn500_closed_end.json" `
  --pressure-result "pressure_pipe.csv" `
  --pressure-metadata "pressure_pipe.json" `
  --executable "./dist/PV_UI_V1.2/runtime/CalculiX/ccx.exe"
```

共享配置不保存个人路径。`model_file` 相对于配置文件所在目录解析。网格会转存为相对引用的 ASCII 片段，求解在独立 ASCII 临时目录进行，再回存结果，已验证配置、模型和结果目录均包含中文与空格的情况。Windows 的 TEMP 仍须指向可写的 ASCII 路径。

## 输入与边界条件

配置使用 N-mm-MPa，`internal_pressure_MPa` 表示作用于结构的净压 `p_abs - p_ext`。当前每个任务只接受一个启用工况；未提供 `pressure_profile` 时使用均匀、非负净压。`pressure_result.py` 可以读取 5 号生成的标准 `pressure_<job>.csv` 及同名 JSON 侧车文件。CSV 必须有 11 个字段，结构侧会校验 `p_abs_MPa = p_g_MPa + p_ext_MPa` 和 `dp_MPa = p_abs_MPa - p_ext_MPa`。文件缺失或损坏报告 `PV-E007`，契约或压力关系错误报告 `PV-E005`。逐段压力状态会明确标为 `uniform` 或 `nonuniform`。命令行的 `pressure_result` 遇到非均匀净压仍会报告“逐段压力映射尚未实现，拒绝静默平均”；V2 起 PVUI 通过 `load_cases[].pressure_profile.points[{s_m,p_g_MPa}]` 传递 5 号逐段压力，求解器按面心里程线性插值（直管及直管三通沿 Z，含弯头时按主管的直段与圆弧累计长度），对 `inner_wall` 与端面逐面施加，未提供时使用单一净压。

### 求解压力与校核适用性

- `pressure_profile` 和 `--pressure-result` 互斥，同时提供报 `PV-E005`。两者均未指定时使用配置净压。剖面的净压沿用现有非负截断规则，范围按处理后的输入点统计。
- 输入卡首行注释 `** PV_PRESSURE_MPa <source> <min> <max>` 记录端推力换算前的净压。结果 JSON 的 `applied_pressure.source` 取 `configuration`、`pressure_result` 或 `pressure_profile`，`min_MPa` 和 `max_MPa` 为范围。均匀时 `uniform_MPa` 为该值，包含零压。校核使用作业记录，不修改原配置。
- 非均匀剖面或无记录的历史输入卡（来源 `unknown`）返回 `uniform_MPa=null`。此时 `reference_check` 与 `theory_check` 的 `applicable=false`，不计算均压理论误差。先读适用性，再判断 `passed`。已识别的压力记录数值损坏报 `PV-E007`。

`boundary_mode` 有两种取值。直管 `solid_pipe` 可以使用 `closed_end_reference`。弯头 `elbow` 和三通 `tee` 必须使用 `configured`，不能套用直管闭口端等效力。

- `configured` 逐条读取 `boundary_conditions` 中的 `target_set`、类型与 `ux_mm/uy_mm/uz_mm`。数值表示指定位移，`null` 表示该方向自由。支持 `displacement` 和 `axial_support`，不会根据名称自行猜测方向。未知集合、冲突约束、未指定任何位移分量或不支持的类型会被拒绝。约束能否消除全部刚体运动仍由有限元求解检查。
- 弯头和三通在 `configured` 模式下还必须在工况中提供 `pressure_end_faces`，明确列出截断管口的材料环形端面。这些集合必须同时出现在 `pressure_faces` 中，每个端面还需有对应的 `pressure_end_sections`。`condition` 为 `open` 时不施加端盖推力，为 `closed` 时按该端口的内外径计算向外等效拉力。各端口可使用不同直径，不会沿用主管直径。端面不会再次按普通内壁施压，重叠的受载单元面会被拒绝。
- `closed_end_reference` 用于 Z 轴直管 C3D8 验证算例，要求 `boundary_conditions` 为空。左端面仅约束 Uz，三个轴线交点约束横向刚体运动并保持径向自由。两端环形端面施加向外等效拉力 `p_end = p*ri²/(ro²-ri²)`，通过负的 DLOAD 压力实现。代码检查端面、半径、长度和内壁压力面是否符合基准模型。

例如，一个闭口主管端面和一个开口支管端面可以这样配置。`cap_main`、`cap_branch` 必须对应实际网格中的材料环形端面，调用方应逐一列出模型的全部截断端口，并提供各端口实际尺寸。

```json
{
  "pressure_faces": ["inner_wall", "cap_main", "cap_branch"],
  "pressure_end_faces": ["cap_main", "cap_branch"],
  "pressure_end_sections": {
    "cap_main": {"condition": "closed", "inner_diameter_mm": 488, "outer_diameter_mm": 508},
    "cap_branch": {"condition": "open"}
  }
}
```

闭口端采用 `F = p π Di²/4`，均布在材料环形面积 `π(Do²-Di²)/4` 上。CalculiX 的正压力指向实体内部，因此该等效端面载荷写为负值 `-p Di²/(Do²-Di²)`。此约定适用于省略端盖几何的圆形截断管口。如果模型已经包含真实端盖，其受压表面应按内壁压力建模，不能再叠加该等效端盖推力。当前不自动识别端口是否完整、端面尺寸是否与网格吻合，也不自动推断各端的支承方式。实际弯头和三通仍需与建模及界面模块核对端面集合、端口尺寸和位移约束。

仅支持小变形线弹性静力分析，其他分析模式会明确报错。模型片段只接受 NODE、ELEMENT、NSET、ELSET、SURFACE，自包含且不允许嵌套 INCLUDE。支持读取 C3D8/C3D8R/C3D4/C3D10，Lamé 解析对照覆盖 C3D8 闭口直管。弯头与三通已验证求解和导出，网格无关性对照仅覆盖默认单弯管。

## 结果约定

- 识别 FRD 的坐标块、DISP 与 STRESS 数据块，按组件标签提取，要求最后时刻数据完整且静力步达到 1。
- FRD 应力为节点外推值，DAT 应力为积分点值，两者不混用。von Mises 包含三项剪应力。
- 直管轴为 Z，环向应力由 SXX、SYY、SXY 和节点坐标变换得到。汇总值为最接近中截面的内壁节点环向均值，以及该截面节点的 SZZ 均值，实际取样 z 写入结果。
- 全局最大位移为三分量模长，包含轴向伸长。校核径向位移时使用中截面外壁径向均值，不能互相代替。
- `result_<job>.csv` 包含全部节点坐标、位移、环向应力、全局 SZZ、von Mises、主应力、节点力和六个全局张量分量。`sigma_theta_status` 对环向应力逐行标记为 `available` 或 `not_applicable`。兼容旧消费方时，未定义的 `sigma_theta_MPa` 保留数值 0.0，但该数值只能在状态为 `available` 时解释为应力。前十列对齐接口草案，后续列为扩展列，消费方应按列名读取。
- 非 `solid_pipe` 模型不生成绕全局 Z 的环向应力和径向位移。弯管局部中心线坐标转换未实现，CSV 的 `sigma_z_MPa` 仍表示全局 SZZ。

Lamé 厚壁解作为闭口三维直管的主要数值基准，默认阈值 5%。外径薄壁公式继续单独报告，默认也为 5%。自动薄壁校核只含环向和轴向应力。按外径公式，轴向误差 5.86%，报告另行复算的径向位移误差 5.97%，均超限。Lamé 五项误差均小于 1%。其他边界模式的闭口圆筒比较标记为不适用。

## 依赖和交付边界

CalculiX 下载入口为 [CalculiX 官网](https://www.calculix.de/)，Windows 包见 [Windows 构建站点](https://www.dhondt.de/)。保持程序与发行包运行库在同一目录，依赖版本和实测结果见验证报告。完整仓库的 `dist/PV_UI_V1.2/runtime/CalculiX` 包含可执行文件和运行库。仅检出源码时，需单独配置求解器和 Python。共享配置保持相对路径，构建产物与本机运行目录不随源码提交。

当前已完成 Python 求解链、Qt 进程链实测和 FastCAE 操作器对象编译。操作器注册、状态与结果回传用法见 [PVSolver 接入说明](../../../../src/PVSolver/README.md)。运行包逐面压力与理论校核的复测范围见[专项回归](../../../../03_软件测试报告/成员4-压力映射与理论校核回归-20261225.md)。
