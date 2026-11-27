# AI_Read · 开发上下文

> 给接手这个项目的 AI 或开发者：**读完这一份就能改代码、编译、烧录、发版、排错**，不需要翻聊天记录。
> 面向使用者的说明（功能、硬件、云端配置、常见问题）在 [`README.md`](README.md)。
>
> 项目正式名：**ESP32S3多功能健康监测手表**　固件版本：**1.0.7**　最后整理：2026-11-22

---

## 0. 一分钟速览

| 项 | 值 |
|---|---|
| 固件框架 | ESP-IDF **5.5.5**（不要用 6.x，`REQUIRES mqtt` 组件已被移除），目标 `esp32s3` |
| UI | LVGL 9.2 + GUI Guider 生成代码，真机界面逻辑在 `main/Src/lv_ui_guider.c` |
| 屏幕 | 竖屏 240×280（面板物理 284 行，驱动里 +20 偏移已处理） |
| Flash / RAM | 16MB Flash、8MB PSRAM（Octal）；内部 RAM 紧张，见「硬约束」第 8 条 |
| 上云 | OneNET MQTT 1883（设备级 token 鉴权）+ HTTP API（产品 accessKey） |
| 网页 | `web/` 纯静态、零 CDN、纯 JS 算 token，可 file:// 打开 |
| OTA | OneNET fuse-ota（HTTP 80），A/B 双分区 + 回滚 |
| 版本号 | 唯一来源 `CMakeLists.txt` 的 `PROJECT_VER`，代码里用 `OTA_CurrentVersion()` |
| 烧录 | USB-Serial/JTAG，`idf.py -p COMx app-flash monitor` |
| 内存实测 | 内部 RAM 剩余约 64KB（最大连续块 31KB），PSRAM 剩余约 8MB（2026-11-02 实测，改 CLIB malloc 前） |
| 当前 PPG 配置 | `MAX30101_USE_GREEN = 0` → MAX30102（红+红外）为生产配置 |

---

## 1. 硬约束（改之前必须知道）

1. **版本号只有一处**：`CMakeLists.txt` 的 `set(PROJECT_VER "x.y.z")`。代码里不要另写版本字符串，统一 `OTA_CurrentVersion()`。
2. **`main/Src/lv_ui.c` 不存在了**。历史上它与 `lv_ui_guider.c` 重复实现同一套 `lv_ui_*` 接口且不参与构建（改它完全没效果，曾害人排查半天）；2026-11-17 已删除。界面只改 `lv_ui_guider.c`。
3. **UI 优先改 `patch_*` 补丁**：`main/Src/lv_ui_guider.c` 里按屏幕打补丁（`patch_home` / `patch_shezhi` / `patch_other` / `patch_zuozhe` / `patch_otaandother` …），尽量不动 `main/guider_ui/generated/`。GUI Guider 重新导出会覆盖手工修改，手写的 `setup_scr_zuozhe.c`、`setup_scr_OTAandother.c` 要留意。
4. **中文字库是子集**：新增界面文案前先确认目标字库含该字，否则显示方块。缺字用根目录 `ZiTiQuanWeiJunHeiW22.ttf` + `lv_font_conv`（**必须 1.5.3**）生成**独立小文件**并加进 `main/CMakeLists.txt` 的 SRCS。**全角标点也算字**（`：`、`、`、`。`）。
5. **新增物模型属性要单独发一条报文**。往主报文里塞（21 属性 / 604 字节）会导致整条上报被平台静默丢弃，所有指标一起停更。
6. **凭证不混用**：产品 accessKey 用于网页 API 与 OTA；设备密钥用于 MQTT 鉴权（且要再生成设备级 token，不能直接当 password）。两者搞混会得到 `10403` 或 `bad username or password`。
7. **烧录方式有区别**：`idf.py flash` 会重写 `storage` 分区（壁纸/播放列表回到出厂）；只更固件用 `idf.py app-flash`；改过分区表必须 `idf.py erase-flash flash`。
8. **内部 RAM 不能乱花**：可用约 64KB、最大连续块 31KB。不要引入 HTTPS OTA / BLE（TLS 握手要 30~40KB 连续内存）。LVGL 内存后端已从 builtin（64KB 静态数组落在 `.bss`）改成 `CONFIG_LV_USE_CLIB_MALLOC=y`，别再改回去。
9. **网页保持单文件、零外部 CDN**：不引 Tailwind / FontAwesome / ECharts；图标内联 SVG，图表自绘 canvas，SHA1/HMAC 纯 JS 实现。
10. **路径全英文**：MinGW / 部分工具链不支持中文路径。
11. 两台表的设备页 `web/devices/ESP32S3Watch{,1}/index.html` 是**平行副本**，改一个通常要同步另一个。

---

## 2. 文件地图与职责

