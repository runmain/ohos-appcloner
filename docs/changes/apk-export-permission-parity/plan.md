# 实施计划：APK 导出权限与原包能力一致性

- **Change ID**：`apk-export-permission-parity`
- **关联文档**：[proposal.md](./proposal.md) · [design.md](./design.md) · [spec.md](./spec.md)
- **基线**：feat/apk-export-workflow@fd5183d；HarmonyOS SDK 26.0.0；Android E2E 使用现有 API 37 虚拟机
- **当前阶段**：Step 6 / G5 实现与验证
- **执行状态**：进行中
- **交付状态**：待人工验收

## 1. 门禁与授权状态

| 门禁 | 状态 | 证据 |
|---|---|---|
| G0 | passed | 选择完整加固范围，确定 SDK 26.0.0 基线 |
| G1 | passed | 复用 Native 校验、输出摘要、系统保存和现有模拟器证据 |
| G2 | passed | 2026-12-26 用户明确回复“确认 G2”；接受现有 API 37 虚拟机作为本次 Android E2E 矩阵，Android 9 兼容目标另行保留 |
| G3 | passed | 用户确认 G3，按 SDK 26 和 API 37 模拟器矩阵执行 |
| G4 | passed | 目标测试已写入并产生有效红灯；原生报告缺少 Manifest/保护内容完整性字段，历史层接受缺完整性证明的报告，导出状态模型缺失 |
| G5 | in_progress | Native、ArkTS 和独立校验器联调；实际导出及权限功能对照待验证 |
| G6 | pending | 自审与复验 |
| G7 | pending | 交付确认 |

## 2. 实施顺序与测试映射

### 阶段 A：建立权限/完整性夹具与红灯测试（G4）

1. 扩展 `tools/fixtures` 或新增 `tools/permission_fixture/`，生成包含定位、网络、PiP、悬浮窗、相机/录音/通知/前台服务代表能力的隔离 APK；所有网络请求只指向本地受控服务。
2. 新增 Manifest/受保护条目一致性测试：
   - 原始与生成 APK 的 `AndroidManifest.xml` 字节不同、同长度替换、条目删除/新增均应失败；
   - `assets/**`、`lib/**/*.so`、`res/**` 同长度替换均应失败；
   - 仅 DEX、签名块、ZIP 对齐变化允许通过。
3. 新增 `FileBridge` 导出状态契约测试：回读成功→`verified`；只写 URI→`written_unverified`；截断/摘要不符→`failed`；取消→不产生成功记录。
4. 先运行目标测试，记录待实现功能导致的有效红灯；环境失败与代码红灯分开记录。

**映射**：S-001～S-004、S-010～S-014、B-001～B-003。

**G4 红灯记录（2026-12-26）**：

- ./tools/build_fixture.sh：通过；夹具声明定位、网络、overlay、PiP、相机、录音、前台服务和通知权限，并包含 assets/protected.bin。
- python3 -m unittest tools.tests.test_core.CoreContractTests.test_permission_fixture_manifest_declares_supported_capabilities tools.tests.test_core.CoreContractTests.test_valid_fixture_is_transformed_and_verified tools.tests.test_verifier.IndependentVerifierTests.test_valid_signature_and_all_protected_entries -v：1 项通过、2 项以 KeyError: manifestVerified 失败；当前报告未承载新完整性契约。
- node tools/tests/test_models.cjs：红灯，缺少 Manifest/受保护内容证据的报告仍被历史层接受。
- node tools/tests/test_export_status.cjs：红灯，历史层没有 not_exported / verified / written-unverified 状态模型。
- 原始日志：.build/evidence/apk-export-permission-parity/{fixture-build,native-red,model-red,export-status-red}.log。

### 阶段 B：Native 最小实现与绿灯（G5）

