# ESP32S3多功能健康监测手表（OneNET / 颐护智联局域网版）

> **🚀 新增《颐护智联》局域网 EMQX + FastAPI + 移动端/驾驶舱扩展**
>
> 本仓库现已同时支持 **局域网私有化部署（EMQX + Python FastAPI + AI 个人基线 + 家庭网关联动 + 移动端原型）**：
> - 硬件原理图 / PCB / BOM 工程（嘉立创 EDA）：见 [`hardware/`](hardware/)（含 `原理图PCB.epro2` 与 `BOM.xlsx`）
> - 软件侧后端与接口启动说明：见 [`backend/README.md`](backend/README.md)
> - Uni-app 唯一移动端前端工程：见 [`app-uniapp/README.md`](app-uniapp/README.md)
> - MQTT / REST / WebSocket 联调协议文档：见 [`docs/PROTOCOL_AND_API.md`](docs/PROTOCOL_AND_API.md)
> - 工程级架构认知手册（HTML）：见 [`MyESP32S3Watch_Architecture.html`](MyESP32S3Watch_Architecture.html)
>
> 以下为原有 ESP32-S3 腕表硬件、固件编译与 OneNET 接入说明。

一块基于 ESP32-S3 的多功能健康监测手表：采集心率、血氧、体温、步数、姿态等数据，通过 WiFi 直连 **OneNET 物联网平台**（或切换至本地 **EMQX**），再用纯前端网页或自研 APP 做实时看板、阈值设置、壁纸更换和固件升级。

> 健康数据仅用于日常趋势参考，**不是医疗设备**，不能用于诊断或用药决策。
>
> 源码中的产品 ID、accessKey、设备密钥均为空值/占位符；运行前需按「OneNET 云端配置」填写实际凭据。
>
> 想改代码、发版、排错：看 [`AI_Read.md`](AI_Read.md)，那里有完整的架构、算法、上云与踩坑记录。本文件只讲「怎么用起来」。

---

## 功能一览

| 分类 | 内容 |
|---|---|
| 体征测量 | 心率、血氧（MAX30102 PPG，可选 MAX30101 绿光）、体表温度/湿度（AHT20）、血压（由心率经验估算）、血糖（占位，无传感器时不显示数值） |
| 日常功能 | 时间/日期（RX8130CE 掉电走时）、计步、睡眠分期、天气（open-meteo 7 天预报）、跌倒检测与蜂鸣报警、无源蜂鸣器音乐、小电视动画、自定义壁纸 |
| 上云 | WiFi STA（5 组账号自动轮换）、MQTT 直连 OneNET、5 秒周期属性上报、云端/网页下发属性设置 |
| 网页 | 设备管理台、每块表的实时看板、11 项报警阈值、上传间隔、息屏时间、推送文字、壁纸/小电视、固件升级 |
| OTA | OneNET fuse-ota 远程升级，A/B 双分区 + 启动失败自动回滚 |
| 低功耗 | 自动息屏、面板休眠、睡前低功耗模式（降频 + light sleep）、触摸/按键唤醒 |

---

## 系统架构

```text
        ┌──────────────────────────┐
        │  ESP32-S3 手表（固件）    │
        │  PPG / AHT20 / MPU6050   │
        │  LVGL 界面 + 本地网页服务 │
        └────────────┬─────────────┘
                     │ WiFi + MQTT（1883）
                     │ $sys/{pid}/{dev}/thing/property/post
                     ▼
        ┌──────────────────────────┐
        │      OneNET 物联网平台    │
        │  物模型 / 属性存储 / OTA  │
        └────────────┬─────────────┘
                     │ HTTPS（iot-api.heclouds.com）
                     ▼
        ┌──────────────────────────┐
        │  网页（手机/电脑浏览器）  │
        │  管理台 + 设备页 + 壁纸库 │
        └──────────────────────────┘
```

- **上行**：手表把属性打包成 OneJson，发到 `$sys/{产品ID}/{设备名}/thing/property/post`；
- **下行**：网页调用 OneNET HTTP API 写属性，平台通过 `.../thing/property/set` 推给手表，手表执行后回 `set_reply`，并在下一次上报里带回新值；
- **网页不直连手表**：所有数据都经 OneNET 中转，所以手机用 4G 也能看，不要求同一局域网。

