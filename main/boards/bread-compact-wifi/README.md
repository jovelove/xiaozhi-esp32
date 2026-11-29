# ZSJ 舵机灯控 · ESP32-S3 面包板

`zsj-servo-lamp` 基于小智固件 `v2.6.0`。对小智说“打开灯”或“关闭灯”，官方后台通过设备连接调用固件内置的 MCP 工具，ESP32-S3 驱动模拟 MG90S 舵机按下单控翘板的一端，然后松开。设备联网后即可使用这两个工具，无需另外部署 MCP 服务。

## 硬件与接线

实测硬件为基础 ESP32-S3 面包板、16 MB Flash、8 MB PSRAM 和 0.91 英寸 SSD1306 OLED（128×32）。舵臂从面板外按动翘板。断电后按线色连接。

| MG90S 导线 | 连接位置 |
| --- | --- |
| 橙色（信号） | ESP32-S3 的 IO14 |
| 红色（正极） | 符合舵机额定电压的独立稳压电源正极 |
| 棕色（地） | 舵机电源负极，并与 ESP32 GND 共地 |

## 构建与烧录

在已激活的 ESP-IDF 环境中，从项目根目录执行以下命令。项目最低支持 v6.0.1，此变体在 `release/v6.1` 上完成构建和实机验证。

```sh
python scripts/build.py bread-compact-wifi --name zsj-servo-lamp --language zh-CN --zip
```

构建产生 `releases/v2.6.0_zsj-servo-lamp.zip`。用当前构建目录直接烧录并查看启动日志时，可运行下列命令，将 `COM7` 换成设备的串口。使用压缩包单独烧录时，解压其中的 `merged-binary.bin`，从地址 `0x0` 写入匹配的 16 MB 设备。

```sh
idf.py -p COM7 flash monitor
```

## 语音指令与舵机位置

| 触发条件 | 设备端入口 | 动作 |
| --- | --- | --- |
| 上电初始化 | `InitializeServoLamp()` | GPIO14 输出 50 Hz PWM，舵臂回到 90° 并保持 |
| “打开灯” | `self.lamp.turn_on({})` | 转到下限 30°，按住 1 秒，再回到 90° |
| “关闭灯” | `self.lamp.turn_off({})` | 转到上限 160°，按住 1 秒，再回到 90° |

角度沿用参考项目 `ESP32-S3-WROOM_lightControl` 已校准的安装方向。换用不同支架时，可调整 `SERVO_LAMP_ON_DEGREES`、`SERVO_LAMP_CENTER_DEGREES` 和 `SERVO_LAMP_OFF_DEGREES`，重新构建后先检查舵臂空载行程。[板级引脚与角度配置](config.h)

## 代码如何执行一次开灯动作

1. 构建变体启用 `CONFIG_BREAD_COMPACT_WIFI_SERVO_LAMP`。基础板在 `InitializeTools()` 中初始化舵机并注册两个灯控工具。启动日志中的 `SKU=zsj-servo-lamp` 可用于确认烧录的变体。[构建配置](config.json) · [板级初始化](compact_wifi_board.cc)
2. 收到开灯调用后，回调把目标角度 30° 通知给 FreeRTOS 舵机任务，并立即返回“已接受开灯动作”。舵机任务独立计时，因此按压期间语音主循环仍可处理消息。灯具没有状态传感器，工具返回值表示指令已接收。
3. 舵机任务把角度按 ESP32Servo 的 0–180° 到 544–2400 µs 映射换算成 10 位占空比。它调用 `ledc_set_duty()` 和 `ledc_update_duty()` 更新 GPIO14，使用 LEDC 低速定时器 2、通道 2。两次调用均成功后，串口打印目标角度和占空比。[舵机驱动与工具回调](servo_lamp.h)
4. 按压 1 秒后，任务恢复 90° PWM，并留出 300 ms 回程时间。动作期间若连续收到多个指令，待执行目标会被最新指令覆盖，当前动作仍会完成。

## 实机验证与排查

实机已验证上电回中、语音开灯和关灯，现场确认两条指令分别使灯亮起和熄灭。下列串口记录对应一次开灯和随后的一次关灯，每组的第二行约在第一行之后 1 秒出现。

```text
ServoLamp: GPIO14 PWM set to 30 degrees (duty 43/1024)
ServoLamp: GPIO14 PWM set to 90 degrees (duty 75/1024)
ServoLamp: GPIO14 PWM set to 160 degrees (duty 112/1024)
ServoLamp: GPIO14 PWM set to 90 degrees (duty 75/1024)
```

若后台显示工具调用但舵机停在中位，先检查启动日志中两个灯控工具的注册记录，再检查发出指令时的 `ServoLamp` 日志。早期实现使用的 `ledc_set_duty_and_update()` 在 ESP-IDF 6.1 中依赖 LEDC 渐变服务，导致设备可以上电回中，却无法按指令转动。当前实现直接设置并更新占空比。若日志已出现目标角度和回中记录，继续检查舵机供电、共地、信号线和舵臂行程。
