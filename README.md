# Vanguard Task 1 — STM32F103C8T6 + FreeRTOS 基础任务框架

Vanguard 战队考核任务 **Task1** 的最小可运行工程：在 STM32F103C8T6 上用 STM32CubeMX 生成 HAL 骨架，接入 FreeRTOS 内核，并把 HAL 时基从 SysTick 迁到 TIM4，最后用一个 LED 周期任务证明调度器正常工作。

> 定位说明：这是一个**考核用的最小验证工程**，不是产品固件。当前只有 1 个用户任务，串口只做了初始化、没有收发逻辑。

---

## 硬件与工具链

| 项目 | 配置 |
| --- | --- |
| MCU | STM32F103C8T6（Cortex-M3，64 KB Flash / 20 KB SRAM，LQFP48） |
| 板卡 | 自定义板（CubeMX 中 `board=custom`） |
| 外部晶振 | HSE 8 MHz（PD0 / PD1） |
| 系统主频 | 72 MHz（HSE 8 MHz × PLL9，AHB 72 / APB1 36 / APB2 72） |
| RTOS | FreeRTOS Kernel **V11.1.0**，`heap_4`，抢占式调度 |
| 生成工具 | STM32CubeMX 6.15.0，固件包 STM32Cube FW_F1 V1.8.7 |
| 工具链 | STM32CubeIDE / MCU ARM GCC |
| 调试接口 | SWD（PA13 = SWDIO，PA14 = SWCLK） |
| 串口 | USART2，PA2 = TX / PA3 = RX，115200 8-N-1 |

---

## 1. 项目解决什么问题

裸机 `while(1)` 轮询写法在考核任务里会遇到两个具体障碍：

1. **多任务无法并行**：一旦加入按键扫描、串口收发、电机控制，轮询结构会把各功能耦合在一起，任何一个 `HAL_Delay` 都会拖死其他逻辑。
2. **HAL 与 RTOS 争抢 SysTick**：FreeRTOS 启动后 SysTick 归内核调度使用，而 STM32 HAL 默认也用 SysTick 做 1 ms 时基，两者直接冲突，`HAL_Delay` 会失效或时序漂移。

本项目把这两件事一次性解决，给出一个「能编译、能烧录、现象可验证、可继续叠加任务」的骨架：

- 时钟、GPIO、串口由 CubeMX 生成，保持 HAL 规范结构，用户代码只写在 `USER CODE` 区块内，重新生成不丢代码；
- HAL 时基改由 **TIM4** 提供 1 ms 中断，SysTick 完整让给 FreeRTOS；
- 内核跑起来后创建一个 LED 任务，用 1 Hz 闪烁作为「系统活着且调度正常」的可视证据。

后续的 Task2、Task3 可以直接在这个骨架上加任务，不必再处理移植问题。

---

## 2. 主要功能

| 功能 | 代码位置 | 说明 |
| --- | --- | --- |
| 72 MHz 时钟初始化 | `Core/Src/main.c` → `SystemClock_Config()` | HSE 8 MHz 经 PLL×9 → 72 MHz，Flash 等待周期 2 |
| HAL 时基迁移到 TIM4 | `Core/Src/stm32f1xx_hal_timebase_tim.c` + `Core/Src/main.c` | `HAL_InitTick()` 用 TIM4 产生 1 ms 中断；`TIM4_IRQHandler` → `HAL_TIM_IRQHandler()` → `HAL_TIM_PeriodElapsedCallback()` 里调 `HAL_IncTick()`；TIM4 中断优先级 15 |
| FreeRTOS 启动 | `Core/Src/main.c` → `USER CODE BEGIN 2` | `xTaskCreate(vLED_GREENTask, "LED_GREEN", 128, NULL, 1, NULL)` → `vTaskStartScheduler()` |
| LED 闪烁任务 | `Task/Src/led_task.c` | 死循环中 PA7 置高 → 延时 500 ms → 置低 → 延时 500 ms |
| 三色 LED GPIO 初始化 | `Core/Src/main.c` → `MX_GPIO_Init()` | PA6（蓝）、PA7（绿）、PB0（红）推挽输出、无上下拉、低速，上电默认输出低 |
| 调试串口初始化 | `Core/Src/main.c` → `MX_USART2_UART_Init()` | 115200 8-N-1，无硬件流控。**仅初始化，当前代码未发送/接收任何数据** |