1. 在 `zip_repacker`/`pipeline`/`apk_v2_verifier` 增加 Manifest 字节摘要及完整受保护条目摘要，保持 DEX/签名/对齐既有策略。
2. 同步 `GenerateReport` 的 C++、NAPI 转换、`.d.ts`、ArkTS `HistoryStore` 校验。
3. 在 `FileBridge` 中加入流式回读摘要和 `ExportStatus` 迁移；保持 1 MiB TaskPool 流式 I/O，避免 UI 线程阻塞。
4. 更新导出页面和历史卡片文案，区分 verified 与 written_unverified；保留用户可编辑文件名和 `build.sh --deploy` 行为。
5. 运行受影响单测、Native 构建、ArkTS 类型检查和 HAP 构建，完成目标绿灯。

**映射**：AC-001～AC-003、BN-001～BN-003、S-001～S-014。

### 阶段 C：静态 APK 三包审计

对每个测试包执行：

```sh
python3 tools/verify_apk_artifact.py <original.apk> <generated-0.apk> --ratio-tenths 0
python3 tools/verify_apk_artifact.py <original.apk> <generated-10.apk> --ratio-tenths 100
"$ANDROID_HOME/build-tools/34.0.0/apksigner" verify --min-sdk-version 28 --verbose <generated.apk>
"$ANDROID_HOME/build-tools/34.0.0/aapt2" dump badging <generated.apk>
```

同时输出原包/0%/10% 的 Manifest SHA-256、请求权限集合、组件属性、PiP 标志、overlay 声明、SO/资源摘要和最终整包 SHA-256。

**停止条件**：任意静态摘要不一致、v2 验签失败、包身份变化或受保护条目数量变化时停止，不进入功能矩阵。

### 阶段 D：HarmonyOS 模拟器导入、生成、导出回读

1. 使用 SDK 26.0.0 构建并安装 HAP；保持生成过程禁止锁屏，记录每阶段耗时、总耗时和导出回读耗时。
2. 在 `Pura X Max` 模拟器中导入权限夹具和百度地图样本，分别生成 0%/10% 包。
3. 通过系统选择器导出到可回读位置，核验 `verified`；再使用只写/不可回读的受控 URI（若模拟器提供该能力）核验 `written_unverified` 文案和重试路径。
4. 关闭并重新打开应用，确认历史记录不追认未回读导出；重复导出不得覆盖已验证文件或伪造成功。

**映射**：AC-003、AC-007、BN-002、S-010～S-014。

### 阶段 E：现有 Android API 37 虚拟机功能 E2E

API 37 虚拟机使用三个干净包状态：原始、0%、10%。测试顺序固定为：

1. 安装并记录包摘要/证书/`dumpsys package`；
2. 读取 requested/granted permissions 与 AppOps；
3. 定位：允许→注入位置→检查回调；拒绝→检查降级；重启后复查；
4. 网络：启动本地 HTTP 服务→请求→校验响应→停止服务；
5. PiP：进入→保持→退出→前后台切换；
6. 悬浮窗：授权→显示/拖动/关闭→撤销授权；
7. 代表性相机/录音/通知/前台服务权限按 API 适用性执行；
8. 旋转、后台恢复、重复进入主界面，抓取 logcat 的 crash/ANR 和窗口布局证据。

建议命令入口（实现阶段固定到脚本并记录实际 AVD 名称）：

```sh
adb -s <api37-device> install -r <apk>
adb -s <device> shell dumpsys package <package>
adb -s <device> shell appops get <package>
adb -s <device> logcat -d -b crash
adb -s <device> shell dumpsys activity activities
```

**映射**：AC-004～AC-007、BN-004、S-020～S-025、B-004～B-006。Android 9/API 28 运行兼容性不由此矩阵覆盖，保持 not_evaluated。

### 阶段 F：独立复核、证据归档与交付

1. 主代理独立复核 Native diff、ArkTS 状态迁移、Manifest/权限审计、SO 摘要和 Android 9 兼容性。
2. 重新运行受影响测试、HAP 构建、Native 构建、静态审计和双平台 E2E；产物 hash 在安装前记录。
3. 更新本 Plan 的实际命令、版本、结果、证据路径和未验证项；生成机器可读矩阵报告。
4. 在 G6 通过前不提交；G7 由用户确认后才允许 commit/push。

