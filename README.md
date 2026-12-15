# EPS Virtual ECU (STM32F407VG)

基于 STM32F407VGT6 / STM32F4-DISCOVERY 的 EPS 助力控制虚拟 ECU。工程包含：

- 双路扭矩传感器采集：ADC1_IN8 (PB0)、ADC1_IN9 (PB1)，TIM3 TRGO 触发，DMA2 Stream0 循环搬运；ADC 完成回调生成一致快照，避免控制任务读到跨周期的一对样本。
- 1 kHz 控制节拍：TIM3 更新中断 -> FreeRTOS 二值信号量 -> 控制任务；丢拍计数超过阈值会锁存 `CONTROL_TIMEOUT`。
- 助力 map、带前馈的电流环 PID、过流/过温/传感器范围与冗余不一致诊断（带去抖）、故障安全降级。
- 简化转向系统被控对象：转向惯量、阻尼、回正刚度、电机电气方程、温度模型。
- UART 遥测与命令接口：参数校验、`ACK/ERR` 回复、`PING` 心跳、SIM 模式命令超时、`$EPS` 50 Hz 遥测；后续可替换为 CAN。
- IWDG 看门狗、LED 状态指示、MOTOR_EN 安全输出；数值非法时停止喂狗，约 2 s 复位。

## 硬件映射

| 功能 | 引脚 | 说明 |
|---|---|---|
| 扭矩传感器 1 | PB0 / ADC1_IN8 | 0.5~2.8 V ↔ -15~+15 Nm，1.65 V 零扭矩，灵敏度 0.0767 V/Nm |
| 扭矩传感器 2 | PB1 / ADC1_IN9 | 冗余通道，与通道 1 做范围/不一致诊断 |
| 电机使能 | PE0 / MOTOR_EN | 高电平使能 |
| 故障按钮 | PA0 / BTN_FAULT | 内部下拉，高有效（板载 B1 按下为高） |
| 状态 LED | PD12~PD15 | 绿/橙/红/蓝 |
| 调试串口 | PA2/PA3 / USART2 | 460800 8N1 |

> 传感器灵敏度按 README 的 0.5~2.8 V / ±15 Nm 计算，集中在 `EPS_TORQUE_SENS_V_PER_NM`。实板必须按传感器手册和实测零位重新标定；不要直接沿用仿真常数。

## 时钟与外设

- HSI 16 MHz -> PLL M=16, N=336, P=2, Q=4 -> SYSCLK 168 MHz。
- APB1 42 MHz，APB2 84 MHz。
- HAL 时基 TIM7；FreeRTOS SysTick。
- TIM3：84 MHz / (83+1) / (999+1) = 1 kHz。
- ADC1：2 个规则通道，扫描模式，84 周期采样，TIM3 TRGO 上升沿触发，DMA 循环。
- USART2：460800 8N1，中断接收，遥测任务阻塞发送；命令回复与遥测共用同一个发送任务。
- IWDG：LSI 32 kHz / 32 = 1 kHz，重装 2000 -> 约 2 s。

## 当前验证状态

- CubeMX 6.1.2：`.ioc` 可加载，CLI 代码生成通过；本次只改 `App/`，`Core/` 未改。
- ARM GCC 16.2.0 + GNU Make：构建通过，生成 `elf/hex/bin`；ELF SHA256 `5c7e958ef447c9a7fd24eff35b26ed7fae7e4b25119292ef96dcd9b79d3ecb03`。
- Host 模型测试：`python tests/eps_model_test.py`，7/7 通过。
- Zazu 1.0.7 / Renode 1.15.3：已完成无界面模型在环仿真，覆盖 normal、map、speed、fault、detect 五个场景；其中 `detect` 用物理激励触发四个检测阈值，结果见 [Zazu 仿真结果](docs/Zazu仿真结果.md)。
- 尚未完成：实板烧录、示波器/UART 实测、双路 ADC 实板验证、IWDG 实板复位测试。
- 改进内容与验证记录见 [改进记录](docs/改进记录.md)。

## 验证文档

