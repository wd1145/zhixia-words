# 知匣单词 · HarmonyOS 版

CYD 单词机的鸿蒙端，**只做两件事：管词库 + 和 CYD 同步**。
纯 ArkTS / ArkUI，无第三方依赖，兼容 HarmonyOS 5 / 6 / 7（工程 `compatibleSdkVersion = 5.0.0(12)`）。

已用 DevEco Studio 5.0.3 + HarmonyOS SDK API 12 实际编译通过，产出约 160 KB 的 HAP。

## 实机验证

- 机型：HUAWEI nova 14（TLR-AL00），HarmonyOS 7.0.0.111 / API 26
- 用 DevEco 自动签名（debugKey + 调试 Profile）签名后 `hdc install` 成功
- 两个页面均正常渲染；已成功从设备下载过词库（设备 15 词 / 手机 145 词）
- 离线词库实测：输入 `resilient` → 音标 `ri'ziliәnt`、释义 `a. 弹回的, 有弹力的…`，**不走网络**
- 练习页与 pass 累加合并已编译通过（HAP 4.13 MB），待手机重新连接后实机验证

---

## 一、功能

### 1. 词库（Tab 1）
- 按「录入周」分组显示（周一为一周起点，和设备端算法一致）
- 顶部周筛选条：`全部 / 本周 / 各周`，点一下只看那一周
- **「＋周」按钮**：在最晚一周之后新增一个空周，保存在 `weeks.txt`，重启不丢
- **在某周的筛选页新增单词，日期默认落在该周**（本周用今天，其他周用该周周一）
- 空周可删除（选中后点「删除这一周」）
- 搜索单词 / 释义
- 新增、编辑、删除（删除需点两次确认）
- 编辑框显示「所属周」，缺释义的词在列表里标黄提示
- 通过次数 `pass`、最近结果 `recent` 原样保留，不会被编辑覆盖
- 本地文件 `words.txt` 与设备 `/Zhixia/words.txt` **格式完全相同**

### 1.1 查词引擎：本地 ECDICT 优先，DeepSeek 兜底
- 编辑框点 **「自动查词」**：先查内置离线词库（毫秒级、免费、不会胡编），命中直接填音标 + 带词性的中文释义
- 本地查不到（短语/生僻词）才调 DeepSeek，提示会区分「本地词典命中」和「AI 查词完成」
- 保存时若释义为空，同样先本地后 AI
- 同步页 **「补全缺失（本地优先）」**：先离线批量补，剩下的再用 AI（一次最多 10 个）
- 离线词库：ECDICT（MIT），约 3 万高频词，构建方式见下文「离线词库」
- DeepSeek Key 存在本机 `config.txt`