## 3. 环境就绪核验

在 G3 请求确认前只做只读检查，不修改代码：

| 环境 | 核验方式 | 通过条件 |
|---|---|---|
| DevEco/SDK | `tools/build_hap.sh --help`、SDK 目录检查 | SDK 26.0.0 与 Hvigor 可用 |
| HarmonyOS 模拟器 | `hdc list targets` | 有唯一在线目标或明确记录阻塞 |
| Android 工具链 | adb version、emulator -list-avds、aapt2/apksigner | 现有 API 37 虚拟机可启动或记录具体阻塞 |
| 现有构建 | `git status`、现有证据目录检查 | 不覆盖用户改动；复用已有基线证据 |
| 大包样本 | `/Users/runmain/Downloads/BaiduMapForAuto_AndroidPhone_x640001.apk` stat/hash | 文件存在、可读、摘要固定 |

### 3.1 2026-12-26 只读核验结果

| 环境 | 结果 | 证据与影响 |
|---|---|---|
| HarmonyOS SDK 26.0.0 | ready | DevEco ETS SDK 元数据为 26.0.0.105 / API 26；Hvigor、HDC 可用 |
| HarmonyOS 模拟器 | connected | HDC 唯一 TCP 目标 Connected；设备查询返回 emulator、API 26、aarch64 |
| Android API 37 | connected | ADB 现有虚拟机 Medium_Phone_API_37.0，SDK 37、arm64-v8a、启动完成；系统声明 GPS 和画中画能力 |
| Android build-tools 34.0.0 | ready | `aapt2` 与 `apksigner` 可执行 |
| 百度地图样本 | ready | 168,365,393 bytes；SHA-256 `92346bec69ae17840229e845556b7cae92916b335d687a22e2333eb045fd38d9` |

**G3 核验记录**：已确认。API 37 功能验证不替代 Android 9（API 28）实测。

## 4. 完成与停止条件

- G3：设计、规格、计划非空，环境核验结果已写入本文，用户明确确认后方可写测试代码。
- G4：目标测试有效红灯，或按逐项依据合法标记 `not_applicable`；不得用环境失败冒充红灯。
- G5：实现后目标测试、受影响回归和构建均通过。
- G6：独立自审完成，权限/Manifest/SO/Android 9/导出状态无遗漏，重新验证全绿。
- 任意阶段连续 3 轮无进展、模拟器不可恢复、签名/profile 不匹配或证据不能复现时立即停止并报告。
- Android 9 实车、厂商特殊权限策略和无法回读的第三方 URI 若本机没有真实证据，保持 `not_evaluated`，不得写成通过。



### G5 复跑记录

- 修复 ZIP 对齐字段长度不足，保留 SDK SHA-256，并在选择保存目标前检查能力。关闭写入句柄后再独立回读；旧记录不追认。
- 本地回归：Python、模型、导出状态及 FileBridge 用例通过。构建及回归日志：.build/evidence/apk-export-permission-parity/ 下的 hap-final.log、recheck.log、*-recheck.log。SDK 对 createMd 仍有两处系统能力警告。
- 百度样本桌面 0%/10% 静态对照：通过，见 static.* 目录。权限夹具见 tools/permission_fixture，设备记录见 lab.KG9664/oh.log 及 android.log。鸿蒙系统保存三包矩阵仍待完成。
- 恢复：核对日志与设备状态，继续系统导出、权限矩阵、窗口与异常复查。G5 尚未放行。


### G5 续测

- 恢复 SDK 分块 SHA-256，回读计时从写句柄关闭、源摘要核对后开始。重新运行模型、文件桥及 Python 回归，重新构建并在 API 26 模拟器安装签名 HAP。日志：hap-resume.log、native-resume.log 和 *-resume.log。
- 鸿蒙系统导出：未完成；Android API 37：三包功能对照待完成。证据在 .build/evidence/apk-export-permission-parity/lab.KG9664/resume.log。

