# PVSolver　求解封装（CalculiX）

| 项 | 内容 |
|---|---|
| 负责人 | 4 号 |
| 设计说明 | §2.2「求解封装」、§3 IF-02 / IF-03 / IF-04 |
| 关键类 | `InpWriter`、`OperatorCalculiXSolve`、`FrdParser` |
| 对外接口 | `run(job) -> SolveStatus` |
| 提交范围 | 生成 `.inp`、调 `ccx.exe`、解析 `.frd/.dat`、超时与失败回传 |

## 约定

- 不提交 `ccx.exe` 与本机绝对路径；求解器路径走配置项，默认从环境变量读。
- 失败必须回传错误码（PV-E007 等），不得静默返回空结果。
- 样例 `job.inp`、求解日志放 `../Models/` 或 `../TestCases/`，不放在本目录。
