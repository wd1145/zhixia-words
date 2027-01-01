# 知匣单词（ESP32-CYD 固件 + HarmonyOS 词库 App）

基于 **ESP32-2432S028R（CYD，2.8 英寸 240×320 触摸屏）** 的单词点读、背诵、复习设备固件，配套一个 **HarmonyOS / ArkTS** 手机端词库管理 App。手机端负责维护词库、查词、生成/上传单词发音 MP3；设备端插入 SD 卡后即可离线背单词、点读发音、按周复习，并可通过 WiFi 与手机同步。

> 非官方个人项目，与 DeepSeek / Command Code 官方无关。API Key 全部保存在本机，不随仓库分发。

## 功能概览

### 固件（ESP32-CYD）

- 开机动画、Words 首页、6 个入口（SD File / Music / GPIO / DeepSeek / Settings / Words）
- 单词库来源于 SD 卡 `/ZhiXia/wordlists/<周一日期>/`（每周一个 `words.txt`，自动汇总为 `/ZhiXia/words.txt`）
- 背诵 / 检测（Recite / Quiz）模式，按周筛选、按周龄和 pass 权重出题
- 单词点读：读取 SD 卡中的 `/…/<word>.mp3`（或 wav）并通过 I2S DAC 播放；右上角喇叭/播放键短按发音、长按切换「自动播放」，切到下一个词并完成界面重绘后自动播放读音
- 周详情、周列表、单词删除、周日期维护
- 音乐播放器、音乐扫描（排除 `/ZhiXia/wordlists` 下的单词发音文件）、SD 卡文件管理
- 设置页：亮度、自动关机、自动息屏、音乐播放速度、屏幕旋转、AP 热点等（掉电保存到 NVS）
- 本地 WiFi HTTP 服务，供手机 App 同步词库、发音与日期

### 手机端 App（HarmonyOS ArkTS）

- **词库**：按周分组展示、周筛选条、`＋周`、搜索、新增/编辑/删除单词
- **改日期**：点选自动排号的周列表（含日期与词数，显示是否已有单词），确认后整周平移
- **自动查词**：本地离线 ECDICT 优先，查不到时使用 DeepSeek；自动拼写复核、词性派生词候选
- **派生词**：勾选词条并保留释义，按「保存」时会和主词一起加入词库
- **右滑删除**：单词卡片滑动露出红色垃圾桶按钮（系统 `sys.symbol.ohos_trash` 图标），点击删除
- **练习**：背诵 / 检测 / 周背诵 / 周检测，判分与固件同源
- **同步**：设备连接状态、测试连接、上传到设备、从设备拉取（pass 累加合并）、校准设备时间
- **单词发音包**：批量生成（DeepSeek/有道 TTS 下载）、上传缺失发音、测试播放
- **查词引擎**：本地离线词典 + DeepSeek Key 持久化

## 目录结构

```
.
├── firmware/
│   └── CydUsage/            # ESP32-CYD 固件（Arduino C++，主文件 CydUsage.ino）
│       ├── CydUsage.ino
│       ├── words.h          # 单词文件读写、周分组、复习逻辑
│       ├── config.h.example # 配置模板（复制为 config.h 并填写自己的值）
│       ├── ble.h / pinyin.h / gbk.h / ipafont.h / logo.h / esplogo.h
│       └── ...
├── app/                     # HarmonyOS 手机端工程（ArkTS / ArkUI，DevEco Studio 打开此目录）
│   ├── AppScope/
│   ├── entry/src/main/...
│   ├── build-profile.json5  # 已清空签名材料，使用 DevEco 自动签名
│   ├── build.ps1 / install.ps1 / 安装到手机.bat
│   └── tools/               # 离线词典 ECDICT 构建脚本
└── docs/                    # 实拍照片、3D 打印外壳文件（待补充）
```

## 固件编译 / 烧录