- [项目总览](docs/项目总览.md)：给第一次接触本项目的人的 5 分钟入门，含架构、数据流、关键设计、验证结果和边界。
- [实板测试记录模板](docs/实板测试记录模板.md)：上电检查、助力 map、电流环阶跃、故障注入、UART 健壮性等实测记录表。
- [Zazu 仿真记录模板](docs/Zazu仿真记录模板.md)：Zazu 会话配置、模型在环场景、Zazu/Host/实板对比和简历表述边界。
- [Zazu 仿真结果](docs/Zazu仿真结果.md)：本次实际运行的环境、命令、遥测数据、检测证据和限制。
- [CubeMX 生成验证记录](docs/CubeMX生成验证记录.md)：CubeMX 6.1.2 重新生成结果、重复项检查和已知警告说明。
- [简历描述](docs/简历描述.md)：当前可写的项目 bullet、实板完成后的追加内容和不能写的表述。
- [改进记录](docs/改进记录.md)：本轮修复的固件/测试/文档问题、验证结果和剩余边界。
- [Zazu/Renode 运行器](zazu/README.md)：`python zazu/run_zazu.py --scenario all` 的用法和输出说明。

实板模板是**待填写的记录表**；Zazu 结果文件记录的是已经完成的模型在环仿真。请保留原始 CSV、串口日志和波形截图。

## 构建

需要 `arm-none-eabi-gcc` 与 GNU Make。Windows 下可使用：

```powershell
winget install --id Arm.GnuArmEmbeddedToolchain -e --source winget
winget install --id ezwinports.make -e
```

在工程根目录执行：

```powershell
make -j4
```

输出：

- `build/EPS_VirtualECU.elf`
- `build/EPS_VirtualECU.hex`
- `build/EPS_VirtualECU.bin`

如果没有把工具链加入 PATH，可显式指定：

```powershell
make GCC_PATH="C:/Program Files (x86)/GNU Arm Embedded Toolchain/10 2021.10/bin"
```

如果 ARM 官网或 GitHub 下载不稳定，也可以用 MSYS2 的 ucrt64 仓库（本工程已用 GCC 16.2.0 验证）：

```powershell
# 解压 msys2-base-x86_64-*.tar.xz 到 C:\msys64 后
C:\msys64\usr\bin\bash.exe -lc "pacman -S --needed --noconfirm mingw-w64-ucrt-x86_64-arm-none-eabi-gcc"
make GCC_PATH="C:/msys64/ucrt64/bin"
```

MSYS2 的 `arm-none-eabi-gcc` 位于 `C:\msys64\ucrt64\bin`；在 bash 中直接调用时把该目录加入 `PATH`，否则 `cc1.exe` 可能因缺 DLL 静默失败。

### CubeMX 重新生成注意

- `Core/Src`、`Core/Inc` 会被重写；应用代码在 `App/`，不受影响。
- 自定义代码放在 `USER CODE BEGIN/END` 段内，重新生成后会保留；`freertos.c` 的空闲/内存失败/栈溢出钩子已经放在对应 `USER CODE` 段内。
- 重新生成后检查 `Makefile` 仍包含 `App/Src` 和 `-IApp/Inc`，并确认 Windows 下的 `make clean` 分支没有被覆盖。
- CubeMX 6.1.2 日志可能出现 `FreeRTOS:980 - Null or empty value`、`IP not found : TIM`、`IP not found : null`；当前按非阻塞警告处理，详见 [CubeMX 生成验证记录](docs/CubeMX生成验证记录.md)。

## 运行

烧录后，USART2 以 460800 8N1 输出 CSV 遥测，默认 `SIM=1`，使用命令注入驾驶员扭矩，不依赖实际传感器。若接真实扭矩传感器，发送 `SIM 0`。

### 命令

每条命令以 `\r\n` 结尾。合法命令回 `ACK ...`，非法参数回 `ERR ...`；非法命令不会改变控制状态。

