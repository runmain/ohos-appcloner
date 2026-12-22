# HarmonyOS 版 APK 底部 Dock 避让工具｜详细技术需求文档

- **文档版本**：v1.0
- **适用宿主平台**：HarmonyOS 5+ / HarmonyOS NEXT（API 12+，Stage 模型，纯血鸿蒙 `arm64-v8a`）
- **目标产物运行平台**：Android 9（API 28）车机
- **需求基线来源**：[apk-dock-padding.md](./apk-dock-padding.md)、[proposal.md](./changes/apk-dock-padding/proposal.md)、[design.md](./changes/apk-dock-padding/design.md)
- **前置说明**：若宿主手机为 HarmonyOS 2/3/4（兼容 AOSP 版本），可直接安装运行现有 Android 版工具 APK，无需使用本方案；本文档面向**不再兼容运行 APK 的纯血鸿蒙（HarmonyOS NEXT）应用（`.hap`）**。

---

## 1. 背景、目标与范围边界

### 1.1 业务目标

在 **HarmonyOS 5+（API 12+）手机**上运行一个纯离线原生鸿蒙应用（HAP），导入本地原始单体 Android APK，按用户输入的底部留白比例进行离线加工、对齐、签名与校验，导出新的 `.apk` 文件供用户手动传输并安装到 **Android 9（API 28）车机**上运行。

加工后的 APK 在车机端运行时，会在每个受支持的 `Activity` 主窗口底部按指定比例缩小可用内容区域，使原本可能被车机底部 Dock 遮挡的交互控件移出遮挡区。

### 1.2 核心范围（In-Scope）

1. **宿主工具**：纯离线运行的 HarmonyOS NEXT 原生应用（ArkTS + Native C++/NAPI），不依赖网络，不要求手机安装桌面 JDK、Android SDK 或第三方命令行工具。
2. **输入对象**：用户有权修改、原本可在目标车机运行的标准单体 `.apk`；原始文件始终只读，每次生成均重新读取同一原始 APK。
3. **包身份与资源保留**：保持原始 `packageName` 与 `versionCode` 不变；不重编译 `AndroidManifest.xml`、`resources.arsc`、`res/`、`lib/`，确保资源与原生库解压后逐项字节完全一致。
4. **持久签名身份**：基于鸿蒙设备硬件/系统安全密钥库（HUKS）持久复用同一份 RSA-2048 密钥与自签名 X.509 证书，以证书 SHA-256 指纹作为身份标识；仅启用 **APK Signature Scheme v2** 并满足 API 28 校验要求。
5. **留白机制**：通过向目标 APK 的 DEX 注入 API 28 兼容运行时逻辑，在 Activity 主窗口内容根节点施加静态底部 padding，缩小可用内容区，保留原窗口背景。

### 1.3 明确非目标（Out-of-Scope）

- **不支持** split APK、`.apks`、`.xapk`、`.aab` 或多包容器输入，预检阶段必须明确拒绝。
- **不绕过**原应用的签名校验、完整性校验、反篡改机制、加固保护或 Android 平台安装保护；加固 APK 不在首版支持范围。
- **不支持**修改目标包名、修改 `versionCode`、修改业务资源或窗口背景。
- **不承担**手机投屏、车机镜像、远程安装、车机端服务驻留或系统 Dock 控制。
- **不承担**在鸿蒙手机本机安装运行目标 Android APK（纯血鸿蒙不支持运行 APK）。
- **不提供**签名私钥导出、PKCS#12/PEM 导入、多证书切换或跨设备密钥迁移。
- **不处理**独立 `Dialog`、`PopupWindow`、输入法窗口或非 Activity 窗口。
- **不改造**鸿蒙 `.hap` 应用自身的 Dock 避让。

---

## 2. 用户操作流程与功能需求（ArkUI 层）

### 2.1 端到端操作流程

1. **导入原始 APK**：用户点击“选择原始 APK”，通过鸿蒙系统文件选择器（`DocumentViewPicker.select`）选取本地 `.apk` 文件。工具将只读内容流式拷贝到应用沙箱临时工作区用于校验与加工，不修改原文件。
2. **设置底部留白比例**：用户输入目标留白比例（如 `10%`），或使用滑块/快捷按钮选择。工具实时校验合法性。
3. **离线生成加工包**：用户点击“开始离线生成”，后台并发线程执行 **预检与 AXML 解析 → DEX 分析与注入 → ZIP 重打包与 4B/4KiB 对齐 → HUKS APK v2 签名 → 完整性与身份自校验**；前台展示不可误触取消的进度弹窗与分阶段状态文案。
4. **校验通过与暂存**：全部门禁校验通过后，将已签名产物写入应用私有暂存目录并记录在历史列表，界面切换为“已生成，等待导出”。任一步失败则立即中止、清理本次临时工作目录并展示结构化错误原因，**绝不把失败产物标为成功或放入可导出列表**。
5. **导出到用户指定目录**：用户点击“导出”，通过系统文件选择器（`DocumentViewPicker.save`）指定目标位置和文件名。仅当字节完整写入目标 URI 后，界面才标记为“已导出”。取消保存时保持“已生成，等待导出”。
6. **手动安装到车机**：用户自行通过 U 盘、局域网或互传工具将导出的 `.apk` 发送到 Android 9 车机手动安装。
   - 若车机已装异签名原版，平台会阻止覆盖；首次切换需用户手动卸载原版（本地数据会清除）。
   - 若调整比例，用户必须重新选择同一份**原始 APK** 再次生成；在同设备密钥生命周期内生成的加工包（同包名、同 `versionCode`、同证书）可在车机覆盖安装旧加工版并保留数据。

### 2.2 留白比例输入规格

| 规则项 | 规格要求 |
| --- | --- |
| 合法范围 | `0%` 至 `99.9%`，最多一位小数（可带或不带尾部 `%` 号，首尾空白忽略） |
| 内部表示 | 统一换算为整数十分之一百分点 `ratioTenths ∈ [0, 999]`（如 `10%` → `100`，`12.5%` → `125`），全程整数运算，杜绝浮点误差 |
| 非法输入 | 空值、负数、正号前缀（`+10`）、非数字、超过一位小数（如 `10.25`）、`100%` 及更大值必须**明确报错并阻止生成**，禁止自动四舍五入或截断 |
| 交互控件 | 文本输入框（精确到 `0.1%`）+ 滑块（`0–99` 整数档联动）+ 快捷按钮（`0%`、`5%`、`10%`、`15%`） |

### 2.3 历史暂存列表需求

- 校验通过的产物按 `<源文件名去后缀>-dock-<ratioTenths>-tenths.apk` 命名保存在应用沙箱私有暂存目录（如 `context.filesDir + "/staging"`）。
- 列表按生成时间倒序展示：文件名、留白比例徽标（如 `留白: 10.0%`）、文件大小、生成时间。
- 每条记录支持：**再次导出**（调用 `DocumentViewPicker.save`）与**删除**。
- **不可变性约束**：历史列表中的暂存包**禁止**作为新一轮加工的输入源；UI 上必须与“选择原始 APK”明确隔离，且 DEX 预检层会对已含运行时 helper 类的 APK 强制拒收。