```text
main/
  main.c                 app_main：时区 CST-8 → HW_I2C_Init → RTC → LCD_DEMO()
  Src/
    lcd_demo.c           主循环、sensor_task、测量会话、计步/触摸/按键调度
    lv_ui_guider.c       ★ 界面适配层：页面导航、弹窗、键盘、patch_*、自动检测
    ui.c / ui.h          页面状态机（PageID 枚举、测量目标）
    health.c             PPG 算法：心率、血氧、血压估算、平滑、限幅、自动增益状态
    max30102.c           MAX30102 / MAX30101 驱动（红+红外 / 多 LED 绿光两套路径）
    aht20.c              体温 / 湿度
    mpu6050.c            加速度/陀螺仪、计步（STEP_* 宏）
    fall_detect.c        跌倒三段式检测与报警
    sleep_stage.c        睡眠分期（演示级：重力方向 + 连续静止）
    iot_cloud.c          WiFi 槽位、MQTT、属性上报/下发、离线缓存、SNTP、token
    ota_update.c         fuse-ota 检查/下载/校验/回滚/版本上报
    web_up.c             手表本地 HTTP 服务（80 口，无鉴权）
    wallpaper.c          壁纸（PSRAM 缓冲 + SPIFFS 落盘 + 字色递归上色）
    weather.c            open-meteo 7 天预报
    tv_video.c           小电视 MJPEG（MJP1 容器）播放
    rtc_rx8130.c         外部 RTC（独立 I2C）
    power_mode.c         睡前低功耗（esp_pm 浅睡）
    buzzer.c / music.c   蜂鸣器报警与音乐
    battery.c            电池 ADC → 百分比
    lv_font_*.c          按用途裁剪的子集字库（见第 6 节）
  Inc/
    device_config.h      ★ 产品 ID / 产品 accessKey / 设备名 / 设备密钥（两块表并列两组，注释切换）
    platform_config.h    OneNET 域名与端口（一般不改）
    health.h             HealthData g_health、阈值、PPG 宏
    max30102.h           MAX30101_USE_GREEN 开关、时隙宏、LED 电流宏
  guider_ui/             GUI Guider 生成界面 + 字库 + 图片
  assets/                小电视视频等打包资源
web/
  index.html             设备管理台（设备卡片来自 config.js）
  config.js              产品/设备默认配置（window.WM_CONFIG）
  devices/<设备名>/       每块表的设备页（DEVICE_PAGE_NAME 决定查哪台）
  wpindex.js / wpdata/   壁纸索引与数据（按需加载单张）
wallpaper_all/           手表壁纸 .bin（83 张，约 67MB，体积大，分源码时不必带）
tool/                    壁纸/视频/网页库打包脚本
onenet_thingmodel.json   OneNET 物模型（34 项属性）
partitions.csv           ota_0 / ota_1 各 6MB + storage 3.875MB
CMakeLists.txt           PROJECT_VER（1.0.7）
sdkconfig.defaults       关键编译配置（PSRAM、LVGL、PM、OTA 回滚、分区表），**改配置改这里**
sdkconfig                本地生成的完整配置（不随源码分发，每台机器不同）
```

---

## 3. 启动顺序与任务模型

`app_main()` 只做三件事：设时区 `CST-8`、`HW_I2C_Init()`、`RTC_Init()` / `RTC_SyncToSystem()`，然后 `LCD_DEMO()`。

`LCD_DEMO()` 初始化顺序（有依赖，别乱插）：

```text
CST816 → LCD → Button → Buzzer → Music → Fall → Alert → Battery
→ Health → UI → IOT_Cloud → Weather → 背光/启动页 → lv_port
→ sensor_task（core 1）→ 主循环
```

| 任务 | 优先级 | 职责 |
|---|---|---|
| `sensor`（core 1） | 5 | 测量时读 MAX3010x FIFO、喂 PPG；空闲时每 2s 读 AHT20 |
| `iot_report` | 5 | 周期上报、属性下发处理、离线缓存补传 |
| `fall`（core 1） | 3 | 50Hz 读加速度，三段式跌倒检测 |
| `weather` | 3 | 按需 HTTP 拉 open-meteo |
| `tv_pipe` | 4 | 小电视 MJPEG 解码/刷新 |
| `music` | 2 | 蜂鸣器音乐 |
| `web_up` | 默认 | 80 口 HTTP 服务 |
| 主循环（main task） | — | 触摸/按键、页面切换、LVGL tick/handler、计步轮询、电量刷新 |

共享数据只用 `g_health`（`main/Inc/health.h`），更新时带 `*_valid` / 时间戳 / 序号；所有 I2C 访问走 `HW_I2C_*` 互斥接口。**UI 线程不做阻塞式 I2C / HTTP / OTA**。

运行期配置（WiFi、阈值、上报间隔、息屏、平滑、灯光）一律写 NVS；编译期配置集中在 `device_config.h` / `platform_config.h`。新增日志用 `ESP_LOGI/W/E` 并带 TAG，便于串口过滤。

