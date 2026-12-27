# ESP32-S3 2.16" AMOLED PhoneUI (LVGL v9)

<p align="center">
  <img src="assets/cover_16x9.png" width="100%" alt="ESP32-S3 2.16 AMOLED PhoneUI v1.1.0 沙丘壁纸与烟熏玻璃桌面伴侣" />
</p>

一款运行在 **Waveshare ESP32-S3-Touch-AMOLED-2.16**（`480×480` 方形 AMOLED 触控屏）上的开源桌面伴侣固件，基于 **ESP-IDF 5.5 + LVGL v9** 开发，支持无线/USB 电脑状态监控、BLE HID 蓝牙键盘控制、米家（巴法云 MQTT）远程联动与 TF 卡相框。

---

## v1.1.0 更新亮点

- **全新半透明壁纸 UI**：采用低饱和沙丘山峦壁纸与烟熏蓝半透明毛玻璃卡片（含 CO5300 防黑线刷新优化），兼顾层次感与可读性
- **全套 MiSans 中文字库**：内置更锐利的 `cn_16` / `cn_24` / `gb2312_16` MiSans 字库，数字与中文排版更清爽
- **2×2 外设电量方卡**：第 0 页「我的设备」升级为 2×2 半透明玻璃方卡并配备底部电量进度条
- **HTTP 显存截屏接口**：内置端口 80 的 `/shot.raw` 接口（支持 `?view=` 切换视图），方便局域网抓取 `480×480` RGB565 真机画面
- **开箱即用合并固件**：在 GitHub Releases 直接提供 `v1.1.0` 单文件合并 `.bin`（从 `0x0` 烧录即用）与完整 `.zip` 离线包

---

## 画面展示（480×480 真机显存直出）

| 主仪表盘 | 电脑控制台 | 我的设备 |
| :---: | :---: | :---: |
| <img src="assets/01_dashboard.png" width="240" alt="主仪表盘" /> | <img src="assets/02_console.png" width="240" alt="电脑控制台" /> | <img src="assets/03_devices.png" width="240" alt="我的设备" /> |

| 上拉多任务切换 | 下拉快捷面板（SSID / IP 已脱敏） |
| :---: | :---: |
| <img src="assets/04_multitask.png" width="240" alt="上拉多任务切换" /> | <img src="assets/05_quickpanel.png" width="240" alt="下拉快捷面板" /> |

---

## 核心特性

- **4 页左右滑动桌面 UI**：
  - **第 0 页 · 我的设备**：2×2 半透明玻璃方卡，展示电脑外接蓝牙/USB/音频外设列表及实时电量进度条
  - **第 1 页 · TF 卡相框**：读取 `/sdcard/photos/*.rgb565`，PSRAM 缓存加速切图
  - **第 2 页 · 主仪表盘**：支持通用 JSON 动态指标槽（`s1` / `s2`，如 CPU/内存/磁盘/自定义监控）、电脑负载功率、VPN 链路状态与灵动岛提醒
  - **第 3 页 · 电脑控制台**：媒体播放控制、电源模式切换、电脑静音、显示器开关、一键锁屏/BLE 解锁、快捷截图（`Win+Shift+S`）
- **下拉快捷控制面板**：屏幕亮度调节、电脑音量调节、一键息屏、Wi-Fi 切换、通知历史与 TF 卡容量状态
- **双通道无线/有线数据桥**：支持 USB-Serial-JTAG、局域网 UDP（`3333`/`3334`）以及外网 MQTT 自动切换（按芯片 MAC 自动生成唯一主题）
- **BLE HID 模拟蓝牙键盘**：支持无线锁屏（`Win+L`）、截图（`Win+Shift+S`）、媒体/音量控制与 NVS 加密保存 PIN 自动解锁
- **米家接入（巴法云 MQTT）**：支持在米家 App 控制亮息屏、亮度、锁屏/解锁、静音、切模式等
- **局域网真机截屏**：设备联网后访问 `http://<设备IP>/shot.raw` 可导出当前 `480×480` RGB565 显存原始数据
- **板载硬件全驱动**：CO5300 AMOLED、CST9217 触控、AXP2101 电源管理（电量检测）、PCF85063 RTC、QMI8658 陀螺仪（自动旋转 / 翻转唤醒）
- **开箱即用中文显示**：内置 MiSans 中文字库，且支持从 `/sdcard/fonts/gb2312_16.bin` 或 `/spiffs/gb2312_16.bin` 预加载到 PSRAM

---

## 适配硬件

