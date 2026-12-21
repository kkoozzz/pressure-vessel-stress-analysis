# 05_软件开发成果 说明

| 子目录 | 放什么 | 命名建议 |
|---|---|---|
| `SourceCode/` | FastCAE 二次开发源码（基于 FastCAE 开源基座分叉后的自有模块） | 保留上游目录结构，自有改动集中在 `PVFluid/`（流体工况）、`OperatorsModel/`（CalculiX 封装）、`GUIDialog/` 等 |
| `Models/` | 几何与网格模型（Git LFS） | `pipe_D508_t10_L3000.stp`、`pipe_20mm.msh` |
| `TestCases/` | 每个用例的输入卡 + 期望结果 | `T-013/`（含 `.rad`、`output/`、`expected.md`） |
| `Version V1.0/` | 版本说明：功能清单、已知缺陷、tag、可执行包获取方式 | `V1.0_版本说明.md` |
| `Version V2.0/` | 同上，注明相对 V1.0 的改进项 | `V2.0_版本说明.md` |
| `DevelopmentRecord/` | 分工表、周报、贡献记录、会议纪要 | `贡献记录.md` |

## 源码引入方式（推荐）

1. 上游 FastCAE 基座作为 `SourceCode/upstream/` 子模块或直接 vendored（注明 commit 与许可证）。
2. 自有功能放在独立目录，尽量不改上游文件；必须改时在 `SourceCode/UPSTREAM_CHANGES.md` 逐条登记「文件 - 行 - 原因」，便于代码评审与后续升级。
3. 构建脚本统一放 `SourceCode/build.ps1`，参数化 `-ToolsDir`、`-QtDir`，禁止硬编码本机路径。