---

## 4. 健康数据链路（固件内部）

```text
MAX3010x FIFO（一次最多 32 样本）
        │ sensor_task
        ▼
Health_FeedPPG(red, ir, green)
        │ 环形缓冲 600 样本 = 6s @ 100Hz
        ▼
Health_CalcHrSpo2Live()   每 40 个新样本（0.4s）算一次
        ├─ g_health（心率/血氧/血压/有效性/时间戳/序号）
        ├─ UI（数字、趋势、测量进度、"X 分钟前"）
        └─ iot_report（OneNET 属性）
```

| 参数 | 值 | 位置 |
|---|---|---|
| 采样率 | 100 Hz | `health.c` `PPG_SAMPLE_RATE_HZ` |
| 环形缓冲 | 600 样本（6 秒） | `PPG_BUF_SIZE` |
| 实时计算步长 | 40 样本（0.4 秒） | `PPG_LIVE_CALC_STRIDE` |
| 最早分析长度 | 120 样本（1.2 秒） | `PPG_MIN_ANALYSIS_SAMPLES` |
| 血氧满窗 | 600 样本（6 秒） | `SPO2_MIN_WINDOW_SAMPLES` |

`hr_seq` / `spo2_seq` 每次真正更新结果 +1，UI 用它判断「这次是不是新值」，避免旧值重复计入历史滑窗。

---

## 5. 算法与阈值

### 5.1 心率：红光/红外（MAX30102，当前生产配置）

1. 去直流、归一化，5 点局部峰检测；
2. RR 间隔中值 → `60 × 采样率 / median_rr`；
3. 峰值不足用自相关兜底；
4. 结果必须落在 `[hr_min, hr_max]`（网页可调，默认约 50~130）；
5. EMA 平滑，`hr_smooth` 默认 88（alpha=0.88）。

门槛：接触 DC、AC 占比、峰峰值 `p2p`、峰数量。不满足返回 `signal_unstable` / `ppg_too_flat` / `peak_not_enough`，**不硬出数**。

### 5.2 心率：绿光（MAX30101，`MAX30101_USE_GREEN=1`）

- 多 LED 模式（红/红外/绿三时隙，FIFO 每样本 9 字节）；
- 心率优先绿光自相关（阈值 `PPG_GREEN_MIN_ACORR=0.55`），质量不够才回落到红外；
- 峰值法与自相关差 >12 BPM 时，若接近 2 倍关系取不翻倍的那个（防重搏波把心率算成两倍）；
- 血氧仍用红/红外，绿光只管心率；
- **时隙取值踩过坑**：规格书 Table 9 是 `1=红 / 2=红外 / 3=绿`，不是 `0/1/2`。写错会「只有红光、绿光从不点亮」；
- 硬件限制：绿光 LED 需 VLED+ 4.5~5.5V（典型 5V），模块只给 3.3V 时不亮或极暗，软件无法补救。

两套路径用 `#if MAX30101_USE_GREEN` 严格隔离。

### 5.3 血氧

- ratio-of-ratios：`R = (AC_red/DC_red) / (AC_ir/DC_ir)`；
- 必须 6 秒满窗 + 足够的 R 心跳数才出数；
- 首值闸门 + 满窗，避免「89→90→91 慢慢爬」的假爬升；
- 窗口不满或信号不稳不出数（宁可显示「加载中」）。

### 5.4 血压 / 血糖

- 血压是按心率做的经验估算（非袖带），只用于趋势；
- 血糖无传感器，`bs_valid` 恒 `false`，界面显示 `--`；
- 两者都不是医疗级，任何文案都不能暗示诊断用途。

### 5.5 信号质量与自动增益

- 接触门槛：`dc_ir` / `dc_red` 低于阈值判「没戴好」，会弹未佩戴提示；
- 饱和保护：DC ≥ 250000（18 位满量程附近）直接判无效；
- 自动增益：红外 >120000 持续约 0.5s → LED 电流 −5mA；<2000 持续约 3s → +5mA；换档后清空 PPG 窗口（避免 DC 台阶被当脉搏）；
- 只改运行时电流，**不覆盖**网页保存的「灯光强度」。

### 5.6 测量会话

| 模式 | 时长 | 说明 |
|---|---|---|
| MAX30102（红+红外） | 12s | 心率/血氧/其它页面统一 |
| MAX30101 心率页 | 10s | 绿光 SNR 高，出数快 |
| MAX30101 血氧页 | 20s | ratio-of-ratios 对运动敏感 |

提前收尾（仅自动检测；手动测量一直测到按「停止」）：

- 心率：绿光 3.5s / 红光 5s 起判，最近 4 次极差 ≤8 BPM；
- 血氧：9s 起判（先过 6s 满窗），最近 5 次极差 ≤2%。

收尾时对最近 8 个有效样本去极值平均，再写 NVS / 上报。后台自动检测每 15 分钟一次，只测心率。