---

## 硬件

| 部件 | 型号 / 接口 | 说明 |
|---|---|---|
| 主控 | ESP32-S3 | 16MB Flash、8MB PSRAM（Octal），240MHz |
| 屏幕 | ST7789，240×280 | SPI，含 +20 行硬件偏移（已在驱动里处理） |
| 触摸 | CST816 | I2C 地址 `0x15`，支持点按/滑动/长按 |
| PPG | MAX30102（默认）/ MAX30101 | I2C 地址 `0x57`；30101 多一颗绿光 LED，改宏即可切换 |
| 温湿度 | AHT20 | I2C，体表温度与湿度 |
| 六轴 | MPU6050 | 计步、姿态、跌倒检测（±2g，50Hz 采样） |
| RTC | RX8130CE | 独立 I2C 总线 IO10/IO11，地址 `0x32`，掉电走时 |
| 蜂鸣器 | GPIO15 | LEDC 2500Hz，无源蜂鸣器（报警、提示音、音乐） |
| 电池检测 | GPIO7（ADC1_CH6） | 200K/100K 分压，分压比 3 |
| 主 I2C | SCL=GPIO4，SDA=GPIO5 | 100kHz，所有传感器共用（`hw_i2c`） |

> 这份固件是按**这块板**写的，不是「任意 ESP32 都能跑」的通用程序。硬件不是同款时，至少要先改 `main/Inc/hw_i2c.h`（I2C 用 GPIO4/5）、`buzzer.h`（GPIO15）、`battery.h`（GPIO7）、`lcd_init.c`（ST7789 时序）和各传感器地址，否则烧上去不会正常显示。

---

## 快速开始

### 1. 环境

- **ESP-IDF 5.5.5**（5.5.x 均可），目标 `esp32s3`
- Python 3、CMake、Ninja（IDF 安装器自带）
- 串口驱动（USB-Serial/JTAG，设备管理器里能看到 COMx）

Windows PowerShell 下激活环境：

```powershell
. "C:\Espressif\tools\Microsoft.v5.5.5.PowerShell_profile.ps1"
```

### 2. 编译烧录

```bash
idf.py set-target esp32s3      # 第一次，或换芯片型号时
idf.py build
idf.py -p COM19 flash monitor  # COM 号按实际端口替换
```

> **只想更新固件代码时用 `idf.py app-flash`**。`idf.py flash` 会连 `storage` 分区一起重写，
> 里面存着自定义壁纸和小电视播放列表，会被恢复成出厂那一张。

### 3. 首次开机

1. 手表进「设置 → 网络配置」，扫描并连接 2.4G WiFi（最多存 5 组，连不上会自动换下一组）；
2. 连上后屏幕/串口会打印 `http://<手表IP>/`，同一 WiFi 下手机浏览器可打开这个地址直接换壁纸；
3. 打开 `web/index.html`；如果 `config.js` 还是占位符，进设备页点右上角 **⚙ 连接设置**，填一次产品 ID / 设备名 / accessKey 即可（只存在这个浏览器里）。

> 齿轮里改的是「这个浏览器怎么访问 OneNET」，**不会改手表固件**。手表能不能上线，还是看 `device_config.h` 有没有烧对。换浏览器、换手机、开无痕窗口都要重新填一次。

---

## OneNET 云端配置

### 1. 创建产品

控制台 → 产品开发 → 创建产品：

| 项 | 选择 |
|---|---|
| 接入协议 | MQTT |
| 数据格式 | OneJson / 物模型 |
| 联网方式 | WiFi |
| 节点类型 | 直连设备 |

### 2. 导入物模型

> **导入前先把 `onenet_thingmodel.json` 里的 `"productId": "YOUR_PRODUCT_ID"` 改成实际产品 ID，或直接删掉这一行**，否则导入会失败。

产品详情 → 物模型 → 导入改好的 `onenet_thingmodel.json`。共 **34 项属性**，分三类：

