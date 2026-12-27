# 技术设计：APK 导出权限与原包能力一致性

- **Change ID**：`apk-export-permission-parity`
- **关联提案**：[proposal.md](./proposal.md)
- **基线**：`feat/apk-export-workflow@fd5183d`，HarmonyOS SDK 26.0.0（API 26），Android 最低运行目标 API 28（Android 9）
- **当前阶段**：Step 4 / G3 设计、规格、计划与环境就绪，等待人工确认

## 1. 设计结论

采用“静态不变量 + 导出回读 + 受控运行矩阵”三层校验，不通过包名、版本号或单一权限列表推断能力一致：

1. **静态层**：Native 生成流程对 `AndroidManifest.xml` 做逐字节 SHA-256 对照，并对所有未被允许修改的 APK 条目做内容摘要对照。Manifest 不一致、受保护条目增删或同长度替换均 fail-closed。
2. **导出层**：系统文件选择器写入后立即尝试独立回读，以生成报告中的整包 SHA-256 和字节数为基准。回读成功才记为 `verified`；系统仅授予写入权限时保留文件并记为 `written_unverified`，UI 明确提示并允许另选可读位置重试。
3. **运行层**：使用自有权限能力测试 APK，在当前已连接的 Android API 37 虚拟机上，以干净安装状态对照原包、0% 导出包、10% 导出包，验证声明、系统授权、能力实际结果和崩溃/ANR。API 37 E2E 只作为该 API 的证据；Android 9/API 28 兼容性仍需独立验证。

此设计不修改目标 APK 的权限，不静默代授权限，不恢复原签名，不依赖百度地图的包名或页面结构。

## 2. 模块边界与数据流

```text
原始 APK
  │
  ├─ Native precheck
  │    ├─ manifestBytesSha256
  │    ├─ protectedEntriesDigest (排序后的 name,size,sha256)
  │    └─ package/version/DEX 结构
  │
  ├─ DEX 注入 + ZIP 重打包 + HUKS/APK v2 签名
  │
  ├─ Native final verify
  │    ├─ manifestBytesSha256 == source
  │    ├─ protectedEntriesDigest == source
  │    ├─ v2 signature / alignment / identity
  │    └─ outputSha256
  │
  ├─ HistoryStore（只持久化 Native 已验证报告）
  │
  └─ FileBridge.exportApk
       ├─ picker.save(newFileNames=[validatedName])
       ├─ 流式写入 + fsync + 字节数检查
       ├─ 可读 URI：独立流式回读 SHA-256
       └─ 不可读 URI：written_unverified，不冒充 verified
```

### 2.1 Native 引擎

#### 2.1.1 Manifest 与受保护条目不变量

- 在 `ZipArchive::precheck()` 读取并摘要完整二进制 `AndroidManifest.xml`，不解析后再重序列化；原始字节作为唯一基线。
- 将受保护条目集合扩展为所有**非目录、非 DEX、非旧签名元数据**条目，至少覆盖：`AndroidManifest.xml`、`resources.arsc`、`res/**`、`assets/**`、`lib/**`、`META-INF/services/**` 以及其他未声明为可变的资源条目。
- DEX 仅允许按现有注入策略变化；`META-INF/MANIFEST.MF`、`META-INF/*.SF`、`*.RSA`、`*.DSA`、`*.EC` 等旧签名条目属于明确可变范围。除此之外的条目增删、路径变化、长度变化或内容变化都失败。
- 以排序后的 `(entryName, uncompressedSize, contentSha256)` 形成 `protectedContentSha256`，同时保留 `protectedEntryCount`；失败信息带出第一个不一致条目名称与原因。
- Manifest 额外记录 `manifestSha256` 和 `manifestBytes`。最终校验同时执行字节数与摘要比较，不能只比较 package/version。

#### 2.1.2 报告与 NAPI 契约

扩展 `GenerateReport`：

```ts
interface GenerateReport {
  // 现有字段保持不变
  manifestSha256: string;
  manifestBytes: number;
  manifestVerified: boolean;
  protectedContentSha256: string;
  protectedEntryCount: number;
}
```

`manifestVerified` 只有在最终 APK 回读校验通过后才为 `true`。ArkTS 不自行推断该字段；`HistoryStore.add()` 拒绝缺少这些字段或 `manifestVerified=false` 的报告。

#### 2.1.3 原生库与 SO 完整性

现有 `lib/**/*.so` 对齐和压缩策略继续保留；本变更将 `.so` 内容摘要纳入统一受保护条目摘要。允许 ZIP local header、压缩方式和对齐填充按既有策略变化，但解压后的路径、长度、SHA-256 必须一致。这样可以直接回答“是否破坏原有 so 文件”，而不是仅检查安装能否启动。

### 2.2 ArkTS 文件导出与历史状态

#### 2.2.1 导出状态机

将历史项的导出结果从单一布尔值提升为：

```ts
type ExportStatus = 'not_exported' | 'verified' | 'written_unverified' | 'failed';
```