### 2.4 状态机定义

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> InputSelected : 选择本地 APK（只读 URI）
    InputSelected --> Validating : 点击生成（比例校验通过）
    Validating --> Transforming : 单体 APK / AXML / ZIP 预检通过
    Transforming --> RepackingAndAligning : DEX 注入并复核通过
    RepackingAndAligning --> Signing : 资源字节一致且 4B/4KiB 对齐通过
    Signing --> Verifying : HUKS APK v2 签名完成
    Verifying --> ReadyToExport : v2 验签 / 包身份 / 对齐全部通过
    ReadyToExport --> Exporting : 用户在系统选择器确认保存路径
    Exporting --> Exported : 字节写入目标 URI 完成
    Exported --> ReadyToExport : 再次导出或操作历史列表
    ReadyToExport --> InputSelected : 修改比例或重新选择原始 APK

    Validating --> Failed : 预检失败
    Transforming --> Failed : DEX 安全校验或注入失败
    RepackingAndAligning --> Failed : ZIP/资源哈希/对齐失败
    Signing --> Failed : HUKS 或 v2 签名失败
    Verifying --> Failed : 自校验不通过
    Exporting --> ReadyToExport : 用户取消保存或写入失败（保留已校验暂存包）
    Failed --> InputSelected : 清理本次临时目录并展示阶段化错误
```

---

## 3. 目标车机端运行时留白行为规格

目标产物安装到 Android 9（API 28）车机后，其运行时行为与 Android 版保持 **100% 一致**：

| 行为维度 | 规格要求 |
| --- | --- |
| 计算基准 | 使用运行时 Activity 主窗口未施加本工具留白前的高度 `H = decorView.getHeight()`；不使用手机屏幕高度或车机整屏高度 |
| 计算公式 | 整数四舍五入：`extra = (H * ratioTenths + 500) / 1000`（单位 px）；当 `H <= 0` 或 `ratioTenths == 0` 时 `extra = 0` |
| 布局方式 | 作用于 Activity 内容根节点 `android.R.id.content`（必须为 `ViewGroup`），通过 `setPadding(left0, top0, right0, bottom0 + extra)` 缩小子内容可用区域；**严禁**在底部绘制遮挡条/纯色蒙层伪造留白 |
| 基线与防叠加 | 首次绑定某个 `(decor, content)` 时记录原始四向 padding `(left0, top0, right0, bottom0)` 作为不可变基线；后续切回前台、窗口尺寸变化、重复 `onResume` 均基于 `bottom0` 重算，绝不叠加 |
| 背景保留 | 不修改窗口背景、主题、`resources.arsc` 或任何 Drawable，保留原应用背景绘制层级 |
| 尺寸变化响应 | 注册 `decorView.addOnLayoutChangeListener`，窗口高度改变时自动按新 `H` 重算；仅当 `bottom` 值变化时才调用 `setPadding` 避免无效重绘 |
| Dock 状态解耦 | 留白比例静态生效，不监听、不依赖任何车机厂商 Dock API；Dock 收起后仍保留留白 |
| 窗口范围 | 覆盖所有可安全注入的具体 `android.app.Activity` 子类主窗口（不限于启动页）；独立 `Dialog`、`PopupWindow`、IME 窗口不在处理范围内 |
| API 兼容性 | 注入运行时代码仅允许调用 **Android API 28 及以下公开标准 SDK API**（`Activity.getWindow`、`Window.getDecorView`、`Activity.findViewById`、`View.getHeight`、`ViewGroup.getPadding*`/`setPadding`、`View.addOnLayoutChangeListener`、`WeakHashMap`、`android.util.Log`） |

---

## 4. 系统总体架构与模块划分

### 4.1 分层架构图

```mermaid
flowchart TD
    subgraph UI["ArkTS 层（UI 与系统 Kit 交互）"]
        A1["MainPage (ArkUI)<br/>文件选择 / 比例控制 / 进度弹窗 / 历史列表"]
        A2["RatioValidator & StateMachine<br/>参数校验 / 状态流转 / 暂存管理"]
        A3["CoreFileKit<br/>DocumentViewPicker & file.fs 沙箱读写"]
        A4["Worker / TaskPool<br/>后台非阻塞调度 & 进度回传"]
    end

    subgraph NAPI["NAPI 桥接层 (libapk_dock_engine.so)"]
        B1["Native Entry (N-API)<br/>参数封送 / 异步回调 / 错误码映射"]
    end

    subgraph CORE["Native C++ 核心引擎（静态编入 .so）"]
        C1["Precheck & AXML Reader<br/>ZIP 预检 / 二进制 Manifest 解析"]
        C2["DEX Transformer (AOSP slicer)<br/>跨 DEX 继承图 / onResume 插桩 / Helper 合并"]
        C3["ZIP Repacker & Aligner (minizip-ng)<br/>去旧签名 / 哈希核验 / 4B & 4KiB 对齐"]
        C4["APK v2 Signer & Verifier<br/>1 MiB 分块 SHA-256 / Signing Block v2 / 全量门禁校验"]
        C5["Cert & Crypto Adapter (mbedTLS)<br/>X.509 v3 自签证书封装 / SHA-256 / RSA 验签"]
    end

    subgraph SYS["HarmonyOS 系统 Native 能力（不打入 HAP）"]
        S1["HUKS NDK (libhuks_ndk.z.so)<br/>不可导出 RSA-2048 密钥生成与签名"]
        S2["System zlib (libz.so)"]
    end

    subgraph RES["HAP 静态资源 (resources/rawfile/)"]
        R1["runtime_helper.dex<br/>预编译 API 28 车机端运行时 Helper"]
    end

    A1 --> A2
    A2 --> A3
    A2 --> A4
    A4 --> B1
    B1 --> C1 --> C2 --> C3 --> C4
    R1 -.只读注入.-> C2
    C4 --> C5
    C5 --> S1
    C3 --> S2
    C2 --> S2