- 开发板：**Waveshare ESP32-S3-Touch-AMOLED-2.16**
  - MCU：ESP32-S3（16MB Flash + 8MB Octal PSRAM）
  - 屏幕：2.16 英寸 AMOLED，`480×480`，CO5300 QSPI + CST9217 电容触控
  - 传感器：AXP2101 PMU + QMI8658 IMU + PCF85063 RTC + TF 卡槽

---

## 快速烧录与编译

### 方式一：直接烧录预编译固件（推荐）
前往本仓库 **Releases** 下载 `esp32s3-amoled-desk-companion-v1.1.0.bin`，按 `ESP32-S3 | DIO | 80MHz | 16MB` 参数从偏移地址 `0x0` 刷入即可：

```bash
esptool --chip esp32s3 -p COMx -b 460800 write_flash 0x0 esp32s3-amoled-desk-companion-v1.1.0.bin
```

> 单文件合并固件包含 `bootloader`、`partition-table` 与主应用（已内置壁纸与 MiSans 中文字库），首次启动会自动初始化 `storage`（SPIFFS）分区。

### 方式二：源码编译
环境要求：**ESP-IDF v5.5+**

```bash
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

> 可选：如需自定义扩展中文字库，可将 LVGL 二进制字库 `gb2312_16.bin` 放入 `spiffs_data/` 后执行 `idf.py build`，会自动打包进 `storage`（SPIFFS）分区；不放文件也可直接使用主固件自带中文字库。

---

## 运行配置（零硬编码，开箱即用）

### 1. Wi-Fi 配置
参考根目录 [wifi.example.txt](wifi.example.txt)，在 TF 卡根目录创建 `/sdcard/wifi.txt`（支持最多 4 组 Wi-Fi 自动故障切换）：

```text
# 每行一个 Wi-Fi: SSID,密码
Your_SSID,Your_Password
```

> 未配置 Wi-Fi 时，开发板将在串口提示 `No Wi-Fi configured, please create /sdcard/wifi.txt` 并保持离线可正常操作本地 UI。

### 2. 外网 MQTT 中转配置（可选）
默认使用公共 Broker `broker.emqx.io:1883`，开机按芯片 Wi-Fi STA MAC 自动生成唯一 12 位 `chip_id`（可在串口启动日志查看）：
- 订阅状态主题：`phoneui/<chip_id>/state`
- 发布命令主题：`phoneui/<chip_id>/cmd`

如需自建服务器，参考 [mqtt.example.txt](mqtt.example.txt) 在 TF 卡根目录创建 `/sdcard/mqtt.txt` 覆盖 `host`、`port`、`prefix`。

### 3. 巴法云 / 米家接入（可选）
在 TF 卡根目录创建 `/sdcard/bemfa.txt` 写入你的巴法云私钥，或通过数据桥发送 `{"ev":"set_bemfa","uid":"你的私钥"}` 保存至 NVS。

---

## PC 端数据桥与通用 JSON 协议

仓库附带了通用演示脚本 [pc_bridge/pc_bridge_demo.py](pc_bridge/pc_bridge_demo.py)：

```bash
pip install -r pc_bridge/requirements.txt
python pc_bridge/pc_bridge_demo.py
```

### 通用指标槽协议（`s1` / `s2`）
向开发板串口或 UDP `3333` 发送单行 JSON（以 `\n` 结尾），即可动态定制主仪表盘卡片标题、数值、副文本与状态标签：

```json
{
  "t": "23:15",
  "d": "12-10 周四",
  "s1": {"t": "CPU", "v": 42, "v2": 65, "sub": "温度 58°C", "tag": "正常"},
  "s2": {"t": "内存", "v": 71, "sub": "22.8 / 32 GB", "tag": "充裕"},
  "mode": "安静模式",
  "cp": 55.7,
  "vpn": 1,
  "vms": 42
}
```

### 外设电量协议（第 0 页 · 我的设备）
开发板支持显示最多 4 台电脑外接设备的名称、类型与实时电量：
- **电脑端电量来源说明**：Windows 原生无法直接读取大部分 2.4G 接收器键鼠（如 MCHOSE、Rainy 75 等）的电量，截图中的键鼠电量是**在电脑端配合 Battery Hub 等外设电量工具识别后**，再由 PC 数据桥通过以下 JSON 格式推送到开发板：

```json
{
  "dev": [
    {"n": "MCHOSE K7 Ultra", "t": "usb", "b": 67},
    {"n": "Rainy 75", "t": "usb", "b": 100},
    {"n": "Xiaomi Speaker", "t": "au", "b": 40}
  ]
}
```
- `n`：设备名称；`t`：图标类型（`bt` 蓝牙 / `usb` USB 外设 / `mon` 显示器 / `au` 音频设备）；`b`：电量百分比 `0~100`（无电量传 `-1`）。

---

## License

[MIT License](LICENSE)
