# 成品_可运行版（PipeStress 界面骨架）

双击 `PVUI.exe` 即可运行，无需安装 Qt 或配置环境（Qt 运行库已随目录打包）。

## 这是什么

用顶层总装 `SourceCode/CMakeLists.txt` 构建出的可运行界面程序：

- 程序：`PVUI.exe`（2 号界面骨架，窗口标题「压力管道应力分析 - PipeStress」）
- 依赖：Qt 5.14.2 运行库（由 `windeployqt` 自动收集）

## 本次构建用到的源码

| 模块 | 来源分支 | 是否已合入 develop |
|---|---|---|
| PVValidation（1 号） | develop | 是 |
| PVProject（7 号） | develop | 是 |
| PVUI（2 号） | feature/ui-skeleton | 否（构建时临时取用） |
| PVModelBuilder（3 号） | feature/model-builder | 否（构建时临时取用） |
| PVSolver + OperatorsModel（4 号） | feature/solve-calculix | 否（构建时临时取用） |
| PVPostView（6 号）、PVFluid（5 号） | — | 尚未提供 |

> 注意：`PVUI / PVModelBuilder / PVSolver` 的源码目前还在各自分支上，没合入 develop。
> 等各自 PR 合入 develop 后，应重新用顶层 `CMakeLists.txt` 构建，并用新产物替换本目录。

## 如何重新构建

```bash
cmake -S "05_软件开发成果/SourceCode" -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_PREFIX_PATH="<Qt5 根目录>"
cmake --build build
# 产物在 build/bin/PVUI.exe；再执行 windeployqt 打包 DLL
```

> 提示：PVSolver 的 AUTOMOC 在含中文的源码路径下会生成无法编译的 moc 文件（C1083），
> 构建前请把 `SourceCode` 复制到纯英文路径（如 `D:/workbuddy/pv_src`）再配置。

## 功能范围

- 5 页向导：管道几何 → 材料与许用应力 → 流体工况 → 压力结果预览 → 求解与结果（占位）
- 下游求解/后处理按钮为禁用占位，不伪造求解结果
- 界面未接入 PVProject 的 HDF5 存盘与 PVSolver 的 CalculiX 调用