- **上报值**：`heart_rate`、`spo2`、`body_temp`、`body_humidity`、`step_count`、`sleep_minutes`、`deep_sleep_minutes`、`systolic_pressure`、`diastolic_pressure`、`blood_glucose`、`battery_percent` 等；
- **可下发设置**：`hr_high/hr_low`、`spo2_low`、`sbp_high/sbp_low`、`dbp_high/dbp_low`、`temp_high/temp_low`、`bs_high/bs_low`、`hr_max/hr_min`、`hr_smooth`、`contact_dc`、`green_drive`（灯光强度）、`blank_sec`、`touch_wake`；
- **控制类**：`message`（推送文字）、`ota_cmd`（检查/开始升级）、`ota_state`、`ota_url`（壁纸直链）。

> `identifier` 必须和固件里的一致，改名字只能改 `name`（显示名），不要改 `identifier`。

### 3. 添加设备

一块表一个设备，记下每块表的：

- **设备名称**（同时是 MQTT clientId 和 OTA 路径的一段）
- **设备密钥**（MQTT 鉴权用，不是产品 accessKey）

四个值别搞混：

| 值 | 在哪拿 | 给谁用 |
|---|---|---|
| 产品 ID | 产品列表 / 产品详情 | 固件 + 网页 |
| 产品 accessKey | 产品详情 → 访问密钥 | 固件 OTA + 网页 API |
| 设备名称 | 设备列表 | 固件 + 网页 |
| 设备密钥 | 设备详情 → 设备密钥 | 固件 MQTT |

> **产品 accessKey ≠ 设备密钥**。前者产品级、同产品所有表共用；后者每块表独立。填反了会一直 `bad username or password` 或 `10403 invalid authorization`。

### 4. 填两处配置

| 文件 | 填什么 |
|---|---|
| `main/Inc/device_config.h` | A 段：`IOT_PRODUCT_ID`、`IOT_PRODUCT_ACCESS_KEY`；B 段：`IOT_DEVICE_NAME`、`IOT_DEVICE_KEY`（烧哪块留哪组） |
| `web/config.js` | `product.pid`、`product.key`、`devices` 数组（单块表也可以不改，直接在设备页 ⚙ 里填） |

单块表可以**只改 `device_config.h`**：网页直接打开设备页，用右上角 ⚙ 填一次产品 ID / 设备名 / accessKey，`config.js` 可以不动。要让管理台列出多块表、或把网页发给别人，再改 `config.js` 的 `devices`。

`main/Inc/platform_config.h` 里是 `mqtts.heclouds.com:1883` 和 `iot-api.heclouds.com`，**换账号也不用改**。

### 5. 重新编译烧录

改的是编译期常量，必须 `idf.py build app-flash` 才生效；WiFi 存在 NVS 里，不用重配，也不用 `erase-flash`。

---

## 数据链路

### MQTT 主题

| 方向 | 主题 |
|---|---|
| 手表上报 | `$sys/{产品ID}/{设备名}/thing/property/post` |
| 平台下发设置 | `$sys/{产品ID}/{设备名}/thing/property/set` |
| 手表应答 | `.../thing/property/set_reply` |
| 上报回执 | `.../thing/property/post/reply` |

### 上报格式

```json
{
  "id": "123",
  "version": "1.0",
  "params": {
    "heart_rate": { "value": 72 },
    "spo2":       { "value": 98 },
    "body_temp":  { "value": 36.4 },
    "step_count": { "value": 1532 }
  }
}
```

- 默认 **5 秒**上报一次，网页「设备设置 → 上传间隔」可改大省流量（存 NVS）；
- 网页下发设置后会立即唤醒上报任务，正常 1~2 秒就能在云端看到新值；
- 连接使用 **1883 明文端口**（未启用 TLS）。如果要放到公网长期运行，建议改 8883 + 证书校验。

---

## 固件要点

### 传感器二选一

`main/Inc/max30102.h`：

```c
#define MAX30101_USE_GREEN  0   /* 0=MAX30102（红+红外），1=MAX30101（绿光） */
```