| 命令 | 示例 | 说明 |
|---|---|---|
| `SPD <km/h>` | `SPD 40` | 设置车速，超出 0~200 自动限幅；非数字/NaN 回 `ERR SPD` |
| `TRQ <Nm>` | `TRQ 5.0` | 设置模拟驾驶员扭矩，超出 -15~15 自动限幅；NaN/Inf 回 `ERR TRQ` |
| `SIM <0/1>` | `SIM 1` | 1=使用模拟扭矩，0=使用 ADC 双路传感器 |
| `EN <0/1>` | `EN 1` | 请求使能/禁用助力；故障后必须先 `CLR` 再 `EN 1` |
| `CLR` | `CLR` | 清除锁存故障；若当前是测试物理激励，同时撤销激励并把植物温度/电流恢复到安全初值 |
| `PING` | `PING` | 刷新命令超时时间戳，回 `ACK PING`，不改变控制量 |
| `FAULT <1..10>` | `FAULT 7` | 故障/检测注入，见下表 |

### 故障与检测注入

| 代码 | 行为 |
|---|---|
| `1` | 直接置过温位 (8)，用于状态机测试 |
| `2` | 直接置过流位 (4) |
| `3` | 直接置传感器不一致位 (2) |
| `4` | 直接置控制丢拍位 (16) |
| `5` | 直接置命令超时位 (128) |
| `6` | 直接置非法数据位 (64)；会停止喂狗，约 2 s 后复位 |
| `7` | 强制植物温度 120°C，让 `EpsDiag_Step` 真正检出过温 |
| `8` | 强制植物电流 35 A，让检测器真正检出过流 |
| `9` | 强制 `torque2 = torque1 + 5 Nm`，让检测器真正检出不一致 |
| `10` | 强制两路扭矩 20 Nm，让检测器真正检出范围故障 |

`FAULT 1..3` 只验证“锁存—关断—清除—重新使能”状态机；`FAULT 7..10` 才验证阈值检测本身。两者在 Zazu 的 `fault` 和 `detect` 场景中分开记录。

### 故障位

| 位 | 十进制 | 含义 |
|---|---|---|
| 0 | 1 | 传感器范围（>15.5 Nm） |
| 1 | 2 | 双路传感器不一致（>2 Nm） |
| 2 | 4 | 过流（>30 A） |
| 3 | 8 | 过温（>100°C） |
| 4 | 16 | 控制丢拍（累积/突发丢 tick） |
| 5 | 32 | 通用注入位 |
| 6 | 64 | 非法数据（NaN/Inf） |
| 7 | 128 | SIM 模式命令超时（3 s） |

### 遥测格式

```text
$EPS,<tick>,<enabled>,<faults>,<t1_mNm>,<t2_mNm>,<torque_mNm>,<angle_mdeg>,<speed_mkmh>,<target_mA>,<actual_mA>,<duty_m>,<temp_mC>,<sim>,<adc1>,<adc2>,<sim_trq_mNm>
```

示例：

```text
$EPS,12345,1,0,5000,5000,5000,53490,40000,7513,7513,93,25300,1,0,0,5000
```

上例是 `SIM=1` 的 Zazu 风格数据，`adc1/adc2` 为 0；接实板 ADC 时这两个字段为原始采样值。遥测按 `vTaskDelayUntil` 调度，标称 50 Hz；发送时间已计入周期，实板不会因为阻塞发送掉到约 43 Hz。

### 命令超时

`SIM=1` 时，如果 3 s 内没有收到任何合法命令，固件把模拟扭矩清零并锁存 `COMM_TIMEOUT (128)`，防止主机断开后最后一个 `TRQ` 一直生效。`PING` 可以只保活、不改变扭矩；恢复需要 `CLR` + `EN 1`。`SIM=0` 时扭矩来自 ADC，不启用该超时。

`SIM=0` 时，控制任务在收到第一帧 ADC 完成回调前按 0 Nm 处理，避免上电时全零 DMA 缓冲被误判为范围故障；超过 10 ms 仍无 ADC 样本会锁存 `INVALID_DATA`，由看门狗在约 2 s 后复位。

## 典型验证步骤

