# 技术设计：HarmonyOS 版 APK 底部 Dock 避让工具（SDK 26.0.0）

- **Change ID**：`harmonyos-apk-dock-padding`
- **关联提案**：[proposal.md](./proposal.md)
- **基线架构规范**：`~/.codex/HARMONYOS_SDK_APP_ARCHITECTURE_GUIDE.md`（HarmonyOS SDK 26.0.0 / API 26）

---

## 1. SDK 26.0.0 架构修正与工程拓扑

针对原文档中 API 12+ 的过时基线，本设计统一升级至 **HarmonyOS SDK 26.0.0（API 26）**：

1. **工程配置**：根目录 `build-profile.json5` 统一设置 `compileSdkVersion` / `compatibleSdkVersion` / `targetSdkVersion` 为 `26.0.0`（匹配本机 `/Applications/DevEco-Studio.app/Contents/sdk/default/openharmony` 26.0.0.105），零 `@deprecated` API 编译告警。
2. **ABI 策略**：Native CMake 支持 `arm64-v8a`（真机/ARM64 模拟器），并在本机 `Pura X Max` 模拟器上核实其架构（`arm64-v8a` 或 `x86_64`）按需配置 Debug ABI。
3. **分层目录结构（遵循垂直切片与薄入口原则）**：
   ```text
   ohos-appcloner/
   ├── AppScope/
   ├── build-profile.json5
   ├── entry/
   │   ├── build-profile.json5
   │   └── src/main/
   │       ├── module.json5                  # 严禁声明 INTERNET 权限
   │       ├── resources/rawfile/runtime_helper.dex
   │       ├── ets/
   │       │   ├── apps/
   │       │   │   ├── abilities/EntryAbility.ets   # 仅负责沉浸式窗口初始化与依赖装配
   │       │   │   ├── shell/MainShell.ets          # 沉浸式根容器 + 底部导航条/安全区避让
   │       │   │   ├── theme/AppTheme.ets           # 设计 Token（色彩/间距/圆角/字体层级）
   │       │   │   └── features/dockpadding/
   │       │   │       ├── pages/DockPaddingPage.ets
   │       │   │       ├── components/              # 文件卡片、比例控制、进度弹层、历史列表
   │       │   │       ├── models/                  # @ObservedV2 状态机、RatioParser、HistoryStore
   │       │   │       └── services/                # FileBridge、ApkProcessor（NAPI 封装）
   │       │   └── shared/contracts/                # ArkTS ↔ Native 类型契约
   │       └── cpp/
   │           ├── CMakeLists.txt
   │           ├── types/libapk_dock_engine/index.d.ts
   │           ├── napi_entry.cpp
   │           ├── core/                            # axml_reader, dex_transformer, zip_repacker,
   │           │                                    # huks_signer, apk_v2_signer, apk_v2_verifier, pipeline
   │           └── third_party/                     # slicer, minizip-ng, mbedtls
   └── tools/
       ├── build_runtime_helper.sh                  # 编译 API 28 runtime_helper.dex
       ├── verify_apk_artifact.py                   # 桌面端资源一致性与对齐校验脚本
       └── native_cli_runner/                       # 桌面端 Native 引擎独立回归 CLI
   ```

---

## 2. 两大职责边界与契约（逻辑 vs UI/交互）

为支持双模型分工并行/接力协作，通过 **稳定的 ViewModel / Service 契约** 解耦：

