# 实施计划：HarmonyOS 版 APK 底部 Dock 避让工具（SDK 26.0.0）

- **Change ID**：`harmonyos-apk-dock-padding`
- **关联文档**：[proposal.md](./proposal.md) | [design.md](./design.md)
- **当前阶段**：`Step 9（阶段 1–3 全链路完成，已提交并推送至 origin/main）`
- **执行状态**：`执行已完成` | **交付状态**：`待人工验收（Android 9 实车待真机补验）`

---

## 1. 环境准备清单（已核实）

| 环境项 | 实测路径 / 状态 | 用途 |
| --- | --- | --- |
| HarmonyOS SDK 26.0.0 | `/Applications/DevEco-Studio.app/Contents/sdk/default/openharmony` (`26.0.0.105`) | HAP 编译与 NDK 构建 |
| DevEco 工具链 | `hvigor`、`ohpm`、`node`、`llvm`、`hdc` 均位于 `/Applications/DevEco-Studio.app/Contents/` | 构建、安装与调试 |
| HarmonyOS 模拟器 | `Pura X Max`（已在线：`127.0.0.1:5555`） | 鸿蒙端真机级 E2E 验证 |
| Android SDK & AVD | `~/Library/Android/sdk`（`build-tools/34.0.0`, `36.0.0`、`adb`、`Medium_Phone_API_37.0`） | `d8`/`apksigner`/`aapt2` 及车机运行态回归 |
| 测试样例 APK | `/Users/runmain/Downloads/BaiduMapForAuto_AndroidPhone_x640001.apk`（168 MB） | 大包加工与避让效果 E2E 验证 |
| Android 9 实车 | `blocked / not_evaluated`（本机无实车连接） | 验收报告如实标注 |

---

## 2. 分阶段实施与多模型分工计划

### 阶段 1：工程骨架、Native 核心引擎与业务服务层（委派 `codex / a/gpt-6.1-sol`）
- **目标**：
  1. 初始化 HarmonyOS SDK 26.0.0 单 HAP 工程结构、CMake 与三方依赖（`slicer`、`minizip-ng`、`mbedTLS`），编译 `runtime_helper.dex`。
  2. 实现全部 Native C++17 模块（`axml_reader`、`dex_transformer`、`zip_repacker`、`huks_signer`、`apk_v2_signer`、`apk_v2_verifier`、`pipeline`、`napi_entry`）与 ArkTS 服务/状态层（`RatioParser`、`GenerationState`、`HistoryStore`、`FileBridge`、`ApkProcessor`）及最小可运行入口页。
  3. **阶段 1 E2E 实际模拟器验证**：
     - 桌面端：`native_cli_runner` 加工 `BaiduMapForAuto_AndroidPhone_x640001.apk`（`0%` 与 `10%`），通过 `apksigner verify --min-sdk-version 28`、`aapt2 dump badging`、`verify_apk_artifact.py`。
     - 鸿蒙模拟器（`Pura X Max`）：编译安装 `.hap`，推送样例 APK，验证 HUKS 持久签名、离线生成与导出。
     - Android 模拟器（`Medium_Phone_API_37.0`）：安装生成的 `0%` 与 `10%` 百度地图 APK，验证启动无崩溃及底部 Dock 避让生效。
- **绑定验收标准**：`HM-AC-001`～`HM-AC-007`、`HM-AC-010`～`HM-AC-011`。

### 阶段 2：App 排版布局、沉浸式体验与交互实现（委派 `antigravity / gemini-3.8-flash`，`thought_level: high`）
- **目标**：
  1. 基于阶段 1 已稳定的 `@ObservedV2` 状态契约与服务接口，设计并实现完整的 ArkUI 界面（`MainShell`、`AppTheme`、`DockPaddingPage` 及全部业务组件）。
  2. 精心设计应用图标（`AppScope/resources/base/media/` 与 layered icon 适配），并统一确认应用包名/签名为 `com.liuliu.cloner`（`AppScope/app.json5`）。
  2. 落实 HarmonyOS SDK 26.0.0 沉浸式全屏（`setWindowLayoutFullScreen` + `expandSafeArea`）、顶部状态栏与底部导航条（`TYPE_NAVIGATION_INDICATOR`）精确避让、实时 Dock 避让可视化预览、5 阶段不可误触进度弹层、历史暂存列表与错误态交互。
  3. **阶段 2 E2E 实际模拟器验证**：
     - 编译零 `@deprecated` 警告，安装至鸿蒙模拟器 `Pura X Max`。
     - 实测沉浸式显示、底部导航条避让、非法比例输入拒收、正常导入与生成进度流、历史列表导出/删除，并采集模拟器截图验证排版与布局质量。
