# 成员 4 求解器原型测试

从仓库根目录执行以下命令。

```powershell
python -m unittest discover -s "05_软件开发成果/TestCases/CalculiX" -v
```

测试脚本根据自身位置找到 `SourceCode/OperatorsModel`，配置文件与源码一起提交，无需设置个人绝对路径或 PYTHONPATH。

| 文件 | 覆盖范围 |
|---|---|
| `test_parameter_settings.py` | 参数正常值、非法值、读写、理论派生量与接口导出 |
| `test_pipe_solver.py` | Lamé 理论解边界、开闭端、采样和序列化 |
| `test_calculix_solver.py` | 输入文本生成、模型与结果缺失、构造文本解析、理论误差函数 |

测试中的退化单元与人工构造结果文本仅作为单元测试夹具，不作为真实网格或 CalculiX 输出提交。测试未启动 `ccx`，不代表真实求解、FastCAE 集成或数值正确性验收。实际运行输出见 [执行记录](unit-test-run.txt)。
