# EPS Virtual ECU Zazu/Renode 仿真结果

> **数据边界：本文全部是 Zazu/Renode 模型在环（MIL）仿真数据，不是 STM32F4-DISCOVERY 实板测量。**
> 实板 UART、ADC、GPIO、电流波形和看门狗复位仍需按
> [实板测试记录模板](实板测试记录模板.md) 单独记录。

## 1. 环境与固件

| 项目 | 值 |
|---|---|
| 仿真日期 | 2026-12-16 |
| Zazu VS Code 扩展 | `ac6.zazu-simulator-1.0.7` |
| Renode | `1.15.3.8239` |
| 平台 | `STM32F4_Discovery`（Zazu 模板） |
| 固件 | `build/EPS_VirtualECU.elf` |
| ELF SHA256 | `302147b29bd7eeb1b46aad920b76f87572d2b8e85eb9b49ca9c13700308285d1` |
| 工具链 | `arm-none-eabi-gcc 16.2.0` |
| 控制代码 | `App/Src`，板级初始化 `Core/Src` |
| CAN | bxCAN1 500 kbit/s；UART 日志中 `$CAN,1,100,...` 表明初始化与发送正常 |
| 运行方式 | `python zazu/run_zazu.py --scenario all` |
| 串口采集 | USART2 → Renode file backend，460800 8N1 |
| 计时修正 | TIM3/TIM7 频率覆盖为 84 MHz；`SetGlobalQuantum 0.00003` |
| Host 回归 | `python tests/eps_model_test.py`，7/7 通过 |

## 2. 复现方法

在工程根目录执行：

```powershell
python zazu/run_zazu.py --scenario all
```

脚本会为每个场景生成 `.resc`，启动无界面 Renode，加载 ELF，向 USART2
注入命令，并把遥测写入 `zazu/results/`。每个场景保留：

```text
<scenario>.resc
<scenario>_uart.log
<scenario>_telemetry.csv
<scenario>_summary.txt
<scenario>_meta.json
<scenario>_renode_console.log
```

> UART 日志里现在还会出现 `ACK ...` / `ERR ...` 命令行，这是固件的命令回复；
> 解析器只统计以 `$EPS,` 开头的遥测行，因此不影响 CSV 字段数。

## 3. 总体结果

| 场景 | 遥测样本 | tick 范围 | 非零故障位 | 最大实际电流 | 最终目标/实际电流 |
|---|---:|---|---|---:|---|
| `normal` | 250 | 0 → 4920 | 无 | 7712 mA | 7513 / 7513 mA |
| `map` | 600 | 0 → 11927 | 无 | 20265 mA | -20000 / -19999 mA |
| `speed` | 350 | 0 → 6922 | 无 | 9404 mA | 4140 / 4140 mA |
| `fault` | 650 | 0 → 12928 | 2, 4, 8（已恢复） | 7712 mA | 7513 / 7513 mA |
| `detect` | 800 | 0 → 15931 | 1, 2, 4, 8（已恢复） | 35000 mA（测试激励） | 7513 / 7513 mA |

各场景 wall time 约 9~20 s。Zazu 中控制 tick 约 **983~984 Hz**，低于设计的
1 kHz；84 MHz 定时器覆盖已经生效，剩余偏差与 `SetGlobalQuantum 0.00003`
（30 µs）的量化一致，不应把它当成固件 TIM3 配置的实时性指标。

## 4. 分场景结果

### 4.1 Normal：40 km/h、5 Nm 助力

命令序列：`EN 1` → `SPD 40` → `TRQ 5.0`。

| 指标 | 结果 |
|---|---|
| 目标电流 | 7513 mA |
| 最终实际电流 | 7513 mA |
| 最大实际电流 | 7712 mA（tick 3198，约阶跃后 260 ms） |
| 最终转向角 | 53486 mdeg（约 53.5°） |
| 最终温度 | 25219 mC（约 25.2°C） |
| 故障位 | 0 |

**注意**：7712 mA 是助力阶跃全过程的最大电流，不是电流环阶跃超调。按线性
模型，电流环闭环极点为约 19 rad/s 和 761 rad/s，过阻尼，本身不会产生
2.6% 的超调；峰值出现在约 260 ms，时间尺度对应慢极点/反电动势与积分器
的相互作用。50 Hz 遥测也不足以还原 100 Hz 量级的电流环动态。要做真正的
电流环阶跃指标，需要锁定转子并提高记录速率，见第 6 节。

### 4.2 Map：助力曲线对称性

`SPD 0`，扭矩从正到负扫描。每个点运行 1 s 后取稳定值：

