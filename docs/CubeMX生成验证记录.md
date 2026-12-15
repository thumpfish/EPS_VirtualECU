# CubeMX 生成验证记录

> 目的：确认 `.ioc` 能被 STM32CubeMX 6.1.2 正确加载和生成，且重新生成不会破坏 `App/`、不会产生重复初始化/重复 hook。

## 1. 环境

| 项目 | 值 |
|---|---|
| CubeMX | STM32CubeMX 6.1.2 |
| MCU | STM32F407VGTx |
| 工程 | `EPS_VirtualECU` |
| 工具链 | Makefile / GNU Make |
| 应用层 | `App/Inc`、`App/Src` |

## 2. 验证方法

不要直接在原工程上做“复制后生成”的实验。CubeMX 会读取 `.mxproject` 中的绝对路径；如果复制了工程但没有改 `.mxproject`，它可能把原工程的 `Core/Src` 当成输出目录处理。

推荐流程：

1. 复制工程到临时目录（排除 `build/`）。
2. 把临时目录 `.mxproject` 中所有原工程绝对路径替换为临时目录路径。
3. 在临时目录执行 CubeMX CLI：

```text
config load <临时目录>\EPS_VirtualECU.ioc
project generate
exit
```

4. 比较临时目录与原工程的 `Core/Src`、`Core/Inc`、`.ioc`。
5. 再构建临时目录或原工程，确认无重复符号/重复宏。

## 3. 本次结果

验证日期：2026-10-23  
验证方式：CubeMX CLI，临时副本 + `.mxproject` 路径修正

以下文件在重新生成后与当前工程**逐字节一致**：

- `Core/Src/main.c`
- `Core/Src/freertos.c`
- `Core/Src/stm32f4xx_hal_msp.c`
- `Core/Src/stm32f4xx_it.c`
- `Core/Src/stm32f4xx_hal_timebase_tim.c`
- `Core/Inc/main.h`
- `Core/Inc/FreeRTOSConfig.h`
- `Core/Inc/stm32f4xx_it.h`
- `EPS_VirtualECU.ioc`

重复项检查结果：

| 检查项 | 结果 |
|---|---|
| `main.h` 中 `BTN_FAULT_Pin` 定义数量 | 1 |
| `stm32f4xx_hal_msp.c` 中 `hdma_adc1` extern 数量 | 1 |
| `freertos.c` 中 idle hook 出现次数 | 2（1 个原型 + 1 个定义） |
| `freertos.c` 中 malloc-failed hook 出现次数 | 2（1 个原型 + 1 个定义） |
| `freertos.c` 中 stack-overflow hook 出现次数 | 2（1 个原型 + 1 个定义） |
| `main.c` 中 `MX_DMA_Init` 出现次数 | 3（原型 + 调用 + 定义） |
| `main.c` 中 `MX_TIM3_Init` 出现次数 | 3（原型 + 调用 + 定义） |

构建与测试：

- `arm-none-eabi-gcc 16.2.0` 构建通过。
- `python tests/eps_model_test.py`：5/5 通过。

## 4. CubeMX 6.1.2 日志中的已知警告

生成日志中可能出现：

```text
[WARN] FreeRTOS:980 - Null or empty value: should not occur! (nothing added to the table)
[WARN] IPConfigManager:2967 - IP not found : TIM
[WARN] CodeGenerator:3177 - IP not found : null
```

当前判断：

- 这些警告来自 CubeMX 对 FreeRTOS 任务表和 HAL timebase（TIM7）的内部解析，不是编译/链接错误。
- 本次重新生成后，`Core/Src`、`Core/Inc`、`.ioc` 与当前工程一致，构建和 host 测试通过。
- 因此当前按“非阻塞警告”处理；如果后续升级 CubeMX 后生成结果发生变化，再逐项排查。

## 5. 注意事项

- 自定义代码必须放在 `USER CODE BEGIN/END` 段内；否则重新生成会被覆盖。
- `App/` 不在 CubeMX 生成范围内，重新生成不会修改它。
- `freertos.c` 的三个 hook 已经放在对应的 `USER CODE BEGIN 2/4/5` 段内，重新生成不会重复定义。
- GPIO 标签宏由 CubeMX 在 `main.h` 的 `Private defines` 中生成，不要把这些宏再手工写进 `USER CODE` 段，否则会重复。
- `hdma_adc1` 的 `extern` 由 CubeMX 生成在 `stm32f4xx_hal_msp.c` 中，不要再在 `USER CODE Includes` 段重复声明。
- 重新生成后检查 `Makefile` 是否仍包含：
  - `App/Src/eps_app.c` 等应用源文件
  - `-IApp/Inc`
  - Windows 下可用的 `make clean` 分支

## 6. 2026-10-25 后续说明

- 本轮改进只修改 `App/`、`tests/`、`docs/`、`zazu/` 和 `README.md`，`Core/`、
  `.ioc`、`Makefile` 未改；上面 2026-10-23 的逐字节一致性结论仍然成立。
- 本文第 3 节的 `5/5` 是当时的历史记录；后续 Host 测试增加到 **7/7**，
  新增两条传感器映射用例。详见 [改进记录](改进记录.md)。
- `Core/Inc/FreeRTOSConfig.h` 中的 `configENABLE_FPU=0` 保持不变（CubeMX
  生成项，CM4F port 实际会保存 FPU 上下文）；不要在 `USER CODE` 外手工改，
  否则重新生成会被覆盖。
