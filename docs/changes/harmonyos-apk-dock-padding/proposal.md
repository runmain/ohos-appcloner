# 需求提案：HarmonyOS 版 APK 底部 Dock 避让工具（SDK 26.0.0）

- **Change ID**：`harmonyos-apk-dock-padding`
- **基线来源**：[harmonyos-apk-dock-padding.md](../../../harmonyos-apk-dock-padding.md)
- **宿主平台基线修正**：**HarmonyOS SDK 26.0.0（API 26，Stage 模型，`arm64-v8a` 真机 + 模拟器）**（修正原需求文档中误写的 API 12+ 基线）
- **目标产物运行平台**：Android 9（API 28）车机（本机回归验证使用 Android AVD `Medium_Phone_API_37.0`）
- **当前状态**：`Step 3-4 待用户确认`（开发前硬门禁）

---

## 1. 背景与目标

在 HarmonyOS SDK 26.0.0 原生手机上运行一款纯离线原生鸿蒙应用（`.hap`），导入本地原始单体 Android `.apk`，按用户输入的底部留白比例（`0%`–`99.9%`，整数 `ratioTenths ∈ [0, 999]`）进行离线加工（AXML 预检 → DEX 跨文件继承分析与 `onResume()V` 插桩 → ZIP 流式重打包与 4B/4KiB 对齐 → HUKS RSA-2048 持久密钥 APK v2 签名 → 6 项门禁自校验），并支持导出已签名 `.apk` 供手动安装到 Android 9 车机。

### 1.1 明确目标（In-Scope）

1. **SDK 26.0.0 现代原生架构**：基于 HarmonyOS SDK 26.0.0（API 26）构建单 HAP 工程，采用 ArkUI 状态管理 V2（`@ComponentV2`/`@ObservedV2`/`@Trace`）、沉浸式全屏与安全区避让（顶部状态栏与底部导航条/避让区适配）、现代排版布局。
2. **离线核心引擎（Native C++17 + NAPI）**：实现 AXML 只读解析、基于 AOSP `slicer` 的 DEX 跨文件继承图与 `onResume()V` 插桩、基于 `minizip-ng` 的流式 ZIP 重打包与 4B/4KiB 对齐、基于 HUKS + `mbedTLS` 的持久 RSA-2048 自签证书与 APK Signature Scheme v2 签发及 6 项回读校验。
3. **跨端真实模拟器 E2E 验证**：
   - 鸿蒙端：在本地运行的 HarmonyOS 模拟器（`Pura X Max`，`127.0.0.1:5555`）上安装 `.hap`，实测导入、校验、生成、导出、沉浸式与底部导航条布局。
   - Android 端：使用 `/Users/runmain/Downloads/BaiduMapForAuto_AndroidPhone_x640001.apk` 在 Android 模拟器（`Medium_Phone_API_37.0`）上验证 `0%` 与 `10%` 加工包的安装、启动、底部 Dock 避让（内容区缩小与底部控件上移）及 `apksigner` / `aapt2` 对拍。

### 1.2 明确非目标（Out-of-Scope）

- 不支持 split APK / `.apks` / `.xapk` / `.aab` / 加固 APK。
- 不修改目标 APK 的 `packageName`、`versionCode`、`resources.arsc`、`res/`、`lib/` 内容。
- 不申请 `ohos.permission.INTERNET`，不依赖网络或外部服务器。
- 不支持私钥导出、跨设备密钥迁移、非 Activity 窗口（Dialog/Popup/IME）处理。

---

## 2. 正反向验收标准

### 2.1 正向验收标准（应该发生）

- `HM-AC-001`：应用无 `INTERNET` 权限，纯离线完成导入、加工、校验、导出全链路。
- `HM-AC-002`：原始输入 APK 始终只读且 SHA-256 不变；已加工 APK 重新导入时被 DEX 预检明确拒绝。
- `HM-AC-003`：输出 APK 的 `packageName` 与 `longVersionCode` 与原始包完全一致（Native 回读 + `aapt2` 双核验）。
- `HM-AC-004`：同一安装生命周期内 HUKS RSA-2048 密钥与自签 X.509 证书持久复用，多次生成证书 SHA-256 指纹一致。
- `HM-AC-005` / `HM-AC-006` / `HM-AC-007`：Android 模拟器实测 `0%` 无额外留白、`10%` 底部内容区按 `round(H * 100 / 1000)` 缩小且不覆盖原背景、切回前台/尺寸变化重算不叠加。
- `HM-AC-010` / `HM-AC-011`：`resources.arsc`（`STORED` + 4B 对齐）、`lib/**/*.so`（`STORED` + 4KiB 对齐）及 `res/` 逐项字节 SHA-256 一致；`apksigner verify --min-sdk-version 28` 仅 v2 通过、无 v1/v3/v4。
- `HM-AC-017`（UI/交互新增）：基于 SDK 26.0.0 实现沉浸式页面、底部导航条与安全区避让无遮挡、零 `@deprecated` 编译警告，在 `Pura X Max` 模拟器 E2E 视觉与交互通过。

### 2.2 反向禁令（绝对不能发生）

- `BN-001`～`BN-012`：严禁篡改包名/版本号、严禁绕过签名/加固校验、严禁留白叠加、严禁背景遮挡伪造、严禁失败产物进入可导出历史列表、严禁静默处理 split APK、严禁引入网络依赖、严禁伪造未执行环境（如 Android 9 实车）的验收结论。

---

## 3. 约束与待定项

- **SDK 版本**：`compileSdkVersion` / `compatibleSdkVersion` / `targetSdkVersion` 统一收敛为 HarmonyOS SDK `26.0.0(26)`（本机实测 `26.0.0.105`）。
- **模拟器环境**：HarmonyOS `Pura X Max`（已在线 `127.0.0.1:5555`）；Android `Medium_Phone_API_37.0`（本机已配置 AVD）；Android 9 实车环境当前缺失，验收报告中按规则标为 `blocked / not_evaluated`。
- **待确认项**：无未决业务歧义，等待用户确认本提案、技术设计与分阶段实施计划后启动编码。