- 当前生产配置是 **0（MAX30102）**；绿光路径已验证可用，但绿光 LED 需要 4.5~5.5V 供电，模块只接 3.3V 时不亮；
- 只能写 `0` 或 `1`，写别的会编译报错（预处理器里「非 0 即真」，写 2 会误走绿光分支）；
- 两套采集与心率算法用 `#if / #else` 严格隔离，改宏只影响对应那一套；
- 绿光模式：心率走绿光（SNR 高、出数快），血氧仍用红+红外；「灯光强度」控制绿光；
- 红光模式：心率走红外峰值 + 自相关，「灯光强度」同时调红光和红外（保住血氧 R 比值）。

### 信号质量

- **自动增益**：红外原始值 > 120000 持续约 0.5 秒 → 电流降 5mA；< 2000 持续约 3 秒 → 升 5mA。只改运行时电流，不覆盖网页设置；换档后自动清空 PPG 窗口，避免 DC 台阶被当成脉搏；
- **饱和保护**：DC ≥ 250000（18 位 ADC 满量程附近）直接判无效，不再从削平的数据里算假血氧；
- **过早收尾**：手动测量一直测到按「停止」；后台自动检测在结果连续稳定后提前结束，不稳则按时长兜底。

正常贴腕时日志应满足：`dcIR` 在 3k~30k、`acIR` 占比 1%~5%、`peaks ≥ 4`。若一直 `signal_unstable` / `ppg_too_flat`，先看 `live` 日志里的这几个值（字段含义见 `AI_Read.md`）。

### 报警

- 11 项阈值存在 NVS，网页或手表设置页可改；
- 报警按当前测量项隔离：测心率只报心率、测血氧只报血氧，不会串台；
- 同类报警有 60 秒去抖；跌倒报警独立，蜂鸣器循环响，界面弹窗确认后停止。

### OTA

```
GET http://iot-api.heclouds.com/fuse-ota/{产品ID}/{设备名}/check?type=2&version=1.0.7
Authorization: 由「产品 accessKey」HMAC-SHA1 生成（接口是 HTTP，不是 HTTPS）
```

1. 控制台「远程升级」上传用新固件编译出的 `.bin`，创建升级任务；
2. 网页点「检查更新」→ 手表查到任务后显示「发现新版本」→ 点「立即升级」；
3. 新固件启动后由 `OTA_Init()` 标记有效；启动失败 bootloader 自动回滚到旧分区。

升级包必须用**当前账号的产品 ID / accessKey** 编译，否则升级后连不回平台。版本号在 `CMakeLists.txt` 的 `PROJECT_VER`（当前 `1.0.7`），发版记得往上加。

---

## 网页端

### 目录与部署

`web/` 是完整的静态站点，整个目录一起部署（或本地双击 `index.html`）：

```
web/index.html                 管理台：设备列表、搜索、1~9 快捷进入
web/config.js                  产品与设备配置（单表也可在页面 ⚙ 填）
web/devices/<设备名>/index.html 设备页：实时体征、设置、壁纸、天气、固件升级
web/wpindex.js + wpdata/       壁纸库（83 张，按需加载单张）
```

> 只拷单个 `index.html` 会丢 `config.js`、壁纸库和设备页。
> 打包成手机 APP 时，设计稿宽度填 **430**；页面本身是响应式的，宽度多少就多宽。

### 设备页能做什么

| 区块 | 功能 |
|---|---|
| 实时体征 | 心率、血氧、体温、血压、步数、睡眠、电量，每 5 秒拉一次云端 |
| 设备设置 | 11 项报警阈值、上传间隔、息屏时间、触摸唤醒、推送文字、心率测量上下限、平滑强度、佩戴灵敏度、灯光强度 |
| 壁纸与小电视 | 选图 → Canvas 裁成 240×280 → RGB565 → 存到手表 SPIFFS；也可填直链让手表自己下载 |
| 天气 | 填城市名，自动地理编码并显示 7 天预报 |
| 固件升级 | 下发「检查更新 / 立即升级」，显示升级状态 |