```

### 4.2 线程与并发模型

- **主线程（ArkUI 线程）**：仅负责界面渲染、输入校验、调用系统 `DocumentViewPicker`、接收进度回调更新弹窗，**严禁**执行大文件拷贝、ZIP 解压缩、DEX 改写或密码学运算。
- **后台线程**：
  - 导入/导出文件流式拷贝：使用 ArkTS `TaskPool`（拷贝 160 MB APK 期间实时更新状态，不阻塞 UI）。
  - 核心 APK 加工流水线：通过 **NAPI `napi_create_async_work`** 在 Native 独立工作线程执行，通过 `napi_threadsafe_function` 向 ArkTS 主线程推送 5 阶段进度百分比与文案。
- **互斥约束**：同一时刻只允许运行一个加工任务；任务执行期间禁用“开始生成”与“切换输入文件”按钮。

---

## 5. HAP 打包依赖清单与工程目录规范

### 5.1 必须打包装进 `.hap` 的依赖（打包物清单）

| HAP 内路径 | 依赖模块 | 职责说明 | 推荐选型与许可证 | 预估增量体积（`arm64-v8a`） |
| --- | --- | --- | --- | --- |
| `libs/arm64-v8a/libapk_dock_engine.so` | **① DEX 解析与插桩引擎**（静态合入） | 替代 `dexlib2`/`smali`：解析所有 `classes*.dex`、构建跨 DEX 继承图、对 `onResume()V` 做二进制字节码插桩并重算偏移与校验和 | **Google AOSP `dexter/slicer`**（纯 C++17，Apache 2.0） | ~350–600 KB |
| 同上（静态合入） | **② ZIP 容器读写库** | 读取原始 APK、按流式写入新 ZIP、支持自定义 `extra` 字段控制绝对数据偏移 | **`minizip-ng`**（C，zlib 协议，底层动态链接系统 `libz.so`） | ~120–200 KB |
| 同上（静态合入） | **③ 密码学与 X.509 证书库** | ① 首次生成自签名 X.509 v3 DER 证书；② 计算 1 MiB 分块 SHA-256 与资源 SHA-256；③ 本地解析 X.509 并执行 RSA-2048 验签 | **`mbedTLS` 3.x**（C，Apache 2.0 / GPL-2.0 双许可，选用 Apache 2.0；仅裁剪启用 SHA256/RSA/X509/ASN1） | ~300–500 KB |
| 同上（静态合入） | **④ APK v2 签名与校验模块** | 替代 `apksig`：实现 APK Signing Block v2（`0x7109871a`）生成与 API 28 门禁校验 | 项目自研 C++17 模块（约 600–900 行） | ~50–100 KB |
| 同上（静态合入） | **⑤ 二进制 AXML 只读解析器** | 替代 `PackageManager`：解析 `AndroidManifest.xml` 提取 `package`、`versionCode`、`versionCodeMajor`、`split`、`extractNativeLibs` | 项目自研 C++17 模块（约 250–350 行） | ~30–50 KB |
| `libs/arm64-v8a/libc++_shared.so` | **⑥ C++ 标准库运行时** | HarmonyOS NDK C++ STL 动态运行时 | HarmonyOS NDK 自带（若配置静态链接 STL 且仅单 `.so` 可进一步合并） | ~1.0–1.5 MB |
| `resources/rawfile/runtime_helper.dex` | **⑦ 车机端运行时 Helper DEX** | 包含 `DockPaddingRuntime` 与 `DockPaddingMath` 两个已编译类（兼容 Android API 28） | 构建 HAP 前由桌面 Android `javac` + `d8 --min-api 28` 预编译并版本锁定入库 | ~4–8 KB |

> **总增量体积预估**：`arm64-v8a` 单架构打入 HAP（ZIP 压缩后）总增量约 **1.5 MB – 3.5 MB**。若需支持鸿蒙模拟器调试，可在 Debug 构建中额外编译 `libs/x86_64/`，Release 包仅保留 `arm64-v8a`。

### 5.2 备选技术路线对比（C++ vs Rust）

| 维度 | **方案 A：C++17 + AOSP `slicer`（推荐）** | 方案 B：Rust + 自研 DEX 重写器 |
| --- | --- | --- |
| DEX 插桩可靠性 | **极高**：`slicer` 是 Google 官方专为 Dalvik 字节码插桩打造的 C++ 库，内置控制流、寄存器重算、`try/catch`、`switch` 偏移修正 | **中（风险较高）**：Rust 社区缺乏成熟的 DEX 写回插桩库，需手写完整 Dalvik 指令编码/分支重定位/异常表修正逻辑 |
| HarmonyOS NDK 集成 | **原生一等支持**：DevEco Studio 内置 CMake + Clang 工具链，零额外桥接成本 | 需额外配置 `aarch64-unknown-linux-ohos` Rust 工具链与 `ohos-rs` / `napi-rs` 绑定 |
| HAP 增量体积 | 约 1.5–3.5 MB | 约 1.2–3.0 MB（免 `libc++_shared.so`） |
| 结论 | **首版采用方案 A**，把最高工程风险（DEX 字节码正确性）降到最低 | 仅在团队强 Rust 背景且愿承担 DEX 指令集维护成本时考虑 |

### 5.3 无需打入 `.hap` 的鸿蒙系统能力与权限约束

- **直接调用的鸿蒙系统 Kits / NDK 动态库**：
  - `@kit.CoreFileKit`：`picker.DocumentViewPicker`、`@ohos.file.fs`
  - `@kit.UniversalKeystoreKit` / NDK **`libhuks_ndk.z.so`**（`huks/native_huks_api.h`）：设备持久 RSA-2048 私钥生成与签名
  - NDK 系统 **`libz.so`**：zlib 压缩/解压与 CRC32
  - NDK 系统 **`librawfile.z.so`**（`rawfile/raw_file_manager.h`）：Native 层直接读取 `rawfile/runtime_helper.dex`（或由 ArkTS 读成 `ArrayBuffer` 传入）
  - NDK 系统 **`libhilog_ndk.z.so`**：受控诊断日志（禁止输出敏感数据与私钥）
  - ArkUI / `@kit.AbilityKit` / `@kit.ArkTS`（`taskpool`）
- **ArkTS 三方 OHPM 依赖**：**0 个强依赖**。
- **权限声明约束（`module.json5`）**：
  - **禁止声明** `ohos.permission.INTERNET`（硬性离线门禁）。
  - **禁止申请**全盘存储遍历权限；文件导入与导出全部通过系统 `DocumentViewPicker` 授权单次只读/可写 URI 完成。

### 5.4 推荐工程目录结构

```text
harmonyos-appcloner/
├── build-profile.json5
├── entry/
│   ├── build-profile.json5              # 配置 externalNativeOptions / abiFilters: ["arm64-v8a"]
│   └── src/main/
│       ├── module.json5                 # 不声明 INTERNET 权限
│       ├── resources/
│       │   └── rawfile/
│       │       └── runtime_helper.dex   # 预编译好的 API 28 车机运行时 DEX + 构建校验清单
│       ├── ets/
│       │   ├── entryability/EntryAbility.ets
│       │   ├── pages/MainPage.ets       # 主界面、比例控件、进度弹窗、历史列表
│       │   ├── model/
│       │   │   ├── GenerationState.ets  # 状态机与阶段错误定义
│       │   │   ├── RatioParser.ets      # 0–99.9% 严格校验（→ 0..999）
│       │   │   └── HistoryStore.ets     # staging 目录扫描、命名解析、删除
│       │   └── service/
│       │       ├── FileBridge.ets       # DocumentViewPicker 导入/导出与流式沙箱拷贝
│       │       └── ApkProcessor.ets     # 封装 NAPI 异步调用与进度事件分发
│       └── cpp/
│           ├── CMakeLists.txt
│           ├── types/libapk_dock_engine/index.d.ts
│           ├── napi_entry.cpp           # N-API 异步工作线程与进度回调桥接
│           ├── core/
│           │   ├── pipeline.h/.cpp      # 五阶段流水线编排与原子清理
│           │   ├── axml_reader.h/.cpp   # 二进制 AndroidManifest.xml 只读解析
│           │   ├── dex_transformer.h/.cpp   # 基于 AOSP slicer 的跨 DEX 分析与注入
│           │   ├── zip_repacker.h/.cpp  # 去旧签名、资源字节一致性、4B/4KiB 对齐
│           │   ├── huks_signer.h/.cpp   # OH_Huks RSA-2048 持久密钥 & 自签 X.509 证书管理
│           │   ├── apk_v2_signer.h/.cpp # APK Signing Block v2 签发
│           │   └── apk_v2_verifier.h/.cpp   # API 28 v2 验签 + 包身份 + 对齐总门禁
│           └── third_party/
│               ├── slicer/              # 锁定 commit 的 AOSP dexter/slicer 源码
│               ├── minizip-ng/          # 锁定版本源码
│               └── mbedtls/             # 锁定版本源码（裁剪配置）
└── tools/
    ├── build_runtime_helper.sh          # 编译 runtime_helper.dex 并输出 SHA-256
    └── native_cli_runner/               # 桌面宿主机（macOS/Linux）直接编跑 core/ 与 apksigner 对拍