### 1.2 离线词库（ECDICT）
- 数据源：[skywind3000/ECDICT](https://github.com/skywind3000/ECDICT)，MIT 协议
- 构建：`python tools/build_ecdict.py tools/ecdict.csv`
- 产物：`entry/src/main/resources/rawfile/dict.json`（3 万词，**3.78 MB**；HAP 约 4.03 MB）
- 运行时不联网、不花钱、不会胡编；只有本地查不到才走 DeepSeek
- 词形还原：apples→apple、studied→study、running→run 等简单规则
- 词库源 CSV 66 MB 留在 `tools/ecdict.csv`，改 `--limit` 可重新裁剪

### 1.3 练习（与 CYD 固件同源）
- 底部新增 **练习** Tab，四个模式：
  - **背诵**：21 天内的词加权洗牌，本周词出现两次；只翻阅，不计分
  - **检测**：21 天内且 `pass ≤ 3`，按「越不熟权重越高」不放回抽；先 SHOW 再自评
  - **周背诵 / 周检测**：先选周，再用该周全部词
- 判分与固件一致：**认识** → `pass+1`（上限 250）、`recent=0`；**忘记** → `pass=0`（周检测额外 `recent=1`）
- 练完写回手机词库，下次同步按「新增 pass 累加」合并到设备

### 2. 同步（Tab 2，WiFi / 设备热点）
| 操作 | 请求 | 说明 |
|---|---|---|
| 测试连接 | `GET /ping` + `GET /status` | 显示设备词数、设备日期 |
| 上传到设备 | `POST /upload` (text/plain) | **先拉取设备词库合并 pass，再整体上传** |
| 从设备下载 | `GET /words.txt` | 按 `en` 合并；**pass 按“双方新增累加”**，任一方忘记则归零 |
| 校准设备时间 | `GET /setdate?d=<epochDay>` + `GET /time?epoch=<秒>` | 保证设备按正确日期分周 |
| 记住地址 | 本地 `config.txt` | 下次打开自动填入 |

> 上传前会先 `setdate` 校准设备日期，与 Android 版行为一致。

---

## 二、目录

```
zhixia-words/
├── AppScope/                     # 应用级配置（bundleName、图标、名称）
├── entry/src/main/
│   ├── module.json5              # 权限（INTERNET）、Ability 声明
│   └── ets/
│       ├── entryability/EntryAbility.ets
│       ├── pages/Index.ets       # 底部两个 Tab
│       ├── pages/WordPage.ets    # 词库 CRUD + 周筛选 + 自动查词
│       ├── pages/SyncPage.ets    # 同步 + API Key + 批量补词
│       ├── model/Types.ets       # Word 结构、txt 解析/序列化、周计算
│       ├── model/WordStore.ets   # 本地 words.txt 读写
│       ├── model/Config.ets      # 设备 IP / DeepSeek Key 持久化
│       ├── net/DeviceApi.ets     # 设备 HTTP 封装
│       └── net/DictApi.ets       # DeepSeek 查词
├── build-profile.json5           # 签名配置（空，交给 DevEco 自动签名）
├── build.ps1                     # 命令行编译脚本
└── dist/                         # 已编译的未签名 HAP（参考用）
```

---

## 三、编译

### 方式 A：DevEco Studio（推荐）
1. `File → Open` 选择本目录 `zhixia-words`
2. 等待右下角 Sync 完成（首次会下载 hvigor 依赖）
3. `Build → Build Hap(s)/APP(s) → Build Hap(s)`

### 方式 B：命令行
```powershell
.\build.ps1
# 或指定 DevEco 路径
.\build.ps1 -DevEco "D:\huawei_dev\DevEco Studio"
```
产物：`entry/build/default/outputs/default/entry-default-unsigned.hap`

---

## 四、装到 HarmonyOS 7（关键步骤）

纯血鸿蒙不认 APK，HAP **必须签名**；未签名的包不能安装。

### 1. 自动签名（绑定你的手机 UDID）
1. 注册并**实名认证**华为开发者账号
2. 手机：`设置 → 关于本机` 连点「版本号」开启开发者模式；
   `设置 → 系统和更新 → 开发人员选项` 打开 **USB 调试**
3. USB 连接电脑，DevEco 识别到设备
4. DevEco：`File → Project Structure → Signing Configs`
   勾选 **Automatically generate signature**，登录华为账号
5. 点 **Run** 即可安装并启动

### 2. 或命令行安装
```powershell
$hdc = "D:\huawei_dev\DevEco Studio\sdk\HarmonyOS-NEXT-DB2\openharmony\toolchains\hdc.exe"
& $hdc list targets
& $hdc install -r "entry\build\default\outputs\default\entry-default-signed.hap"
```

配置好签名后，也可以直接双击 **`安装到手机.bat`**（等价于 `install.ps1`）：
自动编译 → 找签名包 → `hdc install` → 启动应用。

### 3. 注意事项
- 调试证书 / Profile **绑定设备 UDID**，换手机要重签；证书有有效期，到期重签
- 想发给别人用：只能走 AGC 内测 / 上架，或企业分发
- 本机 DevEco 是 5.0.3（2024 年，SDK API 12）。**如果连不上 HarmonyOS 7 手机**：
  升级 DevEco 到与手机匹配的版本，重新打开本工程，把 `build-profile.json5` 里的
  `compatibleSdkVersion` 改成新 SDK 版本即可，**ets 源码不用改**

---

## 五、设备怎么连

- **热点模式（最简单）**：手机连 `WordDevice` / `12345678`，地址填 `192.168.4.1`
- **同一路由器**：设备 Words 页底部会显示 `sync: 192.168.x.x`，填这个 IP
- 上传是**整库覆盖**：设备上手动加的词会丢，先「从设备下载」再上传

---

## 六、数据格式

```
en \t ph \t cn \t date \t pass \t recent
apple	/ˈæpl/	n. 苹果	2026-11-08	2	1
```

与固件 `words.h` 的 `Word` 结构和 `/upload`、`/words.txt` 完全一致。
`date` 是录入日期（yyyy-MM-dd），设备按它的周一日期分周、按周龄加权复习。

---

## 七、已知限制 / 下一步

- ❌ 没有 OCR 拍照录入（Android 版用 ML Kit + DeepSeek；鸿蒙可用 Core Vision Kit 补）
- ❌ 没有 BLE 同步（设备支持 NUS：`GET` / `PUT <len>` / `DATE <days>` / `PING`，
  可用 `@kit.ConnectivityKit` 的 `ble` 补上，免去切热点）
- ❌ 没有回收站 / 周重命名 / 整周移动（Android 版有，本地删就是删）
- ⚠️ 词库上限受设备固件限制：每组 150 词、最多 60 周