### 2.1 核心逻辑与 Native 引擎层（由 `codex / a/gpt-6.1-sol` 负责）
- **预编译产物**：`tools/build_runtime_helper.sh` 使用 `javac` + Android SDK `build-tools` 中的 `d8 --min-api 28` 编译 `DockPaddingMath` 与 `DockPaddingRuntime` 生成 `entry/src/main/resources/rawfile/runtime_helper.dex`。
- **Native C++17 核心引擎（`entry/src/main/cpp/core/`）**：
  - `axml_reader`：ZIP 预检（拒绝加密/split/损坏/重复条目）+ 二进制 AXML 解析（`package`、`versionCode`/`versionCodeMajor`、`split`）。
  - `dex_transformer`：基于 AOSP `slicer` 构建跨 DEX 继承图，检测环路/重复类/已注入包（fail-closed），对具体 Activity 的 `onResume()V` 在首个 `invoke-super` 后注入 `const/16` + `invoke-static DockPaddingRuntime.attach(Activity, int)`；支持主 DEX 合并与 64K 溢出时追加 `classes{N+1}.dex`。
  - `zip_repacker`：基于 `minizip-ng` + 系统 `libz.so`，1 MiB 流式读写，去旧 `META-INF` 签名，强制 `resources.arsc`（`STORED` + 4B 对齐）与 `lib/**/*.so`（`STORED` + 4KiB 对齐，extra ID `0xd935`），流式校验资源 SHA-256。
  - `huks_signer`：调用 `libhuks_ndk.z.so`（`OH_Huks_*`）生成/复用不可导出 RSA-2048 密钥 `apk_dock_padding_v1`，配合 `mbedTLS` 生成并原子持久化自签 X.509 v3 DER 证书，提供 `signSha256Pkcs1v15`。
  - `apk_v2_signer` & `apk_v2_verifier`：实现 APK Signing Block v2（`0x7109871a` + 4KiB 对齐填充 `0x42726577`），1 MiB 分块 SHA-256；输出前执行 6 项独立回读门禁校验。
  - `napi_entry.cpp`：`napi_create_async_work` + `napi_threadsafe_function` 推送 5 阶段进度，失败自动回滚清理临时目录与未完成输出。
- **ArkTS 业务服务层**：`RatioParser`（严格 `0..999` 整数解析）、`GenerationState`（`@ObservedV2` 状态机）、`HistoryStore`（staging 扫描与删除）、`FileBridge`（`DocumentViewPicker` 流式沙箱拷贝与 `statvfs` 空间预检）、`ApkProcessor`（NAPI 桥接）。

### 2.2 App 布局、沉浸式与交互层（由 `antigravity / gemini-3.8-flash` 负责）
- **SDK 26.0.0 沉浸式与安全区适配**：
  - `EntryAbility.onWindowStageCreate` 中启用 `windowClass.setWindowLayoutFullScreen(true)`，监听 `avoidAreaChange` 获取顶部状态栏（`TYPE_SYSTEM`）与底部导航条（`TYPE_NAVIGATION_INDICATOR`）高度并写入 `@ObservedV2` 窗口安全区状态。
  - 根容器与背景使用 `expandSafeArea([SafeAreaType.SYSTEM], [SafeAreaEdge.TOP, SafeAreaEdge.BOTTOM])` 实现通透沉浸式视觉；主滚动区、底部操作栏与弹窗均精确避让底部导航条（Indicator），确保无按钮被导航条遮挡或误触。
- **状态管理 V2 与信息架构**：
  - 统一使用 `@ComponentV2`、`@Local`、`@Param`、`@ObservedV2`、`@Trace`，禁止混用 V1 装饰器。
  - 清晰的视觉层级与现代鸿蒙排版：
    - 顶部沉浸式标题区（展示工具定位、离线状态徽标与当前设备签名证书指纹摘要）。
    - 核心工作台卡片：原始 APK 选择区（展示文件名、大小、只读保护提示）+ 底部留白比例控制区（精确到 `0.1%` 输入框 + 实时错误提示 + 整数滑块 + `0%`/`5%`/`10%`/`15%` 快捷胶囊 + 直观的“车机底部 Dock 避让实时比例预览示意图”）。
    - 底部固定主操作区（严格避让底部导航条）：“开始离线生成”主按钮与阶段状态反馈。
    - 不可误触取消的 5 阶段进度弹层（`1..5` 步骤条 + 百分比 + 当前阶段文案）。
    - 历史暂存列表（独立分区，明确与原始 APK 选择隔离，支持再次导出与删除确认）。

---

## 3. 风险与回滚

- **风险 1**：168 MB `BaiduMapForAuto_AndroidPhone_x640001.apk` 多 DEX 64K 临界与内存峰值。缓解：全链路 1 MiB 流式 IO、仅重写命中 DEX、支持 `classes{N+1}.dex` 追加模式。
- **风险 2**：模拟器中 `DocumentViewPicker` 自动化交互受限。缓解：E2E 验证通过 `hdc file send` 将测试 APK 推送到模拟器可访问目录并通过 UI 自动化/真实点击完成全流程验证，并保留截图与日志证据。
- **回滚**：所有代码位于当前新仓库，未触碰系统配置或外部目录，按阶段 Git/文件状态可随时回退。