- **绑定验收标准**：`HM-AC-017`、`HM-AC-001`、`HM-AC-002`。

### 阶段 3：主代理独立复核与全链路双模拟器 E2E 终验（主代理 `gemini-4-neon`）
- **目标**：
  1. 代码与规范审查：核对 SDK 26.0.0 零警告、无 `INTERNET` 权限、fail-closed 不变量、沉浸式与底部导航条适配。
  2. **双模拟器独立 E2E 终验**：
     - 在鸿蒙模拟器 `Pura X Max` 上运行最终 `.hap`，用 `/Users/runmain/Downloads/BaiduMapForAuto_AndroidPhone_x640001.apk` 实际生成 `0%` 与 `10%` 加工包并导出，核验 UI 截图与证书指纹一致性。
     - 桌面端用 `apksigner` / `aapt2` / `verify_apk_artifact.py` 独立复验导出产物。
     - 在 Android 模拟器 `Medium_Phone_API_37.0` 上安装最终导出的 `0%` 与 `10%` 百度地图 APK，采集同窗口布局坐标与截图，确认避让功能正常。
  3. 汇总全部真实证据并交付（实车项如实标为 `blocked / not_evaluated`）。

---

## 3. 停止与熔断条件

- 遇到未预期架构阻塞、模拟器不可恢复故障或连续 3 轮无进展时立即停止并报告。
- 本计划获用户明确确认前，不进入 Step 5 编码实现，不调用子代理写入代码。

---

## 4. 阶段 1 本地交付记录（2026-12-21）

- **执行状态**：执行已完成；**验收状态**：待人工验收。阶段 2、阶段 3 按上文分工继续。
- 工程采用 SDK `26.0.0.105`、API 26，单 HAP / C++17，包名 `com.liuliu.cloner`；Pura X Max 实测 `aarch64`，Debug HAP 包含 `arm64-v8a`。模块无 `ohos.permission.INTERNET`，ArkTS 使用 State Management V2，构建零 `@deprecated` API 警告。
- Native 引擎、两类 API 28 runtime helper、ArkTS 模型/服务/共享契约、最小入口页、桌面 CLI、独立 APK 验证工具均已落地。目标回归：Native 核心 **13/13**、独立验证器 **6/6**、真实 ArkTS 模型源代码隔离测试 **31 项通过**；已记录 4 KiB 已对齐 `.so` 仍须包含 `0xd935` extra 的红灯与修复回归。
- 桌面百度地图 `0%` / `10%`：两包均通过 `apksigner verify --min-sdk-version 28 --verbose`、`aapt2 dump badging`、`tools/verify_apk_artifact.py`；身份 `com.baidu.naviauto` / versionCode `1655` 保持，插桩 **7** 个 `onResume`，helper 追加为第 **6** 个 DEX，保护条目 **11,846** 个。最终桌面包 SHA-256 与 Android 实际已安装包一致。
- Pura X Max：最终 HAP 更新安装、启动成功；实际调用 `OH_Huks_*` 持久 RSA-2048 密钥完成百度地图两包生成，耗时 **417.341 s / 420.768 s**，两包再次通过全部三项外部验证。HUKS 证书 SHA-256 为 `83523bd1613eea1afeabf3319868f74786c65c4a2b665e7f0f0128b8145d0b92`，重启与更新安装后保持一致。
- 系统文件选择器实际完成两包保存至 Download、重新导入和整包 SHA-256 回读比对。最终复验产物与上述实际导出包逐字节一致。再次保存同名包时系统提示重名，已取消并保留已验证暂存与既有导出文件；最终复验历史条目诚实保留 `exported=false`，首轮实际导出历史条目为 `exported=true`。
- Android `Medium_Phone_API_37.0`：两个桌面生成包分别安装成功，冷启动到 `MapsActivity`，崩溃缓冲区无异常；同一 `2400 px` 窗口的 `10%` padding 为 **240 px**，内容子树、底部菜单及缩放控件下边界均上移 **240 px**，前后台恢复后未累加。测试前后网络设置已比对恢复，百度地图恢复网络前已停止。
- 实际安装 HAP 为保留现有身份的 unsigned Debug，SHA-256 `a754500e9ed79d0b4cbe9c8ed0f618e43db9534b787df12f5556c7e7b6ff5969`。另提供 SDK 公开测试素材签名、验签成功的 HAP，SHA-256 `fbb4dec3b57297dc575e4c85d0621676ff8bde8e57730fe40507efc2e9b63b2a`；其 Native `.so` 与已安装 HAP 相同。该 signed HAP 更新现有 unsigned 安装会报 `9568332`，本阶段保留数据/HUKS 身份，未卸载应用。
- 原始百度地图 APK SHA-256 保持 `92346bec69ae17840229e845556b7cae92916b335d687a22e2333eb045fd38d9`；本阶段未提交或推送 Git。
- 交付报告、全部源码/依赖文件清单、构建与测试命令、双模拟器布局/日志/截图/产物均位于项目 `.build/evidence/`：主报告 `phase1-report.md`，机器可读摘要 `phase1-verification-summary.json`，文件清单 `phase1-files.md`。
- Android 9 实车仍为 `blocked / not_evaluated`；最终 HarmonyOS 导出包在 Android 的独立终验由阶段 3 执行。

