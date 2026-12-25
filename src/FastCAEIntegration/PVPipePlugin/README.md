# PVPipePlugin（FastCAE 集成过渡入口）

本目录是压力管道分析软件接入 FastCAE/OpenFascae 的第一阶段成果：一个可加载到 FastCAE 应用（当前使用本机 `APPRadioss` 示例宿主）的动态库插件，在主界面增加“压力管道分析”菜单，并作为后续几何/网格（3 号）与后处理（6 号）接入的入口。

> 当前插件内的“打开压力管道分析工作台”仍调用原有独立版 `PVUI.exe`，属于迁移过渡壳；后续将把 3 号 `PVGeometry` 的几何/网格和 6 号结果读取/云图替换为 FastCAE/FITK、VTK 接口实现。

## 依赖

- FastCAE/OpenFascae 源码/构建产物（默认 `D:/FastCAE/OpenFascae/FITK_Apps/APPRadioss`）
- Qt 5.14.2 msvc2017_64（默认 `D:/Qt/5.14.2/msvc2017_64`）
- MSVC 14.52（默认 `D:/VS2026/VC/Tools/MSVC/14.52.37025`）

## 构建

在 Windows 命令行运行：

```bat
build.bat
```

生成：`bin\PVPipePlugin.dll`。

如果 FastCAE 不在默认路径，先设置环境变量：

```bat
set FASTCAE_APP_ROOT=D:/FastCAE/OpenFascae/FITK_Apps/APPRadioss
build.bat
```

## 在 FastCAE 中加载

1. 将 `bin\PVPipePlugin.dll` 复制到不含中文的路径，例如 `D:\pv_plugin\PVPipePlugin.dll`（避免宿主 ini 使用 ANSI/转义路径导致加载失败）。
2. 修改 FastCAE 宿主目录（例如 `D:\FastCAE\OpenFascae\可执行程序\AppRadioss`）中的 `IGAAPP.ini`，在 `[General]` 下增加/修改：

```ini
Plugins=D:/pv_plugin/PVPipePlugin.dll
```

3. 启动 `AppRadioss.exe`，主界面菜单栏应出现“压力管道分析”。
4. 首次点击“打开压力管道分析工作台”时，选择 `dist\PV_UI_V1.2\PVUI.exe`（或设置环境变量 `PV_PRESSURE_UI_EXE` 指向该文件），后续会记住路径。

## 验证记录

- 插件已在本机编译通过，并加载到 `FastCAE-OpenRadioss` 宿主；
- 插件日志（`%TEMP%\PVPipePlugin.log`）记录 `PVPipePlugin installed`、`menu attached`，说明插件被宿主识别且菜单挂载成功。

## 后续工作

- 3 号：`PVGeometry` 直管网格转换为 FastCAE/FITK 网格数据并接入几何/网格流程；
- 6 号：结果数据接入 FastCAE VTK 后处理窗口，替换当前独立 `PVStress3DView` 显示；
- 4/5 号：PVFluid + CalculiX 继续作为外部求解器，由插件/流程入口调用；
- 2 号：将参数页、求解按钮和结果页收敛到 FastCAE 工作台流程中。