### FreeRTOS 关键配置（`Core/Inc/FreeRTOSConfig.h`）

| 宏 | 值 | 含义 |
| --- | --- | --- |
| `configCPU_CLOCK_HZ` | 72 000 000 | 内核时钟 |
| `configTICK_RATE_HZ` | 100 | 1 个 tick = 10 ms，`pdMS_TO_TICKS(500)` = 50 |
| `configMAX_PRIORITIES` | 5 | 可用优先级 0–4，LED 任务用 1 |
| `configMINIMAL_STACK_SIZE` | 128 words | 512 B |
| `configTOTAL_HEAP_SIZE` | 4096 B | 总堆 4 KB（`heap_4`） |
| `configUSE_PREEMPTION` | 1 | 抢占式调度 |
| `configUSE_TIMERS` | 1 | 启用软件定时器任务（优先级 4、栈 128 words） |
| `configMAX_SYSCALL_INTERRUPT_PRIORITY` | `5 << 4` | 优先级数值 ≥ 5 的中断才允许调 FreeRTOS API |
| `configCHECK_FOR_STACK_OVERFLOW` | 0 | **栈溢出检测关闭**，调试期建议临时改为 2 |

> **中断向量走的是 Direct Routing**：`Core/Startup/startup_stm32f103c8tx.s` 里 SVCall / PendSV / SysTick 三个向量已直接指向 `FreeRTOS/Src/port.c` 的 `vPortSVCHandler` / `xPortPendSVHandler` / `xPortSysTickHandler`，没有使用 `#define` 重映射。因此 `stm32f1xx_it.c` 里那个空的 `SysTick_Handler()` 实际上**永远不会被调用**，别往里加 HAL 计时代码。

### 启动流程

```mermaid
flowchart TD
    A[上电 / 复位] --> B["HAL_Init()<br/>首次配置 TIM4 1 ms 时基"]
    B --> C["SystemClock_Config()<br/>HSE 8 MHz × 9 = 72 MHz"]
    C --> D["MX_GPIO_Init()<br/>PA6 / PA7 / PB0 推挽输出，默认低"]
    D --> E["MX_USART2_UART_Init()<br/>115200 8-N-1"]
    E --> F["xTaskCreate(vLED_GREENTask)<br/>优先级 1，栈 128 words"]
    F --> G["vTaskStartScheduler()<br/>SysTick 交给内核，TIM4 继续供 HAL 计时"]
    G --> H["空闲任务 + 定时器任务 + LED 任务并发运行"]
    H --> I["LED 任务：PA7 高 500 ms / 低 500 ms 循环"]
```

### 目录结构

```
Vanguard_Task/
├── .gitignore                # 排除 Debug/ 构建产物与二进制文件
├── README.md
└── Task1/                    # CubeIDE 工程根（.project 在这一层）
    ├── Task1.ioc             # CubeMX 工程配置
    ├── .cproject / .project  # CubeIDE 工程文件
    ├── STM32F103C8TX_FLASH.ld# 链接脚本
    ├── Core/
    │   ├── Inc/              # main.h、FreeRTOSConfig.h、HAL 配置
    │   └── Src/              # main.c、中断、时基、系统初始化
    ├── Drivers/              # CMSIS + STM32F1xx HAL 驱动
    ├── FreeRTOS/             # Inc/ + Src/（含 heap_4.c）
    └── Task/
        ├── Inc/led_task.h
        └── Src/led_task.c    # 唯一的用户任务
```

---

## 3. 安装方法

### 前置条件

- **STM32CubeIDE**（工程由 CubeMX 6.15.0 生成；版本过旧可能无法识别该工程格式，建议用与固件包同期或更新的版本）
- **ST-Link 驱动**（ST-Link V2 / 板载 ST-Link 均可），如需单独烧录可装 STM32CubeProgrammer
- 目标板具备 8 MHz HSE 晶振（此工程依赖外部晶振，无晶振会启动失败，见文末常见问题）

### 获取代码

```bash
git clone https://github.com/FrzN2008/Vanguard_Task.git
cd Vanguard_Task
```

### 导入工程