---

## 5. 阶段 2 本地交付记录（2026-12-21）

- **执行状态**：执行已完成；**验收状态**：待人工验收。阶段 3 按上文分工继续。
- **界面架构优化**：
  1. 遵照用户指示拆分 Tab 架构：主界面分为 `避让设置`（Tab 0）与 `导出 APK`（Tab 1），由 `MainShell.ets` 双段切换器控制，彻底消除单页长列表混杂问题。
  2. 页面美化与视觉进阶：建立 `AppTheme.ets` 全局现代质感设计规范，包含车机卡片、渐变徽标、操作阴影与间距规范。
  3. 5 阶段不可误触加载浮层：`ProgressOverlay.ets` 呈现阶段步骤（1..5）、百分比数值与动态进度条，屏蔽背景触摸。
  4. 应用中文名称正式确认为 `appcloner`（`AppScope/resources/base/element/string.json`），设计并落地车机与底部避让区矢量图标（`app_icon.svg`）。
- **沉浸式与 SDK 26.0.0 规范**：
  - `EntryAbility.ets` 开启全屏沉浸并监听 `avoidAreaChange`（系统栏与导航条），通过 `@ObservedV2` 的 `WindowSafeAreaState` 动态传递边距。
  - 移除了存在 `@deprecated` 的系统调用，`tools/build_hap.sh` 构建 33 个任务成功，零警告、零错误。
- **双模拟器全链路 E2E 实测**：
  1. **HarmonyOS 端（Pura X Max - 127.0.0.1:5555）**：安装新版 HAP，实测双 Tab 切换、输入 `100%` 非法校验横幅拦截、`10%`/`15%` 预设药丸联动，车机屏幕动态留白渲染；在 Tab 1 展示暂存 APK 并拉取产物 `.build/evidence/phase2/ohos_exported_dock_10.apk`。
  2. **Android 端（Medium_Phone_API_37.0 - emulator-5556）**：卸载旧版后安装鸿蒙导出的百度地图 APK，冷启动成功，Logcat 确认 `height=2400 ratioTenths=100 baseBottom=0 bottom=240`，UI 树实测内容区下移边距为 240px，已采集界面截图与视图层次。
- **证据交付**：交付报告为 `.build/evidence/phase2-report.md`，截图与日志均保存在 `.build/evidence/phase2/`。未执行 Git 提交或推送。

---

## 6. 阶段 3 独立复核、Android 9+ 通用加固与终验记录（2026-12-22）

- **执行状态**：执行已完成；**交付状态**：待人工验收（Android 9 实车 `not_evaluated`，本机无实车连接）。
- **Native 重打包与 Android 9+ 通用兼容修复**：
  1. `zip_repacker.cpp` / `zip_repacker.h` / `pipeline.cpp` / `apk_v2_verifier.cpp`：所有非目录 `STORED` 条目统一执行 4 B 对齐；`lib/**/*.so` 在 `extractNativeLibs=false` 或源条目为 `STORED` 时强制 16 KiB（`16384` B，同时满足 4 KiB 与 16 KiB 页设备）对齐并写入 Android `0xd935` extra；当 `extractNativeLibs=true` 且源 `.so` 为 `DEFLATED` 时保留原压缩方式（百度地图产出包由 249 MiB 降至 160.9 MiB，与原包 160.6 MiB 基本持平）。`oldSignature()` 仅剥离 `META-INF/` 直接子文件签名条目并保留 `META-INF/services/**` 等元数据。
  2. `axml_reader.cpp`：精确读取 `android:extractNativeLibs`（`0x010104ea`）字面值，遇到资源引用（`@bool/...`）时保守按 `false` 处理，避免误压原生库。
  3. `dex_transformer.cpp`：补充 64K `protos` 溢出保护；Activity 跨 DEX 继承图覆盖全部 Android 9 框架基类（`Activity`、`ListActivity`、`TabActivity`、`ExpandableListActivity`、`ActivityGroup`、`AliasActivity`、`LauncherActivity`、`NativeActivity`、`PreferenceActivity`、`AccountAuthenticatorActivity`）。
  4. `DockPaddingRuntime.java` 与 `runtime_helper.dex`：`attach()` 增加 `Window` / `DecorView` 空指针保护（兼容 `Theme.NoDisplay` / 无窗口 Activity），以 `d8 --min-api 28` 重新构建（DEX 039，2 classes，3,604 bytes）。
