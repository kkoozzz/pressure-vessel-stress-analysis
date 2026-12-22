# PVCase　材料与工况

| 项 | 内容 |
|---|---|
| 负责人 | 2 号 |
| 设计说明 | §2.2「材料与工况」、§4.3 界面设计要点 |
| 关键类 | `PVCasePanel`、`PVLoadCase` |
| 对外接口 | `setPressureFromFluid(rows)`（接 IF-01 逐段压力）；内压字段只读 |
| 提交范围 | 素材库、工况组织、压力/约束界面；不含流体计算（见 `PVFluid/`） |

## 约定

- 本目录只放本模块源码与自己的 `CMakeLists.txt`，构建目录不提交。
- 样例工程放 `../Models/`，自测记录放 `../TestCases/`，命名见 `05_软件开发成果/README.md`。
- 对外字段以 `docs/接口规范.md` 为准，改字段先改规范再改代码。
