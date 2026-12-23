# PVGeometry　几何与网格

| 项 | 内容 |
|---|---|
| 负责人 | 3 号 |
| 设计说明 | §2.2「几何与网格」 |
| 关键类 | `PVModelBuilder` |
| 对外接口 | `build(D, t, L, bends)`、`mesh(h)` |
| 提交范围 | 直管段 + 弯头参数化建模、Gmsh 调用、网格质量检查 |

## 约定

- 生成的 `.step` / `.msh` / `.inp` 样例放 `../Models/`（Git LFS），本目录只放源码。
- 网格质量判定标准（雅可比、长宽比、Skewness 阈值）写进本模块 README 末尾，供 6 号后处理与测试引用。
- 自测记录放 `../TestCases/`。