~~~text
AssertionError
~~~

当前保留 G5，尚未完成全矩阵验收。

### G5 鉴权兼容性阻塞（2026-12-26）

- 用户在 Android 真机上观察到“鉴权解析失败，请检查鉴权文件的正确性”。该提示针对整个 APK 鉴权链路，不是定位权限缺失。
- 原包与导出包的 `AndroidManifest.xml`、`assets/authConfig.dat`、`assets/licence/pub_auth.pem`、`resources.arsc` 均逐字节一致；对应 SHA-256 已记录于 `.build/evidence/apk-export-permission-parity/auth-signature-findings.log`。
- 原包证书 SHA-256：`6c83103c7a7d0eb165cb77098b10a0747ba5320c6830ac23bb48c5a7ced67eb5`（`CN=baidu`）。导出包证书 SHA-256：`83523bd1613eea1afeabf3319868f74786c65c4a2b665e7f0f0128b8145d0b92`（`CN=AppCloner Local Signer`）。手机已安装的上一版导出包证书为另一枚 AppCloner 本地证书 `0ec937bd7a55f9934f30bbf4f6538901f8ae3534d3c2828148728eb4ec5abd6f`。
- 结论：当前导出流程保留了鉴权文件内容，但必然改变 APK 签名身份；对绑定原厂证书的 APK，无法仅靠权限、Manifest、SO 或 ZIP 修复鉴权。原厂私钥不在本项目，不能生成与百度原包相同的签名身份。
- 状态：G5 受第三方签名绑定能力阻塞，未将该百度包标记为兼容通过。通用能力仍可对不绑定原签名的 APK 继续验证。

### G5 签名读取兼容修复（2026-12-26）

- 对照包 `/Users/runmain/Downloads/百度地图-22.1.3.clone.apk` 显示：其新增 `classes6.dex`、`libappcloner.so`、`libsandhook.so`、`libsandhook-native.so`，并包含 `DisableSignatureVerification` / `IPackageManagerHook` / `Signatures` 等运行时兼容代码；不是只重签名。其 API 37 模拟器启动时 SandHook 自身发生 SIGSEGV，因此该对照包的运行证据仍以用户真机为准。
- 百度原包 DEX 静态分析确认存在多处 `PackageManager.getPackageInfo(..., 64)` 后读取 `PackageInfo.signatures` 的路径。此前实现没有处理该运行时读取，导致鉴权链拿到 AppCloner 新证书。
- 新增独立 `SignatureCompatibilityRuntime`：对 `PackageInfo.signatures` 读取统一返回源 APK 的 JAR 证书；Native pipeline 从源 APK 的 `META-INF/CERT.RSA/DSA/EC` 复制到私有 `assets/dockpadding/original_cert.rsa`，不修改百度原有鉴权文件。仅有源 JAR 证书时启用，其他 APK 保持原行为。
- Native 报告新增 `patchedSignatureReads`。百度 22.2.1 样本实际报告 `patchedActivities=7`、`patchedSignatureReads=27`，输出含 `assets/dockpadding/original_cert.rsa`，v2/Manifest/保护条目独立校验通过。
- API 37 AVD 实测：新导出包安装成功，`com.baidu.naviauto` 进程保持存活，`Displayed com.baidu.naviauto/.SlashActivity.DefaultActivity`；日志中 `FATAL EXCEPTION`、`Fatal signal`、`鉴权解析失败` 均为 0。证据：`.build/evidence/apk-export-permission-parity/compat-test/report.json`、`independent.json`、`runtime-summary.txt`、`logcat.txt`。
- 回归：Python 28 tests、ArkTS model 33 contracts、export status、FileBridge 8 scenarios、HAP build 均通过。HAP 已构建到 `entry/build/default/outputs/default/entry-default-signed.hap`；本轮 Harmony 模拟器 HDC 离线，未执行安装启动复核。