1. CubeIDE 菜单 **File → Open Projects from File System…**
2. Import source 选择 **`Vanguard_Task/Task1`** 目录（注意：选 `Task1`，不是仓库根目录，`.project` 在这一层）
3. Finish，等待索引完成
4. 若提示固件包缺失：**Help → Manage Embedded Software Packages** 安装 *STM32Cube FW_F1 V1.8.7*，或允许 CubeMX 迁移到本机已有版本（迁移可能改动 HAL 文件，介意就用 1.8.7）
5. **Project → Build Project**（默认 Debug 配置）

> 仓库里**不含 `Debug/` 目录**：`.gitignore` 已排除全部编译产物（`.elf`、`.map`、`.o`、`.d` 等，共约 17 MB）。克隆后第一次必须自己在 IDE 里编译，才会生成 `Debug/Task1.elf`。

---

## 4. 使用方法

### 接线

| 信号 | MCU 引脚 | 接到 |
| --- | --- | --- |
| 3V3 | 3.3V | ST-Link 3.3V（或独立供电，务必共地） |
| GND | GND | ST-Link GND |
| SWDIO | PA13 | ST-Link SWDIO |
| SWCLK | PA14 | ST-Link SWCLK |
| 绿色 LED | PA7 | LED 阳极（代码按**高电平点亮**假设，若板上为低电平点亮则现象相反） |
| 蓝色 LED | PA6 | 本版本不使用，保持低电平 |
| 红色 LED | PB0 | 本版本不使用，保持低电平 |
| 串口 TX | PA2 | USB-TTL 模块 RX（当前无数据输出） |

### 编译与烧录

1. `Project → Build Project`，确认 0 error
2. 点击工具栏 **Debug**（或右键工程 → Debug As → STM32 C/C++ Application），工程自带启动配置 `Task1 Debug.launch`
3. 首次下载会提示切换固件 / 选择调试探头，按板子实际情况选 ST-Link
4. 下载完成后点 **Resume（F8）** 让程序全速运行

### 预期现象

上电或复位后约几十毫秒内，**PA7 上的绿色 LED 以 1 Hz 闪烁**（亮 0.5 s、灭 0.5 s），PA6 / PB0 全程不亮。LED 一旦稳定闪烁，说明时钟、TIM4 时基、FreeRTOS 调度三者都正常。

### 修改闪烁周期

编辑 `Task/Src/led_task.c` 中的两个 `pdMS_TO_TICKS(500)`：

```c
HAL_GPIO_WritePin(LED_GREEN_GPIO_Port, LED_GREEN_Pin, GPIO_PIN_SET);
vTaskDelay(pdMS_TO_TICKS(500));   // 亮的时间，改小 = 闪得更快
HAL_GPIO_WritePin(LED_GREEN_GPIO_Port, LED_GREEN_Pin, GPIO_PIN_RESET);
vTaskDelay(pdMS_TO_TICKS(500));   // 灭的时间
```

注意 tick 为 100 Hz，1 tick = 10 ms，因此延时值会被取整到 10 ms 的整数倍。

### 新增一个任务

1. 在 `Task/Inc` 新建头文件、`Task/Src` 新建源文件（`Task` 已是工程源码目录，`Task/Inc` 已在 include path 中，无需改工程配置）
2. 在 `Core/Src/main.c` 的 `/* USER CODE BEGIN Includes */` 中包含头文件
3. 在 `/* USER CODE BEGIN 2 */` 中、`vTaskStartScheduler()` **之前**调用 `xTaskCreate(...)`
4. 任务体必须是死循环，且用 `vTaskDelay` / `vTaskDelayUntil` 让出 CPU

> 堆只有 4 KB，已被空闲任务、定时器任务、LED 任务占去一半左右，实际大约还能再加 3 个 128 words 栈的任务。再加任务请同步调大 `configTOTAL_HEAP_SIZE`。

### 使用约束

- **不要在任务里用 `HAL_Delay()`**：它是阻塞忙等，会占满 CPU、拖垮其他任务，任务延时请用 `vTaskDelay()`。
- **不要占用 TIM4**：它已经是 HAL 的 1 ms 时基，另做定时器请换 TIM2/TIM3。
- 中断里调 FreeRTOS API 时，该中断优先级数值必须 ≥ 5（`configMAX_SYSCALL_INTERRUPT_PRIORITY = 5 << 4`），否则会破坏内核临界区。
- `configASSERT` **已开启**（断言失败时关中断并死循环，调试器可直接停在出错行）；但栈溢出检测（`configCHECK_FOR_STACK_OVERFLOW`）仍为 0，压测阶段建议改成 2 并实现 `vApplicationStackOverflowHook`。