| 模拟扭矩 | 目标电流 | 实际电流 |
|---:|---:|---:|
| 0 Nm | 0 mA | 0 mA |
| 1 Nm | 2000 mA | 1999 mA |
| 3 Nm | 6000 mA | 5999 mA |
| 8 Nm | 14000 mA | 13999 mA |
| 15 Nm | 20000 mA | 19999 mA |
| -1 Nm | -2000 mA | -1998 mA |
| -3 Nm | -6000 mA | -5999 mA |
| -8 Nm | -14000 mA | -13999 mA |
| -15 Nm | -20000 mA | -19999 mA |

结论：

- 正负扭矩的电流幅值对称，符号正确。
- 目标电流随 |扭矩| 单调增加。
- 最大瞬态实际电流 20265 mA，出现在 20 A 阶跃附近，低于
  `EPS_CURRENT_LIMIT_A = 30 A`。

### 4.3 Speed：车速降助力

保持 `TRQ 5.0`，切换车速：

| 车速 | 目标电流 | 实际电流 |
|---:|---:|---:|
| 0 km/h | 9200 mA | 9200 mA |
| 40 km/h | 7513 mA | 7513 mA |
| 80 km/h | 5826 mA | 5826 mA |
| 120 km/h | 4140 mA | 4140 mA |

`120 km/h` 的目标电流是 `0 km/h` 的 `4140 / 9200 = 45%`，与设计的速度
降助力系数一致。最大瞬态实际电流 9404 mA。

### 4.4 Fault：直接位注入、安全降级与恢复

基准工况：`EN 1`、`SPD 40`、`TRQ 5.0`，目标电流 7513 mA。
`FAULT 1..3` 直接置位，目的是验证“锁存—关断—清除—重新使能”状态机，
**不是**验证阈值检测；阈值检测由 4.5 的 `detect` 场景覆盖。

| 注入命令 | 故障位 | 含义 | 使能 | 目标/实际电流 | 恢复过程 |
|---|---:|---|---:|---|---|
| `FAULT 1` | 8 | 过温（位注入） | 0 | 0 / 0 mA | `CLR` 后仍 disabled；`EN 1` 后恢复 7513/7513 mA |
| `FAULT 2` | 4 | 过流（位注入） | 0 | 0 / 0 mA | `CLR` 后仍 disabled；`EN 1` 后恢复 7513/7513 mA |
| `FAULT 3` | 2 | 传感器不一致（位注入） | 0 | 0 / 0 mA | `CLR` 后仍 disabled；`EN 1` 后恢复 7513/7513 mA |

本次 `CLR` 语义已改为**必须重新使能**：`CLR` 只清故障位并把 `enabled` 置 0，
同一控制周期不会因为旧的 `EN 1` 请求而自动恢复。日志中可以看到每次
`CLR` 后都有一个 `faults=0, enabled=0` 的 1 s 区间，随后 `EN 1` 才恢复。
最终状态：`faults=0`、`enabled=1`、目标/实际电流 7513/7513 mA。

### 4.5 Detect：物理激励触发四个检测阈值

`detect` 场景先建立 40 km/h、5 Nm 的助力工况，然后依次使用 `FAULT 7..10`
强制物理量，让 `EpsDiag_Step` 自己完成阈值比较和去抖；`CLR` 会撤销测试
激励并恢复植物温度/电流，再 `EN 1` 恢复助力。

| 命令 | 物理激励 | 期望位 | 实测位 | 首个故障样本的物理量 |
|---|---|---:|---:|---|
| `FAULT 7` | 植物温度 120°C | 8 | 8 | temp=120000 mC |
| `FAULT 8` | 植物电流 35 A | 4 | 4 | actual=35000 mA |
| `FAULT 9` | torque2 = torque1 + 5 Nm | 2 | 2 | t1=5000, t2=10000 mNm |
| `FAULT 10` | 两路扭矩 20 Nm | 1 | 1 | t1=t2=20000 mNm |

检测证据（`zazu/results/detect_summary.txt`）：

```text
tick 4039: faults=8  torque1=5000mNm  torque2=5000mNm  actual=3681mA  temp=120000mC  enabled=0
tick 6962: faults=4  torque1=5000mNm  torque2=5000mNm  actual=35000mA temp=25133mC   enabled=0
tick 9965: faults=2  torque1=5000mNm  torque2=10000mNm actual=143mA   temp=25113mC   enabled=0
tick 12968: faults=1 torque1=20000mNm torque2=20000mNm actual=83mA   temp=25112mC   enabled=0
```

最终状态：`enabled=1`、`faults=0`、目标/实际电流 7513/7513 mA，温度回到
约 25.1°C。四个阈值都经过“物理量越界 -> 去抖 -> 锁存 -> 关断 -> 清除 ->
重新使能”的完整路径。

