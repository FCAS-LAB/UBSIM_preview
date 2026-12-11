## 1. UBX拓扑

**拓扑配置：**

* SWITCH，16 port

* A5，8 port

SWITCH与拓扑内全部A5相连，每4个A5组FullMesh。

A5与A5，A5与SWITCH带宽均为50GB/s。

URMA / \(LD/ST\) 底层传输包大小：512 Byte \(包大小可在2.3章节配置文件中修改\)

包头大小：28 Byte

**理论带宽 = 数据大小 / 总包大小 \* 最大带宽 = 512 / \(512 + 28\) \* 50 = 47.41GB/s**

## 2. 拓扑配置及AllToAll Traffic生成

![image.png](http://image.huawei.com/tiny-lts/v1/images/hi3ms/0cf24504d2c524a376ac401369101184_1281x465.png@900-0-90-f.png)



### 2.1 UBX 拓扑配置

通过UBSIM ubx\_topo.py 生成，根据输入的参数，构建节点和节点、节点和SWITCH之间的连接关系，并给对应的连接设置相应的时延。

```python
# sn---switch num
# spn--switch port num
# hps--host_per_switch
# hpn--host_port_num
# hd---host_switch_delay(ns)
# hhd--host_host_delay(ns)
# pl---priority_list

# 根据sn(switch num)与hps(host_per_switch)可计算得出host数量
# host_per_switch可判断host与switch连接关系
# 根据hd(host_switch_delay)与hhd(host_host_delay)设置相应连接关系的delay
# pl priority-list 优先级个数与ub特性multipath的路径数相等
# multipath实际路径数4, priority-list设置 7 8 9 10
# multipath实际路径数2, priority-list设置 7 8
python ubx_topo.py -sn 4 -spn 16 -hps 4 -hpn 7 -hd 100 -hhd 100 -pl 7 8 9 10

# 输出文件
node.csv
topology.csv
routing_table.csv
transport_channel.csv
```

### 2.2 AllToAll Traffic

通过UBSIM build\_traffic.py 生成，根据输入的卡数、通信域大小、通信域通信量大小、通信算子生成相应的Traffic。

```python
# n 16 代表有16卡
# c 16 代表通信域内有16卡
# b 8MB 代表通信域内通信量
# a a2a_pairwise 代表AllToAll(pairwise算法)算子
python traffic_maker/build_traffic.py -n 16 -c 16 -b 8MB -a a2a_pairwise

# 输出文件
traffic.csv
```

### 2.3 UB特性配置 network\_attribute.txt

配置中包含多种UB可配置的特性，下面是几个代表特性，可根据仿真需求修改特性值。

```auto
EnableMultiPath
CbfcInitCreditCell
EnableCBFC
UsePacketSpray
UseShortestPaths
EnableRetrans
LoadResponseSize
StoreRequestSize
```

## 3. UBSIM AllToAll仿真

可通过** run\_ubx.sh **直接进行仿真，脚本中已包含2.1和2.2章节生成UBX拓扑及AllToAll Traffic。

在run\_ubx.sh中可配置2.1及2.2章节的拓扑相关及Traffic参数，支持多算子及多数据输入。

```perl
# run_ubx.sh可配置项

# ===================== 配置区（请根据你的实际路径修改）=====================
# 1. 定义两个项目的绝对路径
NS3_UB_TOOLS_DIR="/path/to/ns-3-ub-tools"              # ns-3-ub-tools实际路径
NS3_UBB_DIR="/path/to/UBSIM"                           # UBSIM实际路径
COMM_OP_DIR="${NS3_UBB_DIR}/comm_op"                        # 统一的目标拷贝目录（建议和工具目录对齐，可选）
TIME_LOG_FILE="${NS3_UBB_DIR}/time.log"                     # 时间日志文件路径（新增）

# 2. ubx_topo.py的参数列表 -sn -spn
SN_LIST=(4)    # -sn  switch num
SPN_LIST=(16)    # -spn switch port num 
host_per_switch=4
host_port_num=7
host_switch_delay=100
host_host_delay=100
PRIORITY_LIST=(7, 8, 9, 10) 


# 3. 定义build_traffic.py需要遍历的参数列表
C_LIST_BUILD=(16)      # -c参数列表（comm-domain-size）
B_LIST=("1KB" "8KB" "64KB" "512KB" "1MB" "2MB" "4MB" "8MB" "16MB" "32MB" "64MB" "128MB" "256MB")  # -b参数列表（data-size，保留单位）  8B~4GB "64KB" "128KB" "256KB" "512KB" "1MB" "2MB" 

# 核心修改：将固定算法改为列表，支持遍历多个算子（按需添加，如rs/ag/ar_ring/a2a_pairwise等）
ALGO_LIST=("a2a_pairwise")

# 4. 可配置项（按需调整）
PYTHON_SCRIPT_NAME="ubx_topo.py"  # 核心修改：替换为新脚本名
BUILD_TRAFFIC_SCRIPT="traffic_maker/build_traffic.py"  # build_traffic.py路径（相对ns3-ub-tools）

```

**仿真启动命令**

```auto
bash script/run_ubx.sh
```

**仿真输出**

输出目录comm\_op，仿真会根据不同仿真配置组合生成不同子目录。子目录下的output目录是仿真结果

* task\_statistic.csv是对Traffic中每个Task的统计信息，包含源节点、目的节点、数据量、起始时间、带宽等信息

![image.png](http://image.huawei.com/tiny-lts/v1/images/hi3ms/2496a28c5618e84f4924e8694492b568_628x426.png@900-0-90-f.png)
