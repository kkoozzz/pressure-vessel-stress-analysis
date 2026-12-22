# CalculiX 求解器集成原型

对应成员 4 的求解器集成与工程计算正确性验证工作。本次交付为独立 Python 原型，尚未接入 FastCAE C++ 求解入口，也未完成真实网格计算验收。

## 文件与接口

| 文件 | 当前作用 |
|---|---|
| `calculix_solver.py` | 生成输入文件、调用 `ccx -i`、结果解析框架、异常提示与理论误差计算 |
| `parameter_settings.py` | 原型配置读取、字段检查与理论计算辅助，不代替团队正式参数界面 |
| `pipe_solver.py` | Lamé 厚壁圆筒解析解，供独立理论对照 |
| `analysis_config.json` | 可复现单元测试的相对路径配置，模型路径为待提供的占位路径 |

需要独立 Python 3.10 或更高版本，仅使用标准库。本次在 Python 3.14.6 上验证。FastCAE 当前 Python 3.7 环境不能直接运行本原型，正式接入方式待团队评审。

## 运行与复现

从仓库根目录运行单元测试，无需安装 CalculiX。

```powershell
python -m unittest discover -s "05_软件开发成果/TestCases/CalculiX" -v
```

在本目录运行 Lamé 理论对照。

```powershell
python pipe_solver.py analysis_config.json -o output/pipe_solver_result.json
```

下列命令须先配置有效的 CalculiX `.inp` 网格和集合，并自行配置可执行文件 PATH。当前仓库尚无可用于此命令的真实网格。

```powershell
python calculix_solver.py analysis_config.json --executable ccx --work-directory output -o output/calculix_result.json
```

`ccx.exe` 为外部依赖，不纳入源码仓库。也可用 `--executable` 在本机指定其路径，避免将个人绝对路径写入共享配置。模型约定见 [模型接口](../../Models/CalculiX/README.md)，测试与实际执行记录见 [测试说明](../../TestCases/CalculiX/README.md)。

## 当前限制与评审事项

- 配置中的 2 MPa 为单元测试夹具。正式产品压力须由 5 号流体模块传入，当前尚不支持逐段净压映射，也没有新增正式内压输入界面。
- 输入文件生成器仍使用固定端部约束，未按任意工况边界条件逐项生成。封闭端面的轴向压力合力尚未施加，暂不满足与封闭端薄壁轴向公式进行数值验收的条件。
- `.dat/.frd` 解析目前只经人工构造文本测试。尚未完成真实数据块识别、剪应力完整计入、全部积分点遍历以及全局应力到圆柱坐标的转换，输出应力不能用于工程判断。
- 参数辅助模块薄壁公式采用内径，CalculiX 校核函数采用外径。正式验收前需统一口径、取值位置、薄壁适用条件和误差阈值。
- 未完成真实求解成功、真实求解失败、超时、重复求解旧文件隔离及统一 `PVValidation` 错误码的集成验证。
- `pipe_solver.py` 是 Lamé 解析计算，不能作为 CalculiX 实测结果。32 项原型测试通过也不能证明有限元结果正确。

本分支用于原型代码评审。完成上述事项并取得真实计算与理论对照记录后，再申请纳入团队 V1.0/V2.0 基线。
