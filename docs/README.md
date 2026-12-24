# PVStress 文档中心

> 版本：V1.0 基线（2026-12-23）；V2.0 开发线 `develop` 文档口径已更新（2026-12-24，1 号）　|　本目录收录需求、设计、评审、测试、质量改进、项目管理、版本说明、开发记录与答辩材料。

## 文档分组

| 目录 | 内容 | 建议阅读顺序 |
|---|---|---|
| [requirements/](requirements/) | [需求规格-v1.0.md](requirements/需求规格-v1.0.md)、[需求说明-精简版.md](requirements/需求说明-精简版.md)、[成员4-求解器需求追踪.md](requirements/成员4-求解器需求追踪.md) | 1 |
| [design/](design/) | [总体设计说明书.md](design/总体设计说明书.md)、[设计说明.md](design/设计说明.md)、[分析模型与图表.md](design/分析模型与图表.md)、[接口规范.md](design/接口规范.md)、[V2.0_优化范围与任务分解.md](design/V2.0_优化范围与任务分解.md) | 2 |
| [review/](review/) | [软件评审报告.md](review/软件评审报告.md)（02 文档正文汇总）、[评审记录-RV01-需求评审.md](review/评审记录-RV01-需求评审.md)、[复评记录-RV01-R001-R003.md](review/复评记录-RV01-R001-R003.md)、[评审记录-RV02-设计评审.md](review/评审记录-RV02-设计评审.md)、[复评记录-RV02-R001-R002-R005-R006.md](review/复评记录-RV02-R001-R002-R005-R006.md)、[评审记录-R.md](review/评审记录-R.md) | 3 |
| [test/](test/) | [软件测试报告-V1.0.md](test/软件测试报告-V1.0.md)、[成员4-求解器验证报告.md](test/成员4-求解器验证报告.md)、[成员4-自动化测试执行表.md](test/成员4-自动化测试执行表.md)、[测试用例-T.md](test/测试用例-T.md)、[缺陷清单-B.md](test/缺陷清单-B.md) | 4 |
| [quality/](quality/) | [软件质量改进报告-V1.0至V2.0.md](quality/软件质量改进报告-V1.0至V2.0.md)、[成员4-求解器质量改进记录.md](quality/成员4-求解器质量改进记录.md) | 5 |
| [management/](management/) | [项目计划.md](management/项目计划.md)、[质量计划.md](management/质量计划.md)、[协作规范.md](management/协作规范.md)、[环境与构建.md](management/环境与构建.md)、[交叉测试方案.md](management/交叉测试方案.md)、[课程要求符合性检查.md](management/课程要求符合性检查.md) | 项目管理参考 |
| [release/](release/) | [V1.0_版本说明.md](release/V1.0_版本说明.md) | 交付说明 |
| [records/](records/) | 各成员开发/提交记录与贡献记录模板（8 份，含 [成员1-规划需求质量与校验记录.md](records/成员1-规划需求质量与校验记录.md)） | 过程记录 |
| [presentation/](presentation/) | [PPT大纲.md](presentation/PPT大纲.md)、[拍摄要点.md](presentation/拍摄要点.md)、`figs/` 界面截图 | 答辩材料 |

## 测试与证据

测试代码、执行记录、基准输出与 CalculiX 证据位于仓库根目录 [tests/](../tests/)；样例模型位于 [models/](../models/)。

## 维护约定

- 文档按主题归入上述分组，新增文档请补充本索引。
- 文档间使用相对链接；跨目录引用请从当前文件位置计算相对路径。
- 历史记录保留原文；范围或口径变化在文首/文末以“范围变更说明”注明。