### 5.7 报警

- 11 项阈值存 NVS（心率上/下、血氧下、收缩压上/下、舒张压上/下、体温上/下、血糖上/下 等）；
- **按测量项隔离**：测心率只报心率、测血氧只报血氧；体温报警只上报云端、本地不弹窗；跌倒报警独立；
- 同类报警 60 秒去抖；跌倒蜂鸣器循环响，弹窗确认后停；
- 判定不依赖 `*_valid`（历史 bug：数据有效但 `valid` 时序不对导致报警不响）。

---

## 6. UI 与字库

- LVGL 9.2 + GUI Guider；页面：主页、功能菜单、心率、血氧、血压、血糖、体温、设置、WiFi 配置、亮度/息屏、OTA、睡眠、久坐提醒、小电视等；
- 触摸手势（阈值 60px）与物理按键都映射到 `ui.c` 的页面状态机；子控件要加 `GESTURE_BUBBLE|EVENT_BUBBLE` 手势才能冒泡到屏幕；
- 首页大量文字是 `spangroup` 不是 `label`：改字色要同时处理 `lv_label_class`、`lv_spangroup_class`（逐 span 设色 + `refr_mode`）、`lv_image_class`（`image_recolor` + `RECOLOR_OPA=255`），只判 label 会出现「只有时钟变色」；
- 屏幕切换用 `lv_ui_load_scr_animation`，末尾两个 bool 分别是 `is_clean`（切屏前清空旧屏子对象，压峰值内存）和 `auto_del`（动画后删旧屏）；
- 新增屏幕必须在 `init_scr_del_flag` 里设 `_del = true`，否则首次导航不执行 `setup_scr`（表现为「滑过去没反应」）；
- 屏幕被删前要在 `forget_screen` 里清空 `guider_ui.*` 指针，异步定时器必须取消，否则悬空。

**字库**（`main/Src/lv_font_*.c`，都来自 `ZiTiQuanWeiJunHeiW22.ttf`，已加入 CMake SRCS）：

| 文件 | 字号/格式 | 覆盖 |
|---|---|---|
| `guider_ui/custom/lv_font_zi16_cjk.c` | 16px 1bpp | 全 CJK + ASCII（约 2MB），正文兜底 |
| `lv_font_zi16_report.c` | 16px 4bpp | 上报 / 已 / 未 / 联 / 网 |
| `lv_font_zi18_sed.c` | 18px 4bpp | 久坐提醒那套（下次提醒/间隔/分钟/已暂停…） |
| `lv_font_zi20_msg.c` | 20px 4bpp | 手机 / 消息 / 来自 / 关闭 |
| `lv_font_zi22_sed.c` | 22px 4bpp | 久坐提醒标题 |
| `lv_font_zi22_autooff.c` | 22px 4bpp | 自动息屏 |
| `lv_font_zi24_loading.c` | 24px 4bpp | 加载中 / 秒 |

生成命令模板（PowerShell）：

```powershell
lv_font_conv --font "ZiTiQuanWeiJunHeiW22.ttf" --size 20 --bpp 4 --format lvgl `
  --symbols "手机消息来自关闭" --no-kerning --no-compress --no-prefilter `
  --lv-include lvgl.h --lv-font-name lv_font_zi20_msg -o "main\Src\lv_font_zi20_msg.c"
```

坐标速查（240×284）：

| 位置 | 坐标 |
|---|---|
| 主页菜单键 | (120,222) |
| 设置页 5 图标 | 心率(31,101) 血氧(146,106) 睡眠(31,172) 运动(151,172) 温湿度(39,235) |
| 预警弹窗 取消/保存 | (69,229) / (171,229) |
| 睡眠页 重置 / ▶⏸ / ☰ | (43,224) / (123,224) / (203,227) |
| 配置页 返回 / 扫描 / 连接 / 保存 | (22,20) / (44,205) / (120,205) / (196,205) |

---

## 7. 上云（OneNET）

### 7.1 三元组与 token

MQTT 连接参数（**最常踩的坑**）：

```text
clientId = 设备名称
username = 产品 ID
password = 设备级 token      ← 不是设备密钥本身
```

设备级 token（`iot_cloud.c` 的 `onenet_build_token()`）：

```text
sign  = base64( HMAC-SHA1( base64decode(设备密钥), "{et}\nsha1\nproducts/{pid}/devices/{dev}\n2018-10-31" ) )
token = version=2018-10-31&res=products%2F{pid}%2Fdevices%2F{dev}&et={now+7天}&method=sha1&sign={URL编码后的sign}
```

- token 里的 `+ / =` 必须转成 `%2B %2F %3D`；
- `et` 必须是**真实时间之后**：上报任务先等 SNTP 校时（`time(NULL) > 1600000000`）再生成 token、再连 MQTT；
- 需要 `mbedtls/md.h` + `mbedtls/base64.h`。