设置项下发后网页会分三次回读云端确认：只有手表在线且 10 秒后仍是旧值，才提示「确认固件版本」；手表离线则提示「已排队，联网后生效」。

### 手表自带的本地网页

手表连上 WiFi 后会在 80 端口起一个 HTTP 服务，手机浏览器打开 `http://<手表IP>/` 即可，不依赖云平台：

| 接口 | 用途 |
|---|---|
| `GET /` | 换壁纸页面（选图、裁剪、上传） |
| `POST /up` | 上传 134400 字节 RGB565 壁纸 |
| `POST /tv` | 上传小电视 MJPEG |
| `GET/POST /color` | 首页文字颜色 |
| `GET/POST /weather` | 天气城市 |
| `POST /msg` | 推送文字到手表 |
| `GET/POST /interval` | 上报间隔 |
| `GET/POST /fall` | 跌倒检测开关 |

---

## 常见问题

**一直显示「加载中」，十几秒也不出数**

先看串口 `HEALTH: live ...` 那行：

| 日志 | 含义 | 处理 |
|---|---|---|
| `dcIR=262144`、`acIR=0.0%` | ADC 顶到满量程（过曝/漏光） | 等自动增益降流；仍不行则检查遮光、贴紧皮肤 |
| `acIR` 占比 50%+、`p2p` 100%+ | 波形削顶，算出的都是假值 | 同上；不要靠调阈值硬过 |
| `dcIR < 1000` | 没贴皮肤/没戴好 | 戴紧，或调「佩戴灵敏度」 |
| `peaks=0` 但 AC 正常 | 峰不够（信号太弱） | 调高「灯光强度」到 12~15mA |

**WiFi 连不上**

- ESP32-S3 只支持 **2.4G**，5G 的 SSID 不会出现在扫描列表；
- 密码区分大小写，键盘默认小写，大写要先点 `ABC`；
- 最多存 5 组，连不上会自动尝试下一组；也可以在配置页手动选。

**网页不显示壁纸 / 没数据**

- 壁纸需要整个 `web/` 目录（含 `wpindex.js`、`wpdata/`）；
- 没数据先确认 `config.js` **或设备页 ⚙ 里**的产品 ID、accessKey 与 OneNET 一致，且设备名拼写完全一致；
- 浏览器 `Ctrl+F5` 强刷，排除缓存；
- 换产品后仍报 `10403`：刷新页面即可（旧 token 缓存已按产品 ID + key 隔离，见 `AI_Read.md`）。

**OTA 查不到任务**

- 产品 accessKey 是否正确（不是设备密钥）；
- 升级包版本号是否大于当前 `1.0.7`；
- 新账号是否已订购「OTA 升级」能力。

**烧录失败 / 屏幕没反应**

- COM 口被串口监视器占用，先关掉监视器或换 `idf.py -p COMx app-flash` 重试；
- 没装 USB 驱动时设备管理器里看不到 COMx；
- 屏幕花屏/传感器读不到：硬件不是同款板，引脚或传感器地址不匹配，先改驱动。

---

## 新增一块表

1. OneNET 设备列表新建设备，记下**设备名称**和**设备密钥**；
2. 复制 `web/devices/ESP32S3Watch/` 到 `web/devices/<新设备名>/`；
3. 打开新目录的 `index.html`，把 `DEVICE_PAGE_NAME` 改成新设备名；
4. `web/config.js` 的 `devices` 数组加一行（`dev` 必须与目录名一致）；
5. `main/Inc/device_config.h` 填新设备名称/密钥，重新烧录。

两块表共用一个工程时，在 `device_config.h` 的 B 段并列写两组、**注释掉暂时不烧的那一组**，分别编译烧录即可（A 段的产品 ID / accessKey 两块表共用，不用改）。

> 同一个产品下挂 N 块表不会串数据：每块表用自己的设备名上报，云平台按设备名隔离。

---

## 这些文件通常不用改

