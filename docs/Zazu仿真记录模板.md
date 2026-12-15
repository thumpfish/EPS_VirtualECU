# EPS Virtual ECU Zazu 模型在环仿真记录模板

> 适用工程：`EPS_VirtualECU`（STM32F407VGT6 / STM32F4-DISCOVERY）  
> 仿真固件：`build/EPS_VirtualECU.elf`  
> 使用原则：本文件只记录 **Zazu / 模型在环仿真**。实板数据请写到 `docs/实板测试记录模板.md`。  
> 已完成的自动化仿真结果见 [Zazu 仿真结果](Zazu仿真结果.md)；本文件保留为后续 GUI 会话/复测的记录模板。

## 0. 边界说明

- Zazu 运行的是本工程的 EPS 控制代码 + 简化转向被控对象，属于 **模型在环（MIL）/ 虚拟 ECU**。
- 不能把 Zazu 的电流、角度、温度曲线写成实车或台架实测。
- 简历中应分开表述：
  - “Zazu 模型在环仿真验证……”
  - “STM32F4-DISCOVERY 实板 UART/示波器测量……”

## 1. 仿真环境

| 项目 | 记录 |
|---|---|
| 日期 | |
| 记录人 | |
| 主机操作系统 | Windows 10/11 |
| VS Code 版本 | |
| Zazu 扩展版本 | |
| Zazu 平台/板卡 | STM32F4-Discovery（或等价 STM32F407 平台） |
| 固件文件 | `build/EPS_VirtualECU.elf` |
| 固件 SHA256 | `Get-FileHash build\EPS_VirtualECU.elf -Algorithm SHA256` |
| 串口映射 | USART2 → Zazu 虚拟串口/终端 |
| 串口参数 | 460800 8N1 |
| 场景/脚本文件 | |
| 备注 | |

## 2. Zazu 会话配置步骤

### 2.1 无界面自动化（推荐复现方式）

工程已提供 `zazu/run_zazu.py`，它会调用 Zazu 自带的 Renode，加载 ELF，
通过 USART2 file backend 采集遥测，并生成 CSV/摘要/哈希：

```powershell
python zazu/run_zazu.py --scenario all
```

输出在 `zazu/results/`，使用说明见 [zazu/README.md](../zazu/README.md)。

### 2.2 VS Code GUI 会话

1. 在 VS Code 中安装并启用 Zazu Simulator 扩展。
2. 新建 STM32F4-Discovery 会话；如果当前版本没有该板卡，选择等价的 STM32F407 平台，并在“备注”中记录差异。
3. 加载 `build/EPS_VirtualECU.elf`，不要加载 `.hex`/`.bin` 作为首选调试文件。
4. 启动仿真，确认没有 HardFault、断言或异常停机。
5. 将 USART2 连接到虚拟终端，设置为 460800 8N1。
6. 确认能看到 `$EPS,...` 遥测；如果看不到，先检查 USART2 映射和固件是否运行到 `StartAppMainTask`。
7. 保存本次会话的配置/截图，记录 Zazu 版本和固件哈希。

> 不同 Zazu 版本的菜单名称可能不同；以实际界面为准，但必须记录平台、固件和串口映射。

## 3. 仿真场景

### Z1 启动与遥测

**命令**

```text
EN 1
SPD 0
TRQ 0
```

**观察**

- 遥测是否连续输出。
- `tick` 是否单调递增。
- `enabled=1`、`faults=0`。
- `sim=1`。

**通过判据**

- 启动后 2 s 内出现遥测。
- 10 s 内 `tick` 持续增长，无停更。
- 没有异常复位。

| 项目 | 期望 | 实测 | 结论 |
|---|---|---|---|
| 遥测出现时间 | <2 s | | |
| tick 递增 | 连续 | | |
| enabled | 1 | | |
| faults | 0 | | |

### Z2 助力 map 扫描

**命令序列**

```text
SIM 1
SPD 0
EN 1
TRQ 0
TRQ 1
TRQ 3
TRQ 8
TRQ 15
TRQ -1
TRQ -3
TRQ -8
TRQ -15
```

**记录**

- 每个扭矩点的 `target_mA`、`actual_mA`、`angle_mdeg`。
- 正负扭矩是否对称。
- 目标电流是否单调。

**参考目标电流（SPD=0）**

| 扭矩 | 目标电流参考 |
|---|---|
| 0 Nm | 0 A |
| 1 Nm | 2 A |
| 3 Nm | 6 A |
| 8 Nm | 14 A |
| 15 Nm | 20 A |

| 扭矩 | target_mA | actual_mA | angle_mdeg | 结论 |
|---|---|---|---|---|
| 0 | | | | |
| 1 | | | | |
| 3 | | | | |
| 8 | | | | |
| 15 | | | | |
| -1 | | | | |
| -3 | | | | |
| -8 | | | | |
| -15 | | | | |

### Z3 电流环阶跃

**命令**

```text
SIM 1
SPD 0
TRQ 5
EN 0
EN 1
```

**记录**

- `target_mA` 和 `actual_mA` 的上升过程。
- 峰值电流、上升时间、超调、稳态误差。
- `duty_m` 是否饱和。

**建议判据**

- `actual_mA` 跟踪 `target_mA`，方向正确。
- 峰值不超过 30 A。
- 记录具体数值，不只写“正常”。

| 指标 | 实测 |
|---|---|
| 目标电流 | |
| 峰值电流 | |
| 上升时间（10%→90%） | |
| 超调 | |
| 稳态误差 | |
| duty 饱和情况 | |

> 50 Hz 遥测只能看慢趋势；`normal` 的 2.6% 最大电流偏差是系统级慢峰值，
> 不要当作电流环阶跃超调。真正的阶跃指标需要锁定转子 + 1 kHz 记录。