1. 安装 Arduino IDE（或 arduino-cli）与 **ESP32 Arduino core 2.0.x**（本工程用 2.0.9 编译通过）。
2. 需要的库：`LovyanGFX`、`ArduinoJson`、`JPEGDEC`、`ESP8266Audio`（AudioFileSourceSD / AudioGeneratorMP3 / AudioGeneratorWAV / AudioOutputI2S 等）；其余为 ESP32 core 内置库（WiFi / HTTPClient / WebServer / SD / Preferences 等）。
3. 准备配置：
   ```powershell
   cd firmware\CydUsage
   copy config.h.example config.h   # 填写 WiFi SSID/密码、DeepSeek Key、蓝牙设备名等
   ```
   `config.h` 已加入 `.gitignore`，请勿提交真实密钥。
4. 编译（CYD 常见配置）：
   ```powershell
   arduino-cli compile --fqbn esp32:esp32:esp32:PartitionScheme=huge_app `
     --output-dir build firmware\CydUsage
   ```
   或直接用 Arduino IDE 选择开发板 `ESP32 Dev Module`、分区方案 `Huge APP (3MB No OTA/1MB SPIFFS)` 编译上传。
5. SD 卡目录（设备读取）：
   ```text
   /ZhiXia/words.txt                       # 汇总词库，由各周 words.txt 自动重建
   /ZhiXia/wordlists/<yyyy-MM-dd>/words.txt   # 每周一个；<yyyy-MM-dd> 是周一日期
   /ZhiXia/wordlists/<yyyy-MM-dd>/<word>.mp3  # 单词发音
   ```
   `words.txt` 每行：`en \t ph \t cn \t date \t pass \t recent`。
6. 硬件说明：CYD（ESP32-2432S028R）自带 TFT 触摸屏与 microSD 卡槽；扬声器接在 **GPIO26**（内置 I2S DAC，8-bit 单声道，代码中仅启用左声道）。BOOT 键（GPIO0）控制息屏，GPIO22 用于 Words ↔ Home 切换。

## 手机 App 编译 / 安装

- 环境：DevEco Studio + HarmonyOS SDK（工程 `compatibleSdkVersion = 5.0.0(12)`，实测在 HarmonyOS 7 / API 26 手机上运行）。
- 打开 `app/`，在 `File → Project Structure → Signing Configs` 勾选 **Automatically generate signature**（需登录华为开发者账号），然后连接手机 Run。
- 命令行：`app/build.ps1` / `app/install.ps1`（可传 `-DevEco <DevEco Studio 目录>`）；详见 [app/README.md](app/README.md)。
- 首次打开 App 后：填写设备 IP（默认热点地址 `192.168.4.1`，或同一路由器下设备显示的 IP）与自己的 DeepSeek API Key。

## 设备 HTTP 接口

| 方法 | 路径 | 说明 |
|---|---|---|
| GET | `/ping` | 设备在线探测 |
| GET | `/status` | 返回设备词数、日期等 JSON |
| GET | `/words.txt` | 下载设备汇总词库 |
| POST | `/upload` | 上传合并后的词库（text/plain） |
| GET | `/setdate?d=<epochDay>` | 设置设备日期 |
| GET | `/time?epoch=<seconds>` | 校准时间 |
| GET/POST | `/fsput`、`/mp3`、`/media`、`/ls`、`/fsdel?p=` | 文件上传 / 发音包 / 媒体与文件管理接口 |

## 数据与隐私

- 固件 `config.h` 与手机端 `config.txt` 中的 WiFi、API Key 仅在本地使用，不会写入日志或上传到第三方服务器。
- 仓库内的 `firmware/CydUsage/config.h.example` 只包含占位符。
- 手机 App 的 `build-profile.json5` 不包含任何签名证书或密码，需要自行在 DevEco 中生成签名。

## 照片与 3D 打印文件

`docs/` 目录用于放置项目实拍照片与 3D 打印外壳文件，欢迎补充：

- 照片：`docs/photos/`（JPG/PNG，建议 2000px 左右、单张 ≤5MB）
- 3D 打印：`docs/3d-print/`（STL/3MF/STEP，详见提交说明）

## 致谢

- 离线词典数据：[skywind3000/ECDICT](https://github.com/skywind3000/ECDICT)（MIT）
- 固件依赖：LovyanGFX、ArduinoJson、JPEGDEC、ESP8266Audio 等开源项目及 ESP32 Arduino core