| 文件 | 为什么不用改 |
|---|---|
| `main/Inc/platform_config.h` | OneNET 的 MQTT / OTA 域名，全国通用 |
| `partitions.csv` | 16MB Flash 的 OTA 双分区，除非换 Flash 大小 |
| `CMakeLists.txt` 的 `PROJECT_VER` | 只有发 OTA 新版本时才往上加 |
| `main/Src/health.c` | 心率/血氧算法，除非要调参（参数见 `AI_Read.md` 第 5 节） |
| `web/wpindex.js` / `wpdata/` | 壁纸库，不影响看数据 |

WiFi、阈值、上报间隔、息屏时间都在手表界面或网页里改，**不写进代码**。真正必须手改的，只有 `main/Inc/device_config.h` 里的 4 个值。

---

## 第三方素材与授权

代码以 MIT 发布；下表素材版权归原作者，**不在 MIT 许可范围内**。

| 素材 | 位置 | 来源 | 当前状态 |
|---|---|---|---|
| LVGL 9.2 | `managed_components/lvgl`（构建时自动拉取，不在源码里） | https://lvgl.io | MIT |
| ESP-IDF | 构建框架 | https://github.com/espressif/esp-idf | Apache-2.0 |
| 壁纸图片 | `web/wpdata/`、`wallpaper_all/` | `maxiumlee/ESP32-S3-LVGL-Clock` 仓库（素材来自壁纸类站点） | 许可证待确认 |
| 字体 | `ZiTiQuanWeiJunHeiW22.ttf` 及生成的位图字库 | 字体圈伟君黑 | **许可证待确认** |
| 音乐旋律 | `main/Src/music.c`（《起风了》《晴天》） | 原曲版权归词曲作者/唱片公司 | **仅作演示，不建议再分发** |
| 小电视视频 | `main/assets/tv1.bin` | 壁纸素材网站（具体链接待补） | 仅作演示，再分发前请确认 |
| 天气图标 | `main/Src/weather_icons.c` | 参考工程 `Watch-Player_IDF-main` | **许可证待确认** |
| GUI Guider 生成代码 | `main/guider_ui/` | NXP GUI Guider | 以 GUI Guider 许可为准 |

「许可证待确认」不是待填字段，而是「尚未核实能否再分发」。对外发布前二选一：找到 LICENSE 换成实际许可证并附链接，或从分发包里去掉并注明「未随源码分发」。

发布前重点检查壁纸、字体、视频、音乐这四类。`wallpaper_all/`（83 张 .bin，约 67MB）、`web/photo.zip`、`*.ttf` 属于体积大又授权待定的大素材，分源码时建议不带；`web/wpdata/` 是网页演示要用的，不想公开这批壁纸就一并去掉。

---

## 安全提醒

项目中的 `main/Inc/device_config.h`、`web/config.js` 和两个设备页默认配置均使用空值/占位符（`YOUR_PRODUCT_ID`、`YOUR_PRODUCT_ACCESS_KEY`）。填入真实凭据后：

- 不要把填好的 `config.js` 跟源码一起发出去，也不要公开部署；
- `web/` 是纯静态页，产品 accessKey 会出现在浏览器里，谁拿到页面谁就能读写设备；
- 手表自带的 80 口网页**没有鉴权**，同一 WiFi 下任何人都能换壁纸、推消息、改设置；
- 固件默认走 MQTT 1883 明文、OTA 走 HTTP，公网长期使用应改 8883 + TLS、OTA 上 HTTPS；
- 截图、演示文稿、网盘分享前先检查一遍。

---

## 文档

| 文件 | 内容 |
|---|---|
| `README.md` | 本文件：功能、硬件、快速开始、云端配置、网页、常见问题、素材授权 |
| `AI_Read.md` | 给 AI / 开发者的技术上下文：文件地图、任务模型、算法参数、上云与 OTA 细节、排错、发版流程、变更史与废弃方案 |
| `onenet_thingmodel.json` | 物模型，导入 OneNET 用 |
| `web/config.js` | 网页侧默认配置（单块表可在设备页 ⚙ 里填） |
| `LICENSE` | MIT 许可证（版权人：MyESP32S3Watch contributors） |

---

## 声明

本项目为个人学习与作品展示用途，所有生理指标均为消费级传感器估算值，**不构成任何医疗建议**。