网页 / HTTP API 用**产品级** token，`res=products%2F{pid}`、有效期 2 小时，算法同上但用产品 accessKey。

### 7.2 主题与报文

| 方向 | 主题 |
|---|---|
| 上报 | `$sys/{pid}/{dev}/thing/property/post` |
| 下发 | `$sys/{pid}/{dev}/thing/property/set` |
| 应答 | `$sys/{pid}/{dev}/thing/property/set_reply`（`{"id":"<原样带回>","code":200,"msg":"success"}`） |
| 回执 | `$sys/{pid}/{dev}/thing/property/post/reply` |
| OTA 通知 | `$sys/{pid}/{dev}/ota/inform`（20 秒内必须回 `inform_reply`） |

- 上报体：`{"id":"<递增>","version":"1.0","params":{"heart_rate":{"value":80},…}}`；
- 解析下发属性时 `prop_value()` 同时兼容 `{"k":{"value":v}}` 与 `{"k":v}`；
- 默认 5 秒一帧，可配 5~300 秒；断网缓存最近 **64 帧**，联网后按原始时间戳补传；
- MQTT 接收缓冲 `.buffer.size = 4096`（网页文字单帧约 2KB，默认 1KB 会分片）。

### 7.3 物模型（34 项）

- 上报值：`heart_rate` `spo2` `body_temp` `body_humidity` `step_count` `sleep_minutes` `deep_sleep_minutes` `systolic_pressure` `diastolic_pressure` `blood_glucose` `battery_percent` …
- 可下发：`hr_high/hr_low` `spo2_low` `sbp_high/sbp_low` `dbp_high/dbp_low` `temp_high/temp_low` `bs_high/bs_low` `hr_max/hr_min` `hr_smooth` `contact_dc` `green_drive` `blank_sec` `touch_wake` …
- 控制类：`message`（string，512）`ota_cmd`（string，32）`ota_state`（string，64）`ota_url`（string，256）

**`identifier` 必须与固件一致**，改名只能改显示名。平台开放 API 没有「新增功能点」接口，加属性只能到控制台手动加。

导入前记得把 `onenet_thingmodel.json` 里的 `profile.productId` 从 `YOUR_PRODUCT_ID` 换成实际产品 ID（或删掉该行），否则导入失败。

### 7.4 上云的坑

1. `ota_state` 这类新属性**单独发一条**，塞主报文会导致整条被丢弃（上面硬约束第 5 条）；
2. 网页下发用 `POST /thingmodel/set-device-property`，`params` 里**直接给值**（`{"hr_high":120}`），包成 `{value:..}` 会报 int32 type error；
3. 设备离线时该接口返回 `10411`；identifier 未定义也返回 `10411`，但文案不同，先看文案；
4. `sleep_minutes` 只在数值变化时才进报文，省流量（平台保留旧值）；
5. 血糖上报单位是 **mg/dL**，网页按 mmol/L 显示（÷18.018）。

---

## 8. OTA

```
GET http://iot-api.heclouds.com/fuse-ota/{pid}/{dev}/version
GET http://iot-api.heclouds.com/fuse-ota/{pid}/{dev}/check?type=2&version={当前版本}
GET http://iot-api.heclouds.com/fuse-ota/{pid}/{dev}/{tid}/download
POST http://iot-api.heclouds.com/fuse-ota/{pid}/{dev}/{tid}/status
```

流程：网页/云端下发 `ota_cmd=check` → 手表查到任务上报 `ota_state=found` → `ota_cmd=upgrade` → 下载写另一个 OTA 分区 → 重启 → `OTA_Init()` 标记有效；启动失败 bootloader 自动回滚。

**四个坑**：

1. 旧接口 `ota.heclouds.com/ota/south/tasking` 在本账号永远 `errno=4 no effective token`，**必须走 fuse-ota**（HTTP 80 明文可用）；
2. `$sys/.../ota/inform` 要 20 秒内回 ACK，否则控制台「验证升级」一直转圈、任务 1 分钟后判失败；
3. `esp_http_client_write()` 返回的是**写入字节数**不是 `ESP_OK`。直接当 `esp_err_t` 比 `ESP_OK` 会让所有带 body 的 POST 静默失败（版本上报、进度上报全废，表现为平台版本号永远不变）；
4. 升级模块选「**MCU 软件**」（对应 `type=2`），目标版本必须高于设备当前版本，先「跳过验证」再「批量升级」。

**发一版的完整流程（顺序不能乱）**：

1. 改 `CMakeLists.txt` 的 `PROJECT_VER`（必须比设备当前版本大，`x.y.z`）；
2. `idf.py build` —— **不要现在就 flash**，一烧设备就成了新版本，平台没有升级目标；
3. 取 `build/project-name.bin`（不是 bootloader / partition-table / merged）；
4. 控制台「远程升级 → 添加升级包」：完整包、所属产品、升级模块「MCU 软件」、目标版本 = 新版本号；
5. 该包「验证升级」→ 待升级版本选**设备当前版本** → 勾设备 → 开始；
6. 手表「检查更新」或网页点「检测更新」，串口出现 `check type=2 返回 {"code":0,...}` 即真正下发。