- 旧记录 exported=true 迁移为 written_unverified，false 迁移为 not_exported。历史包缺少生成时的清单证据时标为 legacy_unverified。
- `verified`：目标 URI 关闭后可读，独立回读的字节数与 SHA-256 均等于 `report.outputSha256`。
- `written_unverified`：写入、fsync、长度检查和写入阶段摘要完成，但重新打开 URI 被系统拒绝或提供方不支持回读；保留文件，禁止展示“校验通过”。
- `failed`：I/O 错误、截断、摘要不符、无可信基准或其他无法区分的错误；不覆盖已有 `verified` 记录。取消选择不改变历史状态。

`FileBridge` 继续在 `TaskPool` 中执行 1 MiB 流式复制；新增同一任务内的目标 URI 回读尝试和增量 SHA-256。摘要算法使用 SDK 26.0.0 本地声明的增量 SHA-256 能力；若目标 URI 不能被 `READ_ONLY` 打开，则返回明确的 `written_unverified` 领域结果，而不是抛出通用成功。

#### 2.2.2 文件名与 UI

- 默认名称沿用 `HistoryStore.defaultExportNameForItem()`：`<源文件名去扩展>.<versionName 或回退 versionCode>.apk`，例如 `baidumap.apk` → `baidumap.1655.apk`。
- 用户可修改名称，继续使用现有 `normalizeExportName()`，拒绝路径分隔符、控制字符、空名称和双扩展逃逸。
- 导出结果文案区分“已校验导出”和“已写入，无法回读验证”；后者提供“另选位置重试”，不自动删除目标文件。
- 页面状态、弹层和底部操作栏保持现有 V2 状态体系与导航条安全区策略，不在导出校验期间阻塞 UI 线程。

### 2.3 Android 权限能力测试夹具

新增隔离的 `permission_fixture` APK，仅连接本地测试服务，不访问生产服务或真实账号。其 Manifest 固定声明并实际触发以下能力：

- `INTERNET`：向 `127.0.0.1`/`10.0.2.2` 受控 HTTP 服务发起请求并校验响应；
- `ACCESS_COARSE_LOCATION`、`ACCESS_FINE_LOCATION`（如声明后台定位则单独列出）：通过模拟器位置注入后验证前台回调与授权拒绝降级；
- `SYSTEM_ALERT_WINDOW`：经系统设置页授权后显示、拖动和关闭悬浮层；
- `android:supportsPictureInPicture=true`：进入、停留、退出画中画并核验 Activity 状态；
- 代表性运行时权限（相机、录音、通知/前台服务，按 API 适用性执行）：验证首次申请、拒绝降级、再次授权和重启状态。

夹具的静态 Manifest 作为“原包”基线；导出的 0% 和 10% 包必须保持该 Manifest 二进制不变。运行测试不把系统因重签名、历史授权或厂商策略产生的差异误判为静态权限丢失，差异单列为 `system_policy_delta`。

## 3. 运行对照矩阵

每个平台均使用干净安装状态和同一操作脚本，顺序如下：

| 维度 | 原始 APK | 0% 导出 APK | 10% 导出 APK |
|---|---:|---:|---:|
| Android API 37（现有虚拟机） | 必测 | 必测 | 必测 |

每个单元保存：设备 API/ABI、APK SHA-256、包名/versionCode、证书指纹、`dumpsys package` 权限请求/授予状态、相关 AppOps、操作步骤、结果、logcat 崩溃/ANR 摘要和截图/布局树。百度地图只作为大包回归样本；权限能力判断以自有夹具为准。

## 4. 失败语义与回滚

- Native 静态校验失败：不写入可导出历史，不覆盖已有成功包，清理本次暂存输出。
- 导出目标回读失败：按方案 A 保留文件并写 `written_unverified`，可从历史记录重新选择位置；不自动删除用户文件。
- 目标文件摘要不匹配：标记 `failed`，提示目标可能已损坏；保留既有成功历史。
- 运行能力失败：报告中区分“声明不一致”“授权状态不一致”“功能调用失败”“系统策略差异”“崩溃/ANR”，禁止用安装成功替代功能通过。
- 所有新增状态字段采用版本化 JSON 迁移，未知字段 fail-safe，旧历史可读取但不能伪造新的 verified 证据。

## 5. 兼容性与性能取舍

- Android 9 仍是原项目兼容目标；本次按用户要求只在现有 API 37 虚拟机执行 Android E2E，结果不替代 Android 9/API 28 实测。实现仍需遵守 Android 9 API 可用性边界。
- Manifest/资源摘要采用流式读取；不把完整 APK 或全部条目一次性载入 ArkTS 内存。单条 Manifest 设解析上限，超限直接拒绝。
- 导出回读会增加一次 I/O，状态中单列“生成耗时”和“导出回读耗时”，避免把回读成本误认为 Native 生成卡死。
- 只有真实 URI 无法回读时才降级 `written_unverified`；一般 I/O 异常和摘要不匹配仍是失败。