去抖时间：范围 5 ms、不一致 10 ms、过流 5 ms、过温 100 ms。`detect` 中每个
激励保持 1 s，足够覆盖最长的 100 ms 过温去抖。

> 注意：`FAULT 7/8` 是测试激励，不是真实传感器/功率级故障。真实 ADC 范围、
> 双路冗余、相电流和温度采样仍需实板验证。

## 5. 电流环调参结果

电流环参数：

```c
#define EPS_PID_KP    0.02f
#define EPS_PID_KI    0.6f
#define EPS_PID_FF    0.0125f
```

`EPS_PID_FF = 0.0125` 正好等于 `R / V = 0.15 / 12`，前馈给出稳态占空比，
PI 只负责反电动势和扰动。`normal` 场景目标 7513 mA，最大实际 7712 mA；
如 4.1 所述，这个 2.6% 是系统级慢峰值，不是电流环阶跃超调。Host 模型测试
7/7 通过。参数是在简化被控对象上整定的，实板电机参数不同，仍需按实板
波形复核。

## 6. 限制与注意事项

1. **ADC 未建模**：Zazu 的 `STM32F4_Discovery` 平台没有 STM32F4 ADC 模型，
   本轮使用固件默认 `SIM=1`，遥测中的 `adc1`、`adc2` 为 0。`detect` 的
   范围/不一致是测试激励，不是真实 ADC 采样；双路 ADC 的零位、增益、
   噪声和冗余阈值必须在实板验证。
2. **定时器量子**：脚本把 TIM3/TIM7 覆盖为 84 MHz，否则控制 tick 约 119 Hz；
   覆盖后仍有约 1.6% 的 tick 偏慢，与 30 µs 的 `SetGlobalQuantum` 一致。
   固件 TIM3 的配置是精确的 1 kHz，Zazu 的 tick 数不能当作实时性证据。
3. **模型在环而非硬件在环**：转向惯量、阻尼、回正刚度、电机电气方程和温度
   都是 C 模型；没有真实电机、功率级、电流探头或示波器。控制器和被控对象
   同机运行，CPU 过载时两者一起变慢，不能用该结果证明实时性。
4. **最大实际电流包含瞬态**：表中“最大实际电流”是阶跃过程峰值，不是稳态值；
   `detect` 的 35000 mA 是测试激励，不是真实过流保护动作。
5. **IWDG 未在此环境验证**：Renode 对看门狗复位的建模能力有限；非法数据
   停喂狗的复位路径仍建议在实板上做一次可选测试。
6. **命令/安全边界**：`SIM`、`FAULT`、`EN`、`TRQ` 都是无鉴权 UART 命令；
   仅用于台架/仿真，不应原样进入车辆。
7. **CAN 只有协议层证据**：Renode 中 bxCAN 初始化、滤波器、500 kbit/s 位时序
   和状态帧发送正常（日志中 `$CAN,1,...`），但没有收发器、终端电阻和第二
   节点，因此没有 ACK、错误帧或 0x200 接收路径的实板证据。0x200 的编解码
   由 `tests/can_codec/` 的主机测试覆盖。

## 7. 证据文件

- 运行器：[`zazu/run_zazu.py`](../zazu/run_zazu.py)
- 运行说明：[`zazu/README.md`](../zazu/README.md)
- 原始遥测：`zazu/results/normal_uart.log`、`map_uart.log`、`speed_uart.log`、`fault_uart.log`、`detect_uart.log`
- 解析 CSV：`zazu/results/*_telemetry.csv`
- 场景摘要：`zazu/results/*_summary.txt`
- 元数据与固件哈希：`zazu/results/*_meta.json`
- Host 回归：[`tests/eps_model_test.py`](../tests/eps_model_test.py)
- 改进记录：[`docs/改进记录.md`](改进记录.md)

## 8. 简历可引用句式

完成实板测试前，建议只写模型在环：

```text
基于 STM32F407 + FreeRTOS 实现 EPS 助力控制虚拟 ECU，覆盖双路扭矩采集、
助力 map、带前馈的电流环 PID、故障诊断与安全降级；在 Zazu/Renode 的
STM32F4-Discovery 模型在环环境中完成助力曲线、车速降助力、电流阶跃和
故障注入仿真，并用物理激励验证过温/过流/传感器范围/不一致四个检测阈值，
故障后可进入安全状态并经 CLR + EN 1 恢复。
```

如果后续完成实板 UART/示波器测量，再单独增加：

```text
在 STM32F4-DISCOVERY 实板上完成 USART2 遥测、GPIO/MOTOR_EN 时序和
电流阶跃测量，并与 Zazu 仿真结果对比。
```

不要把 Zazu 数据写成“实车验证”或“台架实测”。