1. 连接 USART2，打开 460800 8N1 串口终端。
2. 发送 `SIM 1`、`EN 1`、`SPD 40`、`TRQ 5.0`。
3. 观察 `angle_mdeg` 上升、`actual_mA` 跟踪 `target_mA`，`MOTOR_EN` 为高。
4. 发送 `FAULT 1`，观察 `faults=8`、`enabled=0`、`MOTOR_EN` 变低、电流衰减到 0。
5. 发送 `CLR`，确认 `faults=0` 但 `enabled` 仍为 0；再发送 `EN 1`，恢复助力。
6. 发送 `FAULT 7`，观察 `temp_mC` 升到约 120000、100 ms 去抖后 `faults` 出现 8；`FAULT 8/9/10` 分别验证过流/不一致/范围检测。
7. 发送 `SIM 0` 并给 PB0/PB1 加 1.65 V 左右电压，验证双路 ADC 采集与冗余诊断。
8. 断开主机 3 s 以上，确认 `TRQ` 清零并出现 `faults=128`。

## Zazu 运行步骤

### 无界面批量仿真（已执行）

在工程根目录运行：

```powershell
python zazu/run_zazu.py --scenario all
```

脚本会调用 Zazu 自带的 Renode，加载 `build/EPS_VirtualECU.elf`，依次运行
`normal`、`map`、`speed`、`fault`、`detect` 场景，并把遥测、CSV、摘要和固件哈希写入
`zazu/results/`。详细说明见 [Zazu/Renode 运行器](zazu/README.md)，实测数据见
[Zazu 仿真结果](docs/Zazu仿真结果.md)。

### VS Code GUI 方式

1. 在 VS Code 中安装 Zazu Simulator 扩展，新建 STM32F4-Discovery 会话。
2. 加载 `build/EPS_VirtualECU.elf`，启动仿真。
3. 将 USART2 连接到虚拟串口，设置为 460800 8N1。
4. 默认 `SIM=1`，直接发送 `EN 1`、`SPD 40`、`TRQ 5.0` 即可观察遥测；该模式不依赖外部 ADC。
5. 保存串口 CSV 或截图时标注“Zazu 模型在环仿真”，不要与实板测量混写。

## Zazu 与实板边界

- Zazu 中运行的是本工程的简化转向被控对象与 EPS 控制逻辑，结果应标注为“虚拟 ECU / 模型在环仿真”。
- 实板测量需要单独记录：ADC 采样值、UART 遥测、GPIO 波形、电流环阶跃响应、故障注入响应。
- 简历中不要把 Zazu 仿真数据写成实车/台架实测数据。

## 已知限制

- **不是功率级控制器**：目前没有 PWM 输出、相电流采样、温度采样、角度传感器和 CAN；`duty` 只进入模型和遥测，`SIM 0` 也只切换扭矩来源，被控对象仍是 C 模型。
- **Zazu 没有 ADC 模型**：`detect` 场景的传感器范围/不一致是通过测试激励注入的，真实 ADC 采样链仍需实板验证。
- **安全/安保**：`SIM`、`FAULT`、`EN`、`TRQ` 都是无鉴权的 UART 命令；仅用于台架/仿真，不应原样进入车辆。量产版本应把测试注入和 SIM 模式做成编译期开关，并增加 CRC/诊断会话。
- **时钟**：当前用 HSI 16 MHz，460800 波特率在温度范围内余量有限；实板建议改 HSE 8 MHz。
- **IWDG**：仿真未验证复位行为；非法数据停喂狗的路径需要在实板确认。

## 后续可扩展

- 将 `eps_transport.c` 替换为 CAN 传输层（FDCAN 或 bxCAN），保留 `$EPS` 作为调试通道。
- 增加真实电流采样 ADC 通道与 PWM 功率级（TIM1/TIM8 互补 PWM + 死区）。
- 增加角度传感器 ADC 通道或编码器接口、温度 NTC、硬件过流比较器。
- 增加 DTC/NVM、故障快照、UDS 诊断会话和命令 CRC。
- 增加 Plotly/Matplotlib 曲线对比脚本，把 `zazu/results/*_telemetry.csv` 与实板 CSV 对齐。
