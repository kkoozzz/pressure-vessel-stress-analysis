# PVFluid　流体工况与压力计算

| 项 | 内容 |
|---|---|
| 负责人 | 5 号 |
| 设计说明 | §2.2「流体压力」、§3 IF-01、§4.1 顺序图 |
| 关键类 | `PressureSolver`、`FluidLibrary`、`CavitationCheck` |
| 对外接口 | `solve(case) -> PressureResult`（逐段 `segId/x/p_abs/p_ext/dp` + 汽蚀、外压标志） |
| 提交范围 | 介质库与物性插值、Re 判别、沿程与局部损失、逐段推进、汽蚀与外压判定 |

## 约定

- **唯一对外结构是逐段 `PressureResult`**（`docs/接口规范.md` §4.3）；二维点场只作内部中间结构，须经转换层输出（RV-02 R-001）。
- 用户不可直接填内压；`p_ext` 默认 101.325 kPa，可设。
- 本模块是纯计算库，**不允许依赖界面类**，便于单测。
- 自测算例放 `../TestCases/`，基准值以需求 §7.2 为准。