app 分区 6MB、当前 bin 约 2.9MB。改分区表必须 `erase-flash`，否则 OTA 后找不到 `storage`。

---

## 9. 网页端

### 9.1 目录与约定

```text
web/index.html                 管理台（设备卡片来自 config.js 的 devices）
web/config.js                  window.WM_CONFIG = { product:{pid,key,api}, devices:[{dev,name,note,tag}] }
web/devices/<dev>/index.html   设备页，常量 DEVICE_PAGE_NAME 决定查哪台设备
web/wpindex.js + wpdata/       壁纸库（按需加载单张）
```

- 纯静态、零 CDN、可 `file://` 打开；token 用纯 JS SHA1/HMAC 算（不依赖 `crypto.subtle`，WebView 也能跑）；
- 设备页右上角 ⚙ 可直接填 pid / 设备名 / accessKey，存 localStorage，单表单浏览器可不改 `config.js`；
- 取数：`GET /thingmodel/query-device-property?product_id=&device_name=`，5 秒一次；
- 在线状态：`GET /device/detail` 的 `status`（从未上报时 `status=2` 未激活）；
- 趋势图用本机 localStorage 采样（5s/条，最多 720 条 ≈ 1h），不依赖平台历史接口；
- 打包成手机 APP 时设计稿宽度填 **430**。

### 9.2 token 缓存（踩过）

`authToken()` 缓存 2 小时，**缓存必须绑定 `pid + key`**：

```js
let tokenCache = { until: 0, val: '', sig: '' };
const sig = cfg.pid + '\n' + cfg.key;
if (tokenCache.val && tokenCache.sig === sig && nowMs < tokenCache.until) return tokenCache.val;
```

否则页面先用 `config.js` 的旧产品缓存了 token，之后在 ⚙ 里换产品/密钥仍带旧 `res`，会一直 `10403`。两个设备页要同步改。

另注：accessKey 若以 `+` 开头，经 URL/聊天工具复制易被当空格，`.trim()` 后首字符丢失 → 报 base64 非法。

### 9.3 下发与回读

- 设置下发后分 **2.5s / 6s / 10s** 三次回读云端确认：手表在线但 10 秒后仍是旧值 → 提示「确认固件版本」；手表离线 → 提示「已排队，联网后生效」；
- 壁纸：Canvas 裁 240×280 → RGB565（134400 字节，无文件头）→ `POST /up`；手表端 PSRAM 缓冲 → `lv_image_dsc_t` → 写 `/spiffs/wp.bin`；也可以填直链让手表自己下（`ota_url`）；
- 手表**没开 LVGL 的 PNG/JPEG 解码器**，所以必须由浏览器转码；
- 首页每次切回是**重建**，`nav_to` 里要同步调 `Wallpaper_ApplyNow()`（用 `lv_async_call` 会晚一帧，闪一下默认图）；
- 设置回读的 DOM id 拼写要核对（历史 bug：提示生效但滑块不动，就是 id 拼错）；
- 隐藏小字说明用 CSS 统一隐藏，不要删 DOM（节点还被 JS 引用）。

### 9.4 历史回溯的教训

「历史模式」必须用独立状态标记，不能靠「有没有数据」判断，否则拖到 11-05 却显示 11-07。同理，「是否已出数」也要独立标记（点开始显示「加载中」时，另一个指标的值要保留）。

---

## 10. 电源、外设、低功耗

- **电池**：GPIO7 ADC，200K/100K 分压，按电压曲线换百分比；
- **RTC**：RX8130CE 独立 I2C（IO10/IO11，`0x32`），开机校准系统时间，联网后 SNTP 回写；
- **息屏**：默认 15 秒无操作关背光；面板 Sleep In 降待机电流；时长网页可调（`blank_sec`）；
- **触摸亮屏**：`touch_wake` 与「按住息屏」共用一个开关；关掉时要屏蔽 indev，否则息屏中乱触；
- **掌盖息屏**：CST816 没有接触面积寄存器，近似成「同一位置按住 ≥200ms」；
- **放腕息屏**：用相对观看姿态转走判断（不依赖绝对轴向）；
- **睡前低功耗**：长按按键 2 进入 → CPU 80/40MHz + `esp_pm` 浅睡，关射频/触摸/计步，只留按键唤醒；
- **跌倒**：50Hz，自由落体 <0.60g → 冲击 >1.70g → 冲击后静止 <0.30g，三段都满足才报警；
- **蜂鸣器**：LEDC 2500Hz；报警三声、测量出数一声、跌倒循环；
- **计步**：加速度模长高通峰值 + 陀螺仪高通门控 + 短时静止判定，阈值在 `STEP_*`；按天持久化 NVS，跨天清零时写 8 天环形历史；
- **睡眠分期**：演示级，重力方向判翻身 + 连续静止判深睡；**前提是睡眠页秒表已在计时**。