---

## 5. 输入输出示例

### 输入

本版本没有外部输入信号，唯一的「输入」是供电与下载：

| 输入 | 说明 |
| --- | --- |
| 3.3 V 供电 | 板子与 ST-Link 共地 |
| SWD 下载 | 烧录 `Debug/Task1.elf`，复位后自动运行 |
| 外部信号 | 无（未接按键、未开串口接收、无 ADC） |

### 输出

| 输出 | 引脚 | 电平 / 时序 |
| --- | --- | --- |
| 绿色 LED 驱动 | PA7 | 3.3 V 保持 500 ms → 0 V 保持 500 ms，周期 1000 ms，占空比 50%，频率 1 Hz |
| 蓝色 LED 驱动 | PA6 | 恒定 0 V（初始化后不再操作） |
| 红色 LED 驱动 | PB0 | 恒定 0 V（初始化后不再操作） |
| USART2 TX | PA2 | 无数据（串口已初始化但未使用） |

### 时序波形

```
     |           |           |           |           |           |
     0         250         500         750        1000        1250  t / ms
PA7  ‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾\_______________________/‾‾‾‾‾‾‾‾‾‾‾‾‾‾
     亮                       灭                       亮
```

### 时序对照表

| 时刻 t (ms) | 任务动作 | PA7 电平 | 现象 |
| --- | --- | --- | --- |
| 0（任务首次被调度） | `HAL_GPIO_WritePin(..., SET)` | 高 | LED 亮 |
| 0 – 500 | `vTaskDelay(50 ticks)`，任务挂起 | 高 | LED 保持亮，CPU 让给其他任务 |
| 500 | 延时到期，`HAL_GPIO_WritePin(..., RESET)` | 低 | LED 灭 |
| 500 – 1000 | 再次延时 50 ticks | 低 | LED 保持灭 |
| 1000 | 循环回到第一步 | 高 | 重新点亮 |

### 串口输出示例

**当前版本无串口输出**。若要增加调试打印，需要自己完成重定向，例如在 `Core/Src` 中实现 `_write()` 或 `fputc()` 调用 `HAL_UART_Transmit(&huart2, ...)`，串口参数固定为 115200 8-N-1；打印浮点数时需在链接器 Miscellaneous 中加 `-u _printf_float`（newlib-nano 默认裁剪了浮点格式化）。另外 `configUSE_NEWLIB_REENTRANT` 为 0，newlib 不是每任务独立重入的，多个任务同时 `printf` 可能输出交错，建议只在一个任务里打印或自行加互斥。串口接好后应能看到类似输出：

```
[LED] task started
[LED] PA7 -> HIGH
[LED] PA7 -> LOW
```

（上例是重定向完成后才会有的效果，不属于当前代码行为。）

---

## 常见问题

**LED 完全不闪，程序像是卡住**
最可能是 HSE 没起振。`SystemClock_Config()` 中 `HAL_RCC_OscConfig()` 失败会进 `Error_Handler()` 的 `__disable_irq(); while(1);` 死循环，现象就是全灭不动。检查：板上是否焊了 8 MHz 晶振、负载电容是否匹配；用 CubeMX 临时改成 HSI 也能快速验证。

**LED 闪得明显偏慢或偏快**
确认 `SystemClock_Config()` 实际跑在 72 MHz（Debug 里看 `SystemCoreClock`），以及 `configTICK_RATE_HZ` 仍是 100。若改过 tick 频率，`pdMS_TO_TICKS()` 会自动换算，无需改延时数值。

**导入后一堆红叉、找不到 `led_task.h`**
多半是把仓库根目录当成工程导入了。`.project` 在 `Task1/` 内，请重新用 **Open Projects from File System** 选 `Vanguard_Task/Task1`。

**加了任务后一启动就进 HardFault**
优先查堆是否够用（`configTOTAL_HEAP_SIZE`）和任务栈是否溢出（把 `configCHECK_FOR_STACK_OVERFLOW` 改为 2，并实现 `vApplicationStackOverflowHook`）。

---

## 参考

- STM32F103C8T6 数据手册 / 参考手册 RM0008
- FreeRTOS Kernel V11.1.0 官方文档：https://www.freertos.org/
- STM32CubeMX / STM32CubeIDE 用户手册
