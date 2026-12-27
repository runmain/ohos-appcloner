# 实施计划：APK 导出跳过本地库改造

- **Change ID**：skip-native-libraries
- **Proposal**：[proposal.md](./proposal.md)
- **Design**：[design.md](./design.md)
- **当前阶段**：v2 Step 6 / G5。用户执行 G2、G3 审批并经 gate-guard 核验。G4 失败证据：.build/evidence/skip-native-libraries/g4-red-v2-core.log 和 g4-red-v2-verifier.log，旧版缺少保留数且错误接受漏库。
- **执行状态**：已阻塞，G5 待复核。定向证据目录 .build/evidence/skip-native-libraries/v2.R6Fgc9。Native 构建、模型、核心、独立校验、受保护条目、夹具、HAP 退出码依次为 1 / 0 / 255，具体以日志为准。旧样本对照退出码 1，设备查询退出码 0。当前工作区含签名身份替换逻辑，未对第三方应用运行该路径；需无签名替换的测试基线及隔离环境再进行真机验证。
- **交付状态**：待人工验收

## 1. 实施顺序

1. 契约整理（G2 后）：固定 skipNativeLibraries 语义、报告字段和历史迁移规则。
2. 测试左移（G4）：先运行库保留目标测试，记录旧过滤实现的有效红灯。
3. Native 最小实现（G5）：移除 .so 过滤；增加只读透传、逐库摘要和 fail-closed 校验。
4. 应用层接线（G5）：修正 NAPI、ArkTS、历史记录和 CLI 的参数/报告映射。
5. 回归与自审（G5/G6）：验证两种模式、签名/Manifest/DEX/ZIP 对齐及兼容性。
6. API 29 E2E（G6）：用百度地图源包生成 skip=true APK，保留数据安装到 MAR-AL00，冷启动并观察至少 60 秒；只针对 com.baidu.naviauto。

## 2. 验收映射

| 验收标准 | 验证命令/用例 | 阶段 |
|---|---|---|
| AC-001 | ArkTS 模型/页面检查；Native 默认值和 NAPI 参数测试 | G5 |
| AC-002 | CLI skip=true；逐个比较源/输出 .so 名称、解压长度、SHA-256；检查报告 | G5 |
| AC-003 | CLI skip=false；同样比较 .so，并运行 Manifest、资源、DEX、签名和 ZIP 对齐校验 | G5 |
| AC-004 | adb -s 5GKGL20426000016 install -r、启动、PID/Activity 轮询、logcat/crash buffer，至少 60 秒 | G6 |
| AC-005 / BN-003 | 操作日志只出现 com.baidu.naviauto；不查询、不安装、不卸载、不启动、不清数据 com.applisto.appcloner | G6 |
| BN-001 | 缺库、多库、ABI 改名或内容摘要不一致时校验失败 | G4/G5 |
| BN-002 | 出现 FATAL、Fatal signal、进程退出或循环重启时，E2E 判定失败并保留证据 | G6 |

## 3. 环境与证据

- Native CLI、Python 校验器和 Node/ArkTS 定向测试使用仓库现有工具链。
- Android 目标：5GKGL20426000016，API 29，MAR-AL00，已安装包仅允许保留数据更新。
- HarmonyOS HDC 当前无在线目标；本轮只做 HAP 构建检查，不宣称鸿蒙实机 E2E。
- 证据目录：.build/evidence/skip-native-libraries/<timestamp>/，保存命令输出、报告、ZIP 条目摘要、SHA-256、安装结果、logcat、crash buffer、dumpsys。图片压缩后单文件不得超过 100 KB。

## 4. 停止条件与完成判定

- 目标测试连续三轮无进展、设备离线、安装失败、签名/Manifest/非 native 资源校验失败，立即停止并报告。
- 发现需要修改 com.applisto.appcloner、系统配置或绕过第三方鉴权，立即停止。
- 只有 AC-001–AC-005、BN-001–BN-003 均有实际证据，且 G6 自审通过，才可请求 G7；本地完成不等于提交或推送。