**功耗专项结论**：曾查出三处「每 4ms 空转」，修完才敢做浅睡；**手势轮询不要降频**（降了会丢滑动）。编译用 `-O2` 后 `-Werror=all` 会把截断警告变成错误，需要显式 `(int)` 强转。

---

## 11. 构建、烧录、发版

```bash
# 激活环境（Windows PowerShell）
. "C:\Espressif\tools\Microsoft.v5.5.5.PowerShell_profile.ps1"

idf.py set-target esp32s3        # 第一次或换芯片
idf.py build
idf.py -p COMx app-flash monitor # 只更固件，保壁纸
idf.py -p COMx flash monitor     # 连 storage 一起重写（壁纸回出厂）
idf.py erase-flash flash         # 改过分区表才用
```

- `sdkconfig.defaults` 已含分区表、PSRAM（Octal）、LVGL、PM、OTA 回滚等关键配置；
- 新增 `main/Src/*.c` 或 `generated/images/*.c` 后需要重新 configure（`file(GLOB_RECURSE)` 才编得进去），必要时 Full Clean；
- 复制 `build/` 到别处必炸（`CMakeCache.txt` 绑定源路径），搬项目先删 `build/`；
- 改 `sdkconfig` 会触发全量重编译；
- 烧录前先关掉占用 COM 口的串口监视器。

---

## 12. 排错手册

### 12.1 PPG 日志

串口 `HEALTH: live n=… dcIR=… acIR=… p2p=… peaks=… reason=…`：

| 字段 | 正常范围 | 含义 |
|---|---|---|
| `dcIR` | 3k~30k | 红外直流；接近 262144 = ADC 饱和 |
| `acIR` | 1%~5% | 交流占比；50%+ 说明削顶/漏光 |
| `p2p` | 1%~10% | 峰峰值占比；过大判 `signal_unstable` |
| `peaks` | ≥4 | 窗口内峰数；0 = 没检测到脉搏 |
| `reason` | `ok` | 其他：`signal_unstable` / `ppg_too_flat` / `peak_not_enough` / `LOW_DC` |

### 12.2 上云

| 现象 | 排查 |
|---|---|
| `10403 invalid authorization` | 网页 pid 与 accessKey 不是同一产品；或把设备密钥当成了产品 accessKey |
| `bad username or password` | 固件设备名/设备密钥错，或没生成设备级 token 直接填了密钥 |
| 设备一直离线 | WiFi 是 5G；设备密钥错；产品 ID 错 |
| 网页没数据 | `config.js` 或 ⚙ 里的 pid/key/dev 与 OneNET 不一致 |
| 物模型导入失败 | `profile.productId` 还是占位符 |
| OTA 查不到任务 | 产品 accessKey 错、版本号没递增、账号没订购 OTA |
| 平台版本号永远不变 | `esp_http_client_write` 返回值当 `ESP_OK` 比了（第 8 节坑 3） |

### 12.3 构建 / 烧录 / 运行

| 现象 | 原因 |
|---|---|
| `No rule to make target` | 中文路径（MinGW） |
| 参数类型/截断报错 | `-O2` + `-Werror=all`，显式强转 |
| 小电视/天气任务「创建失败」 | 内部 RAM 被 LVGL 64KB 静态池吃光 → 已改 CLIB malloc |
| 新增屏幕「滑过去没反应」 | `init_scr_del_flag` 没设 `_del=true` |
| 壁纸/播放列表被重置 | 用了 `idf.py flash` 而不是 `app-flash` |
| 找不到 `storage` 分区 | 改过分区表但没 `erase-flash` |
| 屏幕显示方块 | 目标字库缺字（含全角标点） |
| 只有时钟变色 | 只处理了 `lv_label_class`，漏了 spangroup/image |

---

## 13. 已知限制

- 非医疗级：心率/血氧/血压都是消费级估算，血压是经验式，血糖无传感器；
- 固件默认 MQTT 1883 明文，OTA 也是 HTTP；公网长期使用应改 8883 + TLS、OTA 上 HTTPS；
- 网页是纯静态页，产品 accessKey 会暴露给访问者，**不要公开部署带真实 key 的页面**；
- 手表本地 HTTP 服务（80 口）无鉴权，同 WiFi 下任何人都能换壁纸/推消息/改设置；
- 硬件绑定：引脚、屏幕、传感器地址按当前板写死，换板要改驱动；
- 内部 RAM 只剩约 64KB，加功能前先算内存账；
- 壁纸/字体/音乐/视频/天气图标含第三方素材，授权见 README「第三方素材与授权」。

---

## 14. 扩展指南

### 加一个物模型属性