### Z4 车速降助力

**命令**

```text
SIM 1
EN 1
TRQ 5
SPD 0
SPD 40
SPD 80
SPD 120
```

**通过判据**

- 随着车速增加，`target_mA` 下降。
- `SPD 120` 的目标电流约为 `SPD 0` 的 45%。

| 车速 | target_mA | 结论 |
|---|---|---|
| 0 | | |
| 40 | | |
| 80 | | |
| 120 | | |

### Z5 故障注入与恢复

**命令**

```text
FAULT 1
CLR
EN 1
FAULT 2
CLR
EN 1
FAULT 3
CLR
EN 1
```

**记录**

- `faults` 位值：过温=8，过流=4，传感器不一致=2，控制丢拍=16，
  非法数据=64，命令超时=128。
- `enabled=0` 后 `actual_mA` 是否衰减到 0。
- `CLR` 后 `enabled` 应保持 0，`EN 1` 后才恢复；不要写成“CLR 自动恢复”。

| 故障 | 期望 faults | 实测 faults | enabled | 电流衰减 | 恢复 | 结论 |
|---|---|---|---|---|---|---|
| `FAULT 1` 过温 | 8 | | | | | |
| `FAULT 2` 过流 | 4 | | | | | |
| `FAULT 3` 传感器不一致 | 2 | | | | | |

### Z5b 物理激励阈值检测

`FAULT 1..3` 是位注入，只验证状态机；检测阈值用 `FAULT 7..10` 强制物理量：

```text
FAULT 7
CLR
EN 1
FAULT 8
CLR
EN 1
FAULT 9
CLR
EN 1
FAULT 10
CLR
EN 1
```

| 命令 | 物理激励 | 期望位 | 应看到的遥测 |
|---|---|---:|---|
| `FAULT 7` | 模型温度 120°C | 8 | `temp_mC≈120000`，约 100 ms 后 faults=8 |
| `FAULT 8` | 模型电流 35 A | 4 | `actual_mA≈35000`，约 5 ms 后 faults=4 |
| `FAULT 9` | torque2=torque1+5 Nm | 2 | `t1≈5000, t2≈10000`，约 10 ms 后 faults=2 |
| `FAULT 10` | 两路 20 Nm | 1 | `t1=t2≈20000`，约 5 ms 后 faults=1 |

`CLR` 会撤销测试激励并把模型温度/电流恢复到安全初值；随后仍需 `EN 1`。
这些是模型检测逻辑验证，不是真实 ADC/功率级故障。

### Z6 UART 健壮性

**命令**

```text
TRQ abc
SPD 999
EN 2
UNKNOWN
PING
```

**通过判据**

- 仿真不崩溃、不停机。
- 遥测继续输出。
- `TRQ abc` 回 `ERR TRQ`，不改变扭矩；`SPD 999` 回 `ACK SPD` 并限幅到 200；
  `EN 2` 回 `ERR EN`；`UNKNOWN` 回 `ERR CMD`；`PING` 回 `ACK PING`。
- 停止发送命令 4 s 后出现 `COMM_TIMEOUT (128)`；`CLR + EN 1` 恢复。
- 后续合法命令仍生效。

| 项目 | 期望 | 实测 | 结论 |
|---|---|---|---|
| 仿真持续运行 | 是 | | |
| 遥测连续 | 是 | | |
| 非法命令回复 | ERR ... | | |
| 命令超时 | faults=128 | | |
| 合法命令恢复 | 是 | | |

### Z7 长时间运行（建议）

**步骤**

保持 `SIM 1`、`SPD 40`、`TRQ 5`、`EN 1` 运行 10 分钟。

**观察**

- `tick` 是否持续增长。
- 是否出现意外故障位。
- 温度、电流是否收敛。
- Zazu 是否出现 CPU 过载或停机。

| 指标 | 期望 | 实测 |
|---|---|---|
| 运行时长 | 10 min | |
| tick 增长 | 连续 | |
| 意外 faults | 0 | |
| 仿真稳定性 | 无停机 | |

## 4. 数据与截图命名

```text
zazu_20261024_153000_Z1_boot.csv
zazu_20261024_153500_Z3_step.png
zazu_20261024_154000_Z5_fault.png
```

记录：

- CSV 文件：
- 截图文件：
- Zazu 会话配置：
- 异常现象：

## 5. Zazu / Host / 实板对比

| 项目 | Host 模型测试 | Zazu 仿真 | 实板测量 |
|---|---|---|---|
| 执行对象 | Python 简化模型 | 真实 C 代码 + 简化被控对象 | STM32F407 + 实际电路 |
| 助力 map | | | |
| 电流环阶跃 | | | |
| 故障降级 | | | |
| 采样/执行延迟 | 未建模或简化 | 由仿真器决定 | 真实 ADC/ISR/GPIO 延迟 |
| 结论用途 | 回归测试 | 控制逻辑/策略验证 | 硬件与实时性验证 |

## 6. 简历可引用句式（只在仿真后使用）

```text
基于 STM32F407 与 FreeRTOS 实现 EPS 助力控制虚拟 ECU，覆盖双路扭矩
采集、助力 map、电流环 PID、故障诊断与安全降级；在 Zazu 中搭建
STM32F4-Discovery 模型在环仿真，验证助力曲线、电流跟踪和故障注入
响应。
```

如果也完成了实板测试，再单独增加一句：

```text
在 STM32F4-DISCOVERY 实板上完成 UART 遥测、GPIO 时序和电流阶跃
测量，并与 Zazu 仿真结果对比。
```

不要把两句话合并成“实车验证”。
