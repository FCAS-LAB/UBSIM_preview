# 通信型 benchmark

本目录只保留 UBSIM 原生 TQ 通信型 benchmark，共五个入口。

- `collectives/`：AllGather、AllReduce、All-to-All。
- `run_ubsim_scale.py`：MoE Dispatch。
- `run_ubsim_combine_scale.py`：MoE Combine。
- `src/`：MoE 协议和通信端程序。
- `runtime/`：运行所需的 Ramulator2 适配器补丁组件。

## 构建

```bash
HOSTS_LIST="2 4 8 16 32 64 128" bash benchmark/collectives/build_collective_scale.sh
HOSTS="2 4 8 16 32 64 128" bash benchmark/build_scale.sh
HOSTS="2 4 8 16 32 64 128" bash benchmark/build_combine_scale.sh
```

## 运行

```bash
python3 benchmark/collectives/run_ubsim_collective_scale.py --op allgather --hosts 4
python3 benchmark/collectives/run_ubsim_collective_scale.py --op allreduce --hosts 4
python3 benchmark/collectives/run_ubsim_collective_scale.py --op alltoall --hosts 4
python3 benchmark/run_ubsim_scale.py --hosts 4
python3 benchmark/run_ubsim_combine_scale.py --hosts 4
```

运行器会生成临时配置和日志。正式结果应同时记录 benchmark 名称、`HOSTS`、TQ 间隔、round 数、组件版本和返回状态。