```

---

## 6. 五大核心 Native 模块详细技术规格

### 6.1 输入预检与二进制 AXML 只读解析器（`axml_reader`）

**职责**：在不依赖 Android `PackageManager` 的前提下，验证输入合法性并提取包身份元数据。

1. **ZIP 容器预检**：
   - 验证存在合法 EOCD 与中央目录（Central Directory），拒绝损坏 ZIP、截断文件、重复条目名。
   - 检查全部条目的通用位标志（bit 0），发现任何加密条目立即拒绝。
   - 检查必选条目：`AndroidManifest.xml` 与 `classes.dex` 必须存在；探测所有匹配 `^classes([2-9]|[1-9][0-9]+)?\.dex$` 的 DEX 列表并校验连续编号；拒绝 `.aab`/`.apks`/`.xapk` 特征结构（如 `base.apk`、`BundleConfig.pb`、`manifest.json` 伪装容器）。
   - 验证每个 `classes*.dex` 头部魔数符合标准 DEX 格式（`dex\n035\0` 至 `dex\n040\0`）且长度合法。
2. **二进制 AXML 解析规则**：
   - 解析 `RES_XML_TYPE (0x0003)` 头部、`RES_STRING_POOL_TYPE (0x0001)`（兼容 UTF-8 与 UTF-16LE 字符串池）、`RES_XML_RESOURCE_MAP_TYPE (0x0180)` 及首个 `RES_XML_START_ELEMENT_TYPE (0x0102)`（`<manifest>` 标签）。
   - 提取字段：
     - `package`（字符串属性）：必须非空。
     - `android:versionCode`（资源 ID `0x0101021b`，uint32）与可选 `android:versionCodeMajor`（资源 ID `0x01010576`，uint32），合成 64 位 `longVersionCode = (major << 32) | minor`。
     - `split` 属性：若 `<manifest>` 存在非空 `split` 属性，判定为 split APK 并**拒绝**。
     - `android:extractNativeLibs`（位于 `<application>`，资源 ID `0x010104ea`，可选记录用于诊断；无论该值为何，输出策略对 `lib/**/*.so` 统一保证 4 KiB 页对齐存储）。
3. **身份一致性核验**：
   - 签名完成后，必须重新打开**最终输出 APK** 调用同一 `axml_reader` 提取 `package` 与 `longVersionCode`，逐字段比对与输入 APK 完全一致；不一致则失败。

---

### 6.2 DEX 跨文件类层次分析与二进制插桩引擎（`dex_transformer`）

**职责**：替代 Android 版 `baksmali`/`smali` 文本链路，直接对 DEX 二进制结构安全插桩。

#### 6.2.1 跨 DEX 类继承图构建

1. 解析原始 APK 内**全部** `classes*.dex` 的 `class_defs`、`type_ids`、`string_ids`。
2. 建立全局映射 `descriptor -> ClassMeta { dex_index, super_descriptor, access_flags }`。
3. **Fail-closed 安全检查**：
   - 若发现任意两个 DEX（或同 DEX）存在重复 `class_def` 描述符 → 拒绝。
   - 若输入中已存在 `Lcom/appcloner/dockpadding/runtime/DockPaddingRuntime;` 或 `Lcom/appcloner/dockpadding/core/DockPaddingMath;` → 判定为已加工包，**拒绝重复加工**。
   - 沿 `super_descriptor` 向上追踪判断 `isActivity(desc)` 时做环路检测；若出现继承成环 → 拒绝。
4. **候选类判定**：
   - 仅选择直接或间接继承 `Landroid/app/Activity;`、且非 `ACC_ABSTRACT`、非 `ACC_INTERFACE` 的具体应用类。
   - 不修改 framework 类、不处理 `Dialog`/`PopupWindow`/`Service`/`BroadcastReceiver`/`Fragment`。

#### 6.2.2 `onResume()V` 安全插桩规则

对每个命中的具体 Activity 类，检查其自身 `direct_methods` / `virtual_methods` 中是否声明了签名为 `onResume()V` 的方法：

- **未声明 `onResume()V`**：跳过，不合成覆盖方法（其运行时沿已注入的安全基类继承 hook；若整个 APK 所有命中类均无任何可安全注入的 `onResume()V`，则 `patchedActivities == 0`，流程失败报错）。
- **已声明 `onResume()V`**：
  1. **禁止修饰符检查**：若方法带有 `ACC_ABSTRACT`、`ACC_NATIVE`、`ACC_FINAL`、`ACC_STATIC` 或没有 `code_item` → 判定为不安全方法，**整包 fail-closed 失败**。
  2. **调用点定位**：使用 `slicer` 解码方法字节码（LIR），定位第一条 `invoke-super` 调用 `onResume()V` 且首参数为 `p0`（`this`）的指令（覆盖 `invoke-super` `0x6f` 与 `invoke-super/range` `0x75`）。若不存在此类 `invoke-super` → 判定为不安全控制流，**fail-closed 失败**。
  3. **指令注入（紧跟在 `invoke-super` 之后）**：
     - 分配一个不破坏现有活变量与参数映射的局部寄存器 `vRatio`（通过 `slicer` 的 Scratch 寄存器分配机制，`registers_size` 增量重算，确保 `outs_size >= 2`）；
     - 写入常量加载指令：`const/16 vRatio, ratioTenths`（范围 `0..999`，总在 `const/16` 合法区间内）；
     - 写入静态调用指令：`invoke-static {p0, vRatio}, Lcom/appcloner/dockpadding/runtime/DockPaddingRuntime;->attach(Landroid/app/Activity;I)V`；
     - **高位寄存器边界处理**：若分配后 `p0 >= 16` 或 `vRatio >= 16`，自动使用安全寄存器搬移（`move-object/from16` 到低位临时寄存器）或 `invoke-static/range` 满足 Dalvik 4-bit 寄存器编码约束，绝不生成非法字节码。
  4. **结构重定位**：由 `slicer` 自动完成新指令偏移更新、`if-*`/`goto` 短跳升级、异常 `try_item` 与 `catch_handler` 偏移修正、`packed-switch`/`sparse-switch` 4 字节对齐及 `debug_info` 行号表同步。

#### 6.2.3 Helper DEX 注入与 64K 限额处理

- 预编译产物 `resources/rawfile/runtime_helper.dex` 包含且仅包含两个类：
  - `Lcom/appcloner/dockpadding/core/DockPaddingMath;`
  - `Lcom/appcloner/dockpadding/runtime/DockPaddingRuntime;`
- **并入策略**：
  1. **默认主路径**：将上述两个类的全部定义与引用并入主 `classes.dex`（校验并入后 `classes.dex` 的 `string_ids`、`type_ids`、`method_ids`、`field_ids` 均严格 `< 65535`）。
  2. **64K 溢出处理策略**（大包如百度地图可能接近主 DEX 方法数上限）：
     - 若并入主 `classes.dex` 后任一索引表超 65535，**不强行破坏主 DEX**；而是将 `runtime_helper.dex` 直接作为新的末位 `classes{N+1}.dex` 追加进 APK（目标车机为 Android 9 / API 28，ART 原生自动加载所有 `classes*.dex`，无需额外 MultiDex 引导代码），并在生成报告中显式记录 `helperDexMode = "appended_dex"`。
     - *(注：在验证脚本对拍时，须允许 `output_dexes == source_dexes` 或 `output_dexes == source_dexes + [classes{N+1}.dex]` 两种合法结果。)*
- **按需重写优化**：对于**未发生任何类改写且未并入 Helper** 的 `classesK.dex`，直接复用原始字节，不重新编码，显著降低内存与耗时。
- **写出后复核**：对所有新生成/改写的 `classes*.dex`，重新计算并写入正确的 DEX Header `file_size`、SHA-1 签名与 Adler32 校验和，并**重新用解析器完整读回一次**校验头部、索引表顺序、类定义与方法字节码合法性，任一错误立即失败。

---

### 6.3 ZIP 重打包、资源保留与页对齐引擎（`zip_repacker`）

**职责**：1:1 复现并强化 [ZipRepacker.java](file:///Users/runmain/workspace/appcloner/app/src/main/java/com/liuliu/cloner/core/ZipRepacker.java) 的字节保留与对齐契约，支持百兆级 APK 流式低内存处理。

1. **条目处理策略**：
   - **移除旧签名条目**：过滤 `META-INF/MANIFEST.MF` 以及 `META-INF/` 下后缀为 `.SF`、`.RSA`、`.DSA`、`.EC`（大小写不敏感）的旧签名文件；保留 `META-INF/` 下的其他非签名业务元数据（如 `META-INF/services/**`、Kotlin/库版本文件）。
   - **替换 DEX**：写入 `dex_transformer` 产出的已修改 `classes*.dex`（默认 `DEFLATED` 压缩），及可能追加的 `classes{N+1}.dex`。
   - **原样保留条目**：`AndroidManifest.xml`、`resources.arsc`、`res/**`、`lib/**`、`assets/**` 及其他未知条目全部按原始解压字节复制，不得静默删除未知文件。
2. **存储方式与对齐规则（必须先于签名完成）**：
   - `resources.arsc`（非目录）：强制 `ZIP_STORED`（不压缩），数据区起始偏移必须满足 **`data_offset % 4 == 0`**。
   - `lib/**/*.so`（非目录）：强制 `ZIP_STORED`（不压缩），数据区起始偏移必须满足 **`data_offset % 4096 == 0`**（4 KiB 页对齐）。
   - **标准 ZIP Extra 对齐算法**：
     - 设当前写入位置为 `pos`，本地文件头固定 `30` 字节，文件名 UTF-8 字节长为 `nameLen`，基础数据偏移 `base = pos + 30 + nameLen`。
     - 计算 `pad = (alignment - (base % alignment)) % alignment`。
     - 若 `pad > 0`：由于 ZIP extra 字段采用 TLV 格式（2B Header ID + 2B Data Size + payload），若 `pad < 4` 则 `pad += alignment`；写入标准 Android APK 对齐扩展头 ID `0xd935`（小端字节 `0x35, 0xd9`），Data Size 为 `pad - 4`（小端 uint16），后跟 `pad - 4` 个零字节。
     - 写入条目时严禁使用 Data Descriptor 漂移偏移，必须预先计算 CRC32、压缩后长度、未压缩长度并写入 Local File Header。
3. **资源与原生库字节一致性门禁**：
   - 读取原始 APK 时，流式计算所有追踪条目（`resources.arsc`、`res/**`、`lib/**`）解压后字节的 **SHA-256 与 byte length**。
   - 生成 unsigned-aligned APK 后，重新打开该输出 ZIP，对所有追踪条目逐项解压重算 SHA-256 与长度，并核验 `resources.arsc` 与 `lib/**/*.so` 的 `compression == STORED` 与实际 `data_offset` 对齐余数为 `0`。
   - 任何一项缺失、长度变化、哈希不等或对齐偏差均立即判定失败。

---

### 6.4 设备持久密钥与自签名 X.509 证书管理（`huks_signer`）

**职责**：用鸿蒙 HUKS 等价替代 `AndroidKeyStore`，并补齐“自签名 X.509 证书生成与持久绑定”能力。

1. **HUKS 密钥规格**：
   - Key Alias：`apk_dock_padding_v1`（固定常量，UTF-8 字节串）
   - 算法：`OH_HUKS_ALG_RSA`
   - 密钥长度：`OH_HUKS_RSA_KEY_SIZE_2048`
   - 用途：`OH_HUKS_KEY_PURPOSE_SIGN | OH_HUKS_KEY_PURPOSE_VERIFY`
   - 摘要：`OH_HUKS_DIGEST_SHA256`
   - 填充：`OH_HUKS_PADDING_PKCS1_V1_5`
   - 存储方式：HUKS 持久化密钥，**私钥永不导出**。
2. **首次初始化与自签名 X.509 证书生成**（鸿蒙 HUKS 与 AndroidKeyStore 的核心差异）：
   - HUKS 生成 RSA 密钥对时**不会自动附带 X.509 证书**。
   - 初始化状态检查流程：
     1. 调用 `OH_Huks_IsKeyItemExist("apk_dock_padding_v1")` 与检查沙箱私有路径 `filesDir/signing/apk_dock_padding_v1.der`。
     2. **两者均不存在（首次运行）**：
        - 调用 `OH_Huks_GenerateKeyItem` 在 HUKS 内生成 RSA-2048 密钥对；
        - 调用 `OH_Huks_ExportKeyItem` 导出 X.509 SubjectPublicKeyInfo（SPKI）公钥；
        - 使用 `mbedTLS` 构造标准 X.509 v3 TBS Certificate：
          - Version：v3（`2`）
          - Serial Number：64-bit 安全随机正整数
          - Signature Algorithm：`sha256WithRSAEncryption`（OID `1.2.840.113549.1.1.11`）
          - Issuer & Subject：`CN=AppCloner Local Signer, O=AppCloner, OU=HarmonyOS`
          - Validity：`notBefore = 当前 UTC 时间 - 1 天`（防设备时钟微偏差），`notAfter = +30 年`（UTC/GeneralizedTime 按 RFC 5280 编码）
          - SubjectPublicKeyInfo：填入 HUKS 导出的 RSA-2048 公钥
          - Extensions：Basic Constraints `CA:FALSE`、Key Usage `digitalSignature`
        - 通过 `OH_Huks_InitSession` → `OH_Huks_UpdateSession` → `OH_Huks_FinishSession` 使用 HUKS 内部私钥对 TBS 字节执行 `RSA-PKCS1v1.5-SHA256` 签名；
        - 组装完整 DER 编码 X.509 证书，以临时文件 + `fsync` + `rename` 原子写入 `filesDir/signing/apk_dock_padding_v1.der`。
     3. **两者均存在（后续复用）**：
        - 读取 `.der` 证书，解析其公钥模数 `N` 与指数 `E`，与 `OH_Huks_ExportKeyItem` 返回的公钥比对；
        - 若一致，直接复用该证书，并计算证书 DER 字节的 SHA-256 十六进制指纹返回给上层报告；
        - 若**仅存其一或公钥不匹配**（沙箱文件损坏或异常清理）：按 fail-closed 报错并提示密钥状态异常，**不静默换新证书覆盖旧状态而不告知用户**。
3. **签名调用封装**：
   - 对外暴露纯签发原语 `signSha256Pkcs1v15(data, sigOut)`：由 Native 层经 `OH_Huks_*` 三段式会话完成，私钥全程停留在 HUKS 安全环境中，日志、内存转储与导出文件中均不出现私钥。
4. **生命周期语义**：
   - 首版不做密钥导出/导入/跨设备迁移；卸载应用、清除应用数据或更换设备后密钥生命周期重置，无法覆盖安装旧设备生成的加工包（与原需求一致）。

---

### 6.5 APK Signature Scheme v2 签名与全量自校验引擎（`apk_v2_signer` & `apk_v2_verifier`）

**职责**：严格遵循 [Android APK Signature Scheme v2 官方规范](https://source.android.com/docs/security/features/apksigning/v2)，仅启用 v2（禁用 v1、v3、v4），满足 API 28 安装校验要求。

#### 6.5.1 APK v2 签名算法流程

1. **解析并校验输入 unsigned-aligned APK 结构**：
   - 从文件尾反向搜索标准 EOCD 魔数 `0x06054b50`（确保无尾部伪造数据、无 ZIP64 扩展）。
   - 提取 `cd_offset`（Section 1 长度）、`cd_size`（Section 3 长度）、`eocd_offset`（Section 4 起始位置），断言 `cd_offset + cd_size == eocd_offset`。
   - 验证输入中不存在残留 APK Signing Block。
2. **计算 1 MiB 分块 Merkle-like SHA-256 摘要（`CONTENT_DIGEST_CHUNKED_SHA256`，签名算法 ID `0x0103`）**：
   - 对三个逻辑区段分别按 `1048576` bytes（1 MiB）顺序切片：
     - Section 1：`[0, cd_offset)`
     - Section 3：`[cd_offset, eocd_offset)`
     - Section 4：EOCD 字节副本，但将其内部偏移 `+16` 处的 `uint32 cd_offset` 临时置为 `cd_offset`（即最终 APK Signing Block 的起始位置，与原 Section 1 末尾一致）。
   - 对每个 chunk `i` 计算 `digest_i = SHA256(0xa5 || uint32_le(len(chunk_i)) || chunk_i)`。
   - 汇总全部 `N` 个 chunk 摘要，计算顶层摘要：`top_digest = SHA256(0x5a || uint32_le(N) || digest_0 || digest_1 || ... || digest_{N-1})`。
3. **构造 `signed data` 并调用 HUKS 签名**：
   - 按规范的 uint32 小端长度前缀嵌套格式拼装 `signed data`：
     - `digests`：`[ { signature_algorithm_id: 0x0103, digest: top_digest } ]`
     - `certificates`：`[ der_x509_certificate ]`
     - `additional attributes`：空序列 `[]`（不写入 v3 降级保护属性，与纯 v2 行为一致）
   - 调用 `huks_signer.signSha256Pkcs1v15(signed_data)` 获取 256 字节 RSA-2048 签名。
4. **封装 APK Signing Block 并写出最终 APK**：
   - 构造 `signer`：`len(signed_data) || signed_data || len(signatures) || [0x0103, sig] || len(public_key_spki) || public_key_spki`。
   - 构造 ID-Value Pair：ID = `0x7109871a`（v2 块标识），Value = `len(signers) || signer`。
   - 如需保持 APK Signing Block 总体对齐（含 Android `apksig` 4096 字节对齐 padding 块 `0x42726577`），计算追加 padding pair 使最终 Block 大小满足要求（且不破坏 Section 1 内已对齐的 `resources.arsc` 和 `.so` 偏移！因为 Signing Block 插在 Section 1 **之后**、CD **之前**，完全不影响前面所有条目的数据偏移）。
   - 写入 `size_of_block (uint64_le)` + ID-Value Pairs + `size_of_block (uint64_le)` + 16 字节魔数 `"APK Sig Block 42"`。
   - 按序流式写出：`Section 1` → `APK Signing Block` → `Section 3 (CD)` → 更新了 `cd_offset = old_cd_offset + signing_block_total_size` 的 `EOCD`。

#### 6.5.2 内置全量门禁校验器（`apk_v2_verifier`）

**在输出文件交由 UI 标记“可导出”之前，必须按顺序通过以下全部 6 项独立回读校验（任一项失败立即删除临时输出并报错）：**

1. **无 v1 遗留检查**：遍历输出 APK 中央目录，确认不含 `META-INF/*.SF`、`*.RSA`、`*.DSA`、`*.EC`、`MANIFEST.MF`。
2. **APK Signing Block 结构校验**：从输出文件尾定位 EOCD → 跳到 `cd_offset` 向前读取 `"APK Sig Block 42"` 魔数、校验首尾 `uint64 size_of_block` 相等、无越界与未知恶意截断；确认仅包含 v2 签名块 `0x7109871a`（及可选对齐填充块 `0x42726577`），不存在 v3（`0xf05368c0`/`0x1b93ad61`）块。
3. **v2 完整分块摘要复算**：独立流式重读最终 APK 的 Section 1、Section 3、修正后 EOCD，重算 1 MiB 分块 SHA-256，与 v2 块内 `digests[0x0103]` 逐字节比对一致。
4. **RSA-2048 密码学验签**：使用 `mbedTLS` 解析 v2 块内嵌入的 X.509 证书与 `public_key`，验证证书公钥与 `public_key` 一致、证书自签名有效，并对 `signed_data` 执行 `RSA-PKCS1v1.5-SHA256` 验签通过；同时验证证书 SHA-256 指纹与当前设备持久证书一致。
5. **包身份回读校验**：调用 `axml_reader` 回读最终输出 APK 的 `AndroidManifest.xml`，确认 `packageName` 和 `longVersionCode` 与原始输入 APK 100% 相同。
6. **资源与对齐终检**：复核最终输出 APK 中 `resources.arsc`（`STORED` 且 `% 4 == 0`）、所有 `lib/**/*.so`（`STORED` 且 `% 4096 == 0`），以及所有 `resources.arsc`/`res/**`/`lib/**` 解压字节 SHA-256 与原始输入完全一致。

---

## 7. NAPI 接口契约与错误处理规范

### 7.1 ArkTS ↔ Native 接口定义（`index.d.ts`）

```ts
export type ErrorStage =
  | 'INPUT'
  | 'AXML'
  | 'DEX'
  | 'ZIP_ALIGN'
  | 'HUKS_KEY'
  | 'SIGN_V2'
  | 'VERIFY'
  | 'EXPORT';

export interface ProgressEvent {
  step: number;         // 1..5
  totalSteps: number;   // 5
  percent: number;      // 0..100
  message: string;      // 用户可读阶段说明
}

export interface GenerateOptions {
  inputApkPath: string;        // 应用沙箱只读临时副本路径
  outputApkPath: string;       // 应用沙箱目标暂存路径（必须与输入不同）
  workDirPath: string;         // 本次独占临时工作目录
  certStoragePath: string;     // 持久自签 X.509 证书存放路径
  runtimeHelperDex: ArrayBuffer; // 来自 rawfile/runtime_helper.dex
  ratioTenths: number;         // 整数 0..999
}

export interface GenerateReport {
  outputApkPath: string;
  packageName: string;
  versionCode: string;         // 64-bit 十进制字符串，防 JS Number 精度丢失
  patchedActivities: number;
  helperDexMode: 'merged_primary' | 'appended_dex';
  trackedEntryCount: number;   // 核验一致的 resources.arsc + res/ + lib/ 条目数
  v2Verified: boolean;
  certificateSha256: string;   // 64 位小写 hex
  inputSha256: string;
  outputSha256: string;
  elapsedMs: number;
}

export interface NativeEngineError {
  stage: ErrorStage;
  code: number;
  message: string;
}

export function generatePatchedApk(
  options: GenerateOptions,
  onProgress?: (event: ProgressEvent) => void
): Promise<GenerateReport>;

export function getSignerCertificateFingerprint(certStoragePath: string): Promise<string | null>;
```

### 7.2 失败与回滚不变量

- 任一阶段抛错时，Native 引擎必须在返回错误前：
  1. 删除本次未完成或校验未通过的 `outputApkPath`；
  2. 递归清理本次独占 `workDirPath`；
  3. 绝不修改或删除原始输入文件、已有历史暂存成功包或持久 HUKS 密钥。
- 错误信息必须明确携带 `stage` 和具体原因（如 `AXML: split APK is not supported`、`DEX: unsafe final onResume in Lcom/example/MainActivity;`、`VERIFY: lib/arm64-v8a/libfoo.so not 4096-byte aligned`），禁止吞掉异常。

---

## 8. 非功能需求（性能、内存与安全）

| 类别 | 量化指标 / 约束 |
| --- | --- |
| 大包处理能力 | 能够稳定处理 **200 MB 以上、包含 5–15 个 DEX 文件**的大型单体 APK（以 `BaiduMapForAuto_AndroidPhone_x640001.apk` ~161 MB 为基准样例） |
| 峰值内存控制 | 加工 161 MB APK 期间进程 Native + ArkTS 峰值常驻内存（RSS）目标 **≤ 350 MB**；ZIP 读写与 APK v2 分块摘要必须采用 **1 MiB 流式缓冲区**，严禁把整包 APK 读入内存 |
| 处理耗时目标 | 主流 HarmonyOS NEXT `arm64-v8a` 手机加工 161 MB 多 DEX APK 全流程目标 **≤ 15 秒**（受益于仅重写命中的 DEX 与纯 Native 实现） |
| 离线与隐私安全 | 不申请网络权限；日志中严禁打印私钥、完整 APK 二进制内容或用户目录绝对路径之外的无关信息；任务完成后自动清理沙箱 `cacheDir` 下的输入临时副本与工作目录 |
| 磁盘空间预检 | 加工前通过 `@ohos.file.statvfs` 检查应用沙箱剩余可用空间，要求剩余空间 ≥ `输入 APK 大小 × 3.5 + 100 MB`，不足时提前明确提示并终止 |

---

## 9. 验收标准与跨端 E2E 测试方案

### 9.1 验收标准追踪矩阵（对标原 Proposal `AC-*` / `BN-*`）

#### 正向验收标准（应该发生）

| 鸿蒙编号 | 对应原编号 | 验收项 | 通过依据 | 验证环境 |
| --- | --- | --- | --- | --- |
| `HM-AC-001` | `AC-001` | 断网离线生成 | 鸿蒙手机开启飞行模式/断网，完成导入、加工、校验、导出全链路 | 鸿蒙真机 |
| `HM-AC-002` | `AC-002` | 原始输入不可变 | 连续两次使用同一原始 APK 生成，原始文件 SHA-256 不变；尝试把加工包重新作为输入时被明确拒绝 | 鸿蒙真机 + 单测 |
| `HM-AC-003` | `AC-003` | 包身份保持 | 输出 APK 的 `packageName` 与 `versionCode` 与原始包完全一致（Native 回读 + 桌面 `aapt2` 双重核验） | 鸿蒙 + 桌面 |
| `HM-AC-004` | `AC-004` | 证书稳定复用 | 同一安装生命周期内多次生成不同比例包，输出证书 SHA-256 指纹完全一致 | 鸿蒙 + 桌面 `apksigner` |
| `HM-AC-005` | `AC-005` | `0%` 行为 | `0%` 加工包在车机/模拟器上不产生额外底部留白 | Android 模拟器 / 实车 |
| `HM-AC-006` | `AC-006` | 非零比例行为 | 同页面同窗口下对比 `0%` 与 `10%`，实际内容区域按 `round(H*10%)` 缩小、底部控件上移且保留原背景 | Android 模拟器 / 实车 |
| `HM-AC-007` | `AC-007` | 尺寸变化重算 | 窗口尺寸变更或切回前台后按新高度重算，无叠加缩小 | Android 模拟器 / 实车 |
| `HM-AC-008` | `AC-008` | Dock 收起保持 | 车机 Dock 收起后静态留白比例仍保留 | Android 9 实车 |
| `HM-AC-009` | `AC-009` | 真实 Dock 交互 | 真实车机弹出 Dock 后底部按钮完全可见且可点击 | Android 9 实车 |
| `HM-AC-010` | `AC-010` | 资源与原生库保留 | `resources.arsc`、`res/`、`lib/` 解压后逐项 SHA-256 与原始包一致 | 鸿蒙 + 桌面脚本 |
| `HM-AC-011` | `AC-011` | 对齐与 v2 签名门禁 | 4B/4KiB 对齐通过；桌面 `apksigner verify --min-sdk-version 28` 报告仅 v2 通过、无 v1/v3/v4、零错误；人为破坏任一环节时工具进入失败态不交付 | 鸿蒙 + 桌面 + 单测 |
| `HM-AC-012` | `AC-012` | 首次异签名保护 | 车机已装异签名原包时安装加工包，被 Android PackageManager 正常拒绝 | Android 模拟器 / 实车 |
| `HM-AC-013` | `AC-013` | 同签名覆盖保数据 | 先装 0% 加工包并写入受控测试数据，再以同证书同版本 10% 包覆盖安装，验证数据保留且比例生效 | Android 模拟器 / 实车 |
| `HM-AC-014` | `AC-014` | 目标车机兼容 | Android 9（API 28）车机成功安装运行并记录日志 | Android 9 实车 |
| `HM-AC-015` | `AC-015` | 交付物完备 | 交付鸿蒙 `.hap` 安装包、源码/构建脚本、使用说明与可复跑验证记录 | 工程评审 |
| `HM-AC-016` | `AC-016` | 测试结论真实 | 明确区分鸿蒙端生成证据、桌面工具对拍证据、Android 模拟器回归证据与实车证据；未测环境标为 `not_evaluated`/`blocked` | 验收报告 |

#### 反向禁令（绝对不能发生）

完整沿用 `BN-001` 至 `BN-012`：严禁篡改包名/版本号、严禁绕过签名/完整性/加固校验、严禁异签名伪造覆盖、严禁破坏应用数据、严禁留白叠加、严禁背景覆盖伪造、严禁耦合 Dock 状态、严禁失败产物误标成功、严禁静默处理 split/多包输入、严禁引入网络依赖、严禁手机投屏替代、严禁伪造未执行环境的验收结论。

### 9.2 三段式跨端独立验证链路

由于纯血鸿蒙手机**无法直接安装运行目标 APK**，本方案采用**三段式分离验证**：

1. **阶段 A：HarmonyOS 手机端离线验证**
   - 在断网（飞行模式）的 HarmonyOS NEXT 真机上导入指定样例 `BaiduMapForAuto_AndroidPhone_x640001.apk`（及自有受控夹具 APK）。
   - 依次验证非法比例输入拒收、split APK / 已加工 APK 拒收、生成 `0%` 与 `10%` 两个版本、证书指纹一致性、历史暂存删除与重新导出，并导出两个最终 APK 文件。
2. **阶段 B：桌面官方工具交叉对拍（强制门禁）**
   - 将鸿蒙手机导出的 `0%`、`10%` APK 拷贝到桌面宿主机执行独立核验：
     - `apksigner verify --min-sdk-version 28 --max-sdk-version 37 --verbose <out.apk>`：确认 `Verified using v2 scheme: true`，`v1/v3/v4: false`，证书 SHA-256 与鸿蒙 App 显示一致。
     - `python3 tools/verify_apk_artifact.py <src.apk> <out.apk> --json report.json`（兼容单/追加 helper DEX 校验）：确认 `resources.arsc`/`res/`/`lib/` 100% 字节一致与 4B/4KiB 对齐通过。
     - `aapt2 dump badging <out.apk>`：确认 `packageName` 与 `versionCode` 无变化。
3. **阶段 C：Android 运行态 E2E 验证**
   - **模拟器回归（现有 API 37 ARM64 AVD）**：离线安装阶段 A 导出的 `0%` 和 `10%` 包，采集同窗口尺寸布局 dump 与截图对比内容区高度与底部控件坐标；记录冷启动、进入可达页面、切回前台的 crash/ANR 日志；使用自有夹具验证同版本同证书覆盖与受控数据保留。
   - **实车最终验收（Android 9 / API 28 车机）**：建立原包离线基线后，验证加工包安装、真实 Dock 弹出点击交互、Dock 收起后留白保持与覆盖更新。在未获取实车环境前，此项严格标记为 `blocked / not_evaluated`，不以 API 37 模拟器替代。

---

## 10. 实施里程碑与关键风险缓解

### 10.1 建议实施里程碑

| 阶段 | 核心产出 | 阶段出口标准（DoD） |
| --- | --- | --- |
| **M0：工具链与静态依赖验证** | 预编译 `runtime_helper.dex`；将 AOSP `slicer`、`minizip-ng`、`mbedTLS` 接入 CMake 并分别编通宿主机（macOS/Linux）与 HarmonyOS NDK `arm64-v8a` | 三个三方库零警告编出 `.a` 静态库，`libapk_dock_engine.so` 成功链接 `libhuks_ndk.z.so` 与 `libz.so` |
| **M1：纯 Native 核心引擎与官方对拍** | 实现 `axml_reader`、`dex_transformer`、`zip_repacker`、`apk_v2_signer`、`apk_v2_verifier` 及宿主机 CLI 测试入口（临时用 mbedTLS 软密钥替身） | 宿主机 CLI 加工自有夹具与百度地图 161 MB 样例，100% 通过 `apksigner`（API 28 v2）、`verify_apk_artifact.py` 及 API 37 AVD 留白实测 |
| **M2：HUKS 签名与 NAPI 异步集成** | 接入 `OH_Huks_*` 持久密钥与自签 X.509 证书持久化；完成 NAPI 异步工作线程与 5 阶段进度回调 | 鸿蒙真机跑通 NAPI 集成测试：重启 App 多次生成证书指纹恒定，导出包通过桌面 `apksigner` 验签 |
| **M3：ArkUI 完整应用交付** | 完成 `MainPage`、`RatioParser`、`FileBridge`（`DocumentViewPicker`）、进度弹窗、历史暂存列表、空间预检与全量错误态 | 鸿蒙真机断网完成阶段 A 全套用例，峰值内存与耗时达标 |
| **M4：跨端 E2E 回归与文档收口** | 完成阶段 A → B → C 完整链路证据留档与用户使用手册 | 输出可复跑验证记录，实车项按真实环境准确标注状态 |

### 10.2 关键风险与缓解措施

| 风险项 | 影响 | 缓解措施 |
| --- | --- | --- |
| **AOSP `slicer` 在大型混淆/加壳 APK 上的边界兼容** | 少数非标准 DEX 编码或极端方法数导致插桩失败 | ① M1 阶段即以 161 MB 百度样例及多款复杂开源 APK 做压力测试；② 严格执行 fail-closed，遇加固/非标准控制流清晰报错而不产出损坏 APK；③ 对 64K 临界包支持 `classes{N+1}.dex` 追加模式 |
| **HUKS 与沙箱 `.der` 证书状态失同步** | 若本地证书文件被破坏而 HUKS 密钥仍在，可能导致签名失败 | 每次签名前做公钥模数一致核验；采用原子写文件持久化证书；必要时可通过 HUKS 公钥重新签发同公钥证书（仅在明确缺失且用户知晓指纹可能因有效期变动时，或直接 fail-closed 报错并记录原因） |
| **大 APK 流式读写与低内存 OOM** | 160 MB+ APK 若全量载入内存易触发系统杀进程 | 全链路（导入拷贝、ZIP 读写、SHA-256 哈希、APK v2 分块签名、导出写回）强制采用 1 MiB 固定块流式 IO；仅修改命中的 DEX 文件 |
| **华为应用市场（AppGallery）分发审核限制** | “离线重打包第三方 APK”类工具可能因安全/合规条款被应用市场拒审 | 明确首版定位为自用/开发者工具，通过 DevEco Studio 签名安装或内部测试分发；若未来公开分发需另行评估商店合规边界 |
