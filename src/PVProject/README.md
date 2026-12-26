# PVProject —— 工程数据管理与报告导出模块

对应需求：FR-10（工程文件存取）、FR-11（校核报告）、FR-13/FR-14（压力结果存储）；对应接口规范：`01_软件需求与设计说明书/接口规范.md` v1.0 §4.3、§5.1~§5.3、§6、§7（PV-E011/E012）。
负责人：7 号（功能集成与数据管理）。
编译验证：MSVC 14.29（19.29.30159）+ Qt 5.14.2 Core + HDF5 1.14（FastCAE 环境 `D:/FastCAETools/Win64/hdf5`），**单元测试 61 项全通过**。

## 1. 模块构成

设计**参考 FastCAE `FITK_Interface/FITKInterfaceIOHDF5` 的 HDF5 Adaptor 模式**：基类统一处理 `unit`/`version` 属性与属性/数据集读写辅助，每个数据组一个 Adaptor，`PVProjectIO` 统一调度；但不依赖 FITK 数据对象与 Qt5.14/VTK/OCC 运行库，保持为纯 Qt Core 静态库，可被 PVUI 直接链接，也可在后续集成时挂到 FastCAE 壳的 operator 里。

| 文件 | 职责 |
|---|---|
| `PVProjectTypes.h/.cpp` | 六组数据结构（`GeometryData/MeshData/MaterialData/FluidCaseData/PressureData/ResultData/ProjectData`）与 `ProjectIoResult`（PV-E011/E012） |
| `PVHDF5AdaptorBase.h/.cpp` | 仿 `FITKAbstractHDF5Adaptor`：公共属性 `unit`/`version`、字符串/数值/布尔属性与 1D/2D 数据集辅助、HDF5 错误栈静默器 `PVH5ErrorSilencer` |
| `PVGeometryAdaptor` | `/geometry`：attrs `D_mm/t_mm/L_mm`，数据集 `segments[N,4]`、`fittings[N,3]` + attr `fitting_types`（`'|'` 分隔） |
| `PVMeshAdaptor` | `/mesh`：attrs `h_mm/radial_layers/element_type/nodes_per_element`，数据集 `nodes/node_ids/elements/element_ids/inner_faces/end_faces` |
| `PVMaterialAdaptor` | `/material/<材料名>`：attrs `name/E_MPa/nu/density_t_mm3/allowable_MPa/allowable_source` |
| `PVFluidCaseAdaptor` | `/fluidcase`：21 个属性（字段同规范 §5.1，属性名带单位后缀） |
| `PVPressureAdaptor` | `/pressure`：与 `pressure_<job>.csv` 一一对应的 11 列数据集 + 3 个属性；可选逐段告警标志 |
| `PVResultAdaptor` | `/result`：结果摘要属性 + `step0/{displacement,sigma_eq,sigma_theta,sigma_z}` + 可选 `step0/linearization/<path_id>/*` |
| `PVProjectIO.h/.cpp` | `save()`：建六组 → 各组 Adaptor → 临时文件 + 原子替换；`load()`：校验六组齐全与 `version` 主版本 → 逐组读取 |
| `PVReportWriter.h/.cpp` | `pressure_<job>.csv`、`result_<job>.csv`（UTF-8 带 BOM、`%.6g`）、`<job>_report.md`（规范 §6 六章节）；均用 `QSaveFile` 原子写入 |
| `tests/main.cpp` | 61 项断言：round-trip、空可选字段、缺组、版本不兼容、缺 `version`、PV-E011 读写失败、两张 CSV、报告导出 |

## 2. 错误码与行为（接口规范 §7）

| 场景 | 行为 | 错误码 |
|---|---|---|
| 路径为空 / 目录不可建 / HDF5 打开或读写异常 / 非 HDF5 文件 / 文件不存在 | `save/load` 返回失败，保留原文件，不残留 `.tmp` | **PV-E011** |
| 六组缺任一组 | `load` 拒绝并列出缺失组（如 `/mesh、/result`） | **PV-E012** |
| 组缺 `version` 属性 | `load` 拒绝并指明组路径 | **PV-E012** |
| `version` 主版本 ≠ 1.x | `load` 拒绝并提示「版本不兼容：/geometry version=2.0，本模块支持 1.x」 | **PV-E012** |
| 必需数据集缺失/列数不符/行数不一致 | `load` 拒绝并指明组/数据集 | **PV-E012** |
| `unit` 与预期不一致 | 非阻断告警写入 `ProjectIoResult::warnings`，按文件值读取 | — |

## 3. 兼容性与约定说明

- 六组均写 `unit`：`geometry=mm`、`mesh=mm`、`material=MPa`、`fluidcase=MPa`、`pressure=MPa`、`result=mm-MPa`；`version=1.0`。
- `elements` 列宽：一阶 8 节点按规范 `int32[M,8]` 存储（不足补 `-1`）；C3D10 等超 8 节点时按 `nodes_per_element` 列宽（并写 `nodes_per_element` 属性）。
- `/geometry` 若缺 `segments` 数据集但存在 `D_mm/t_mm/L_mm` 属性，自动补单段直管；`fittings` 为空时不写数据集。
- `/mesh` 四类核心数据集全缺视为「尚未划网格」的空网格（组仍在）；`/pressure` 无 `seg` 但存在 `p_ext_MPa` 视为「尚未算压力」。
- 线性化路径 `path_id` 不得含 `/`（V2.0 起使用；V1.0 允许为空）。
- 报告中的压力表来源写 `pressure_<job>.csv`；报告 v2.0 的 2 张云图 PNG（`<job>_contour_sigma_eq.png`、`<job>_contour_disp.png`）由 6 号后处理离屏导出后按相对路径嵌入 §4.2（缺失时写说明）。

## 4. 构建与自测

```powershell
cmake -S . -B D:/PVBuild -G Ninja -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_PREFIX_PATH=D:/Qt5142/5.14.2/msvc2017_64 `
  -DHDF5_ROOT_DIR=D:/FastCAETools/Win64/hdf5
cmake --build D:/PVBuild --parallel 8

# 运行时需 Qt5Core.dll、hdf5.dll、hdf5_cpp.dll 在 PATH
$env:PATH = "D:\Qt5142\5.14.2\msvc2017_64\bin;D:\FastCAETools\Win64\hdf5\bin;$env:PATH"
D:\PVBuild\PVProjectTests.exe
```

> HDF5 直接复用 FastCAE 运行环境自带库，无需另装；MSVC 必须加 `/utf-8`（已在 CMakeLists 配置），并定义 `H5_BUILT_AS_DYNAMIC_LIB` 以正确链接 `hdf5_cpp` 的静态数据成员。