1. `onenet_thingmodel.json` 加属性（`identifier` 用英文/数字/下划线）；
2. `iot_cloud.c` 上报 JSON 里加字段；
3. 可下发设置要在属性处理里加 `APPLY_INT/FLOAT` 分支并写 NVS；
4. **单独发一条报文**（不要塞主报文）；
5. 网页 `web/devices/*/index.html` 加显示/控件（两个设备页同步）；
6. 控制台重新导入物模型（只改显示名不用重导）。

### 加一个页面

1. GUI Guider 加 screen → 生成到 `main/guider_ui/`；
2. `ui.h` 的 `PageID` 加枚举，`ui.c` 加切换；
3. `lv_ui_guider.c` 加 `patch_*`、事件、刷新，并补 `swipe_nav` / `forget_screen` / `patch_timer_cb`；
4. 需要测量的页面设置 `Health_SetMeasTarget()`，并在 `lcd_demo.c` 的 `meas_duration_ms()` 处理；
5. `init_scr_del_flag` 设 `true`。

### 加一个传感器

1. 挂到 `hw_i2c`（注意地址冲突）；
2. 新建驱动，提供 `Init/Read`；
3. 在 `sensor_task` 或独立任务里周期读；
4. 结果写 `g_health` 或独立结构，再接 UI / 上云。

### 换 MAX30101 / MAX30102

只改 `main/Inc/max30102.h` 的 `MAX30101_USE_GREEN`（0 或 1），两套采集与算法已隔离；写其他值触发编译期 `#error`。当前生产配置是 **0**。

---

## 15. 变更年表与已废弃方案

理解「为什么现在是这样」比读全部历史更快，这里只留结论。

| 时间 | 里程碑 |
|---|---|
| 2026-11 前 | LVGL 界面 + 传感器打通，sim 模拟器用于 PC 调 UI |
| 2026-11-02 | 上云从**华为云 IoTDA 迁到 OneNET**（华为云代码全部删除）；单文件网页看板成型 |
| 2026-11-02 晚 | OTA（fuse-ota）、自定义壁纸、手表自带 80 口网页 |
| 2026-11-03~05 | WiFi 5 槽位、上报间隔可配、断网缓存补传、小电视、天气、报警链路 |
| 2026-11-06 | 功耗专项、睡前低功耗、深睡判定、8 天步数历史、手势/掌盖息屏 |
| 2026-11-07 | MAX30101 绿光心率、心率/血氧分开测、校准参数、保留最后读数 |
| 2026-11-08 | 触摸亮屏与按住息屏合并开关、网页改手机比例（打包 APP） |
| 2026-11-12 | 跌倒报警（网页可开关） |
| 2026-11-20 | 绿光验证完成，**生产配置回到 MAX30102**；测量改「稳定就收尾」 |
| 2026-11-22 | 网页换产品后 10403 修复（token 缓存绑定 pid+key）；文档合并为 README + AI_Read |

**已废弃 / 不要再走的路**：

- ❌ 华为云 IoTDA（`server.py`、`cloudflared` 隧道、`config.json` 等全部删除）；
- ❌ 旧 OTA 接口 `ota.heclouds.com/ota/south/tasking`（永远 `no effective token`）；
- ❌ OneNET 命令下发 `/datapoint/synccmds`（只支持 MQTT 数据流协议设备，本项目是 OneJson，改走字符串属性）；
- ❌ 「测量期间关闭 WiFi」（10.23 引入、10.35 彻底移除，现为全程联网边测边传）；
- ❌ 「自适应 LED 电流」激进方案（10.39，已回退，只保留温和的自动增益）；
- ❌ `main/Src/lv_ui.c`（死代码，已删）；
- ❌ PC 中转 OTA 脚本 `tools/ota_server.py`（由手表自带页取代）；
- ❌ 用平台开放 API 新增物模型功能点（接口 404，只能控制台手动加）。

**常被误判的三件事**：

1. 「放桌上也有心率」→ 检查是否在「保持上次读数」；真正的原因多是显示保持 + 弱信号门限，已加「弱信号必须是脉搏」兜底与摘下清空；
2. 「心率偶尔低很多」→ 漏检一拍导致 RR 翻倍，已加峰高过滤与中值环；
3. 「改完没效果」→ 先确认改的文件在构建里（历史死代码 `lv_ui.c`、GLOB 未重新 configure）。

---

## 16. 素材授权（摘要）

代码 MIT。**不在 MIT 范围**：壁纸图片（来源壁纸站，待确认）、字体 `ZiTiQuanWeiJunHeiW22.ttf`（待确认）、音乐旋律（仅演示，不建议再分发）、小电视视频（待确认）、天气图标（待确认）。完整表格与处理建议见 `README.md` 的「第三方素材与授权」。

发布前重点处理壁纸、字体、视频、音乐四类；`wallpaper_all/`（约 67MB）、`web/photo.zip`、`*.ttf` 体积大且授权待定，分源码时建议不带。
