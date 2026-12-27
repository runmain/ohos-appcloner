# 技术设计：跳过 APK 本地库改造并保留 SO

- **Change ID**：skip-native-libraries
- **关联提案**：[proposal.md](./proposal.md)
- **基线**：HarmonyOS SDK 26.0.0；GenerateOptions → pipeline → repackZip → verifyFinalApk
- **设计状态**：v2 草案，待 G3 人工确认

## 1. 行为契约

skipNativeLibraries=true 只控制是否对原生库执行改造，不控制文件是否进入输出包。输入 APK 中每个 lib/**/*.so 都必须在输出 APK 中存在，且路径、解压长度和解压内容 SHA-256 与输入一致。skipNativeLibraries=false 也必须保留并校验源库；该模式沿用现有改造链，但不得以静默丢库作为成功结果。

## 2. 不变量与失败策略

1. 源库集合与输出库集合必须完全相等；漏项、多项、ABI 路径变化均失败。
2. 每个源库的解压长度和 SHA-256 必须一致；压缩方式、ZIP extra、数据偏移可以变化，但不能改变解压内容。
3. skipNativeLibraries=true 时，Native pipeline 不调用任何 ELF/.so 改造逻辑，只允许做 ZIP 容器重排、对齐和最终签名所需的容器操作。
4. 任何校验失败都以错误结束导出，不生成成功报告；报告字段使用 nativeLibrariesPreserved，不再把删除数量标作成功。
5. 默认值保持 false，旧历史记录缺少该字段时按 false 迁移，不把历史删除产物标记为已保留。

## 3. 模块设计

### 3.1 Native ZIP repacker

- 保留源 .so 的 ZipEntry 并写入输出，删除逻辑只适用于旧签名条目，不适用于 lib/**/*.so。
- 将 .so 纳入 source precheck、tracked digest 和 final protected-entry 校验；保护摘要以源内容为基准。
- skipNativeLibraries=true 通过显式只读透传分支跳过 ELF 处理；extractNativeLibs、页对齐和压缩策略仍按既有 Android 兼容规则执行。
- 写入结束后比较源/输出库集合、解压长度、SHA-256；不一致立即 fail-closed。

### 3.2 Native/NAPI/ArkTS 契约

- GenerateOptions.skipNativeLibraries 可选布尔值，默认 false。
- 生成报告返回 skipNativeLibraries、nativeLibrariesPreserved、库集合校验结果。
- ArkTS 只负责传递选项和展示结果，不在 UI 层推断库数量。

### 3.3 独立校验器与 CLI

- CLI 同时支持 skip=true 和 skip=false，两种模式均执行逐库对照。
- verify_apk_artifact.py 不再把缺失库列入允许缺失集合；源库集合、大小和 SHA-256 是两个模式的共同硬约束。
- 测试报告区分跳过改造和跳过/删除文件；不存在删除成功语义。

### 3.4 UI 与历史记录

- 导出页开关文案为“跳过本地库改造”，默认关闭。
- 历史记录显示“跳过本地库改造 · 保留 N 个 SO”；旧记录按默认关闭显示，不伪造保留数量。

## 4. 兼容性与回滚

- 不改变 APK 的包名、权限、Manifest 业务内容、DEX 注入契约和签名流程。
- Android 9+ 目标只接受 APK 内 .so 解压内容不变；Android ZIP 对齐变化需独立验证。
- 如定向回归失败，回滚仅限本变更触及的文件和开关路径；不修改源 APK、设备配置或 com.applisto.appcloner。

## 5. 验证设计

1. 红灯：增加/修正目标测试，使旧的过滤 .so 实现因库集合不一致而失败。
2. 绿灯：CLI 生成两个模式的 APK，比较所有 .so 的名称、解压长度和 SHA-256，并检查报告字段。
3. 静态检查：Manifest、资源、DEX、签名和 ZIP 对齐校验；输出不得出现旧签名条目或意外条目。
4. API 29 E2E：只对 com.baidu.naviauto 执行保留数据安装、冷启动和至少 60 秒观察，记录 PID、前台 Activity、crash buffer 与 logcat；不操作 com.applisto.appcloner。
