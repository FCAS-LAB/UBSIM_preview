# All-to-All 案例模板

用于观察多个端点同时交换数据时的排队和最后一条流的完成时间。当前模板采用 64 张逻辑卡，每张通过 800 Gbps 接入一个 128 端口交换机，形成四个端侧聚合组。流量表待导入。

```bash
python3 scripts/prepare_ns3ub_case.py benchmark/ns3ub/cases/all2all \
    --cards 64 --port-rate 800 --traffic /path/to/original/all2all/traffic.csv
python3 scripts/run_ns3ub.py benchmark/ns3ub/cases/all2all
```

[参数与结果说明](../../README.md)