- **HarmonyOS UI / 交互与存储健壮性修复**：
  1. `EntryAbility.ets`：修复 `getMainWindow()` 与 `loadContent()` 并发竞态，确保 `KeyboardAvoidMode.RESIZE` 与 `syncAvoidAreas()` 稳定生效。
  2. `DockPaddingPage.ets`：由 `Stack` 重构为 `Column { Scroll().layoutWeight(1); BottomActionBar() }`，彻底消除软键盘弹出时 `BottomActionBar` 遮挡 `ratio-input` 输入框的问题；将错误提示横幅上移至顶部首屏可见区域。
  3. `MainShell.ets`：`TabBuilder` 改为直接读取 `this.history.items.length`，修复 ArkUI V2 下导出 Tab 徽标数未随历史新增实时刷新的问题。
  4. `ExportPage.ets`、`RatioControlCard.ets`、`SourceApkCard.ets`：修复说明卡片标题居中错位、滚动区底部冗余留白、`Slider` 点击响应与已导入文案准确性。
  5. `FileOps.ets` / `FileBridge.ets` / `ApkProcessor.ets`：启动时自动清理历史孤儿 `cache/inputs/*` 与 `cache/jobs/*`，并在替换输入时清理目录，防止沙箱临时副本堆积占用存储。
- **自动化回归与双模拟器独立终验**：
  - 单元测试：`python3 -m unittest tools/tests/test_core.py tools/tests/test_verifier.py -v` **22/22 PASS**；`node tools/tests/test_models.cjs` **31/31 PASS**。
  - HAP 构建：`bash tools/build_hap.sh` 33 tasks **BUILD SUCCESSFUL**，零错误、零 `@deprecated` 警告。
  - HarmonyOS 模拟器（`Pura X Max`, `127.0.0.1:5555`）：
    - 视觉复核 Tab 0、Tab 1、软键盘聚焦 `ratio-input`（`p3_keyboard_v2.jpeg`）、5 阶段进度浮层、验证完成横幅与导出页，无状态栏/导航条/键盘遮挡。
    - 实测生成 `fixture.apk`（`extractNativeLibs=false`）时导出徽标实时递增（`4 -> 5`）。
    - 实测通过 HUKS 持久 RSA-2048 密钥（证书 SHA-256 `83523bd1613eea1afeabf3319868f74786c65c4a2b665e7f0f0128b8145d0b92`）离线生成百度地图 `10%` APK（`168,665,605` 字节 / `160.9 MiB`，SHA-256 `6deffaccd43927b56960a78cf88bbb6837060b4438eb42e81fedb2b68fa3835c`），并通过 `DocumentViewPicker.save()` 导出。
  - 桌面全门禁外检（针对 HarmonyOS HUKS 实际导出包 `.build/evidence/phase3-ohos/ohos-baidu-dock-10.apk` 与 `extractNativeLibs=false` 样例包 `.build/evidence/phase3-desktop/fixture-dock-10.apk`）：
    - `apksigner verify --min-sdk-version 28 --verbose`: **Verifies**（v2 only）。
    - `zipalign -c 4` / `zipalign -c -p 4` / `zipalign -c -P 16 4`: **全部 PASS**。
    - `aapt2 dump badging`: 包名 `com.baidu.naviauto` / `versionCode='1655'` 保持一致。
    - `tools/verify_apk_artifact.py`: **PASS**（`trackedEntryCount: 11846`, `injectedOnResumeCount: 7`, `helperDexMode: appended_dex`）。
  - Android 模拟器（`Medium_Phone_API_37.0`, `emulator-5556`, `1080x2400`）：
    - 断网环境下安装并冷启动 HarmonyOS 导出 `160.9 MiB` 百度地图 `10%` APK，进程存活（PID `30867`），`logcat` 无任何崩溃/链接异常（零 `FATAL EXCEPTION`/`UnsatisfiedLinkError`/`dlopen failed`/`VerifyError`），`DockPadding` 日志确认 `height=2400 ratioTenths=100 baseBottom=0 bottom=240`，实拍截图 `p3_android_baidu_10.png` 确认底部 10% 避让生效；测试后已停止应用并恢复原有网络配置。
    - 安装 `extractNativeLibs=false` + 16 KiB `STORED` `.so` 样例包 `fixture-dock-10.apk`：**Success**。
  - 原始样例 APK SHA-256 保持 `92346bec69ae17840229e845556b7cae92916b335d687a22e2333eb045fd38d9` 未变更。

