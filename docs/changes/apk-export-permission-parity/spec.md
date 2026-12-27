# 行为规格：APK 权限、组件与导出完整性对照

- **Change ID**：`apk-export-permission-parity`
- **来源**：[proposal.md](./proposal.md) · [design.md](./design.md)
- **状态**：G2 已确认，G3 待确认；本文是实施前的可执行契约

## 1. 领域数据契约

### 1.1 Native `GenerateReport`

| 字段 | 类型 | 必须条件 |
|---|---|---|
| `manifestSha256` | 64 位十六进制字符串 | 原始与最终 `AndroidManifest.xml` 解压内容摘要 |
| `manifestBytes` | 正整数 | 原始与最终 Manifest 字节数相同 |
| `manifestVerified` | `true` | 仅最终回读校验完整通过时为 `true` |
| `protectedContentSha256` | 64 位十六进制字符串 | 排序后的受保护条目内容摘要 |
| `protectedEntryCount` | 非负整数 | 原始与最终受保护条目数量相同 |

缺少字段、类型不符、摘要格式不符或 `manifestVerified=false` 时，报告不是可持久化的成功报告。

### 1.2 历史导出状态

```ts
type ExportStatus = 'not_exported' | 'verified' | 'written_unverified' | 'failed';
```

不变量：

1. `verified` 必须同时具有 `outputSha256`、目标写入成功、目标字节数匹配和目标独立回读摘要匹配。
2. `written_unverified` 不得显示“校验通过”，但文件仍可由用户在文件管理器中使用；允许再次导出。
3. `failed` 不得覆盖已经存在的 `verified` 历史；失败原因必须可区分取消、无权限、回读不可用、截断和摘要不匹配。
4. 旧版 exported=true 映射为 written_unverified，false 映射为 not_exported；不得追认回读。取消不写入历史。

## 2. 行为规格

### 2.1 生成前后静态一致性

| ID | Given | When | Then |
|---|---|---|---|
| S-001 | 输入是完整单体 APK | 开始生成 | 读取完整二进制 Manifest 和受保护条目摘要 |
| S-002 | DEX 注入与重打包成功 | 最终校验 | Manifest 字节数与 SHA-256 必须和输入一致 |
| S-003 | `AndroidManifest.xml`、`assets/**`、`lib/**`、`res/**` 或其他受保护条目被增删/替换 | 最终校验 | 失败并指出条目；不持久化历史 |
| S-004 | 仅 DEX、ZIP 对齐、压缩布局或新签名块发生允许变化 | 最终校验 | 只要受保护内容与 Manifest 不变，继续执行 v2/身份/对齐校验 |

### 2.2 导出回读

| ID | Given | When | Then |
|---|---|---|---|
| S-010 | Native 报告已验证 | 选择目标 URI 并完成写入 | fsync、长度检查和写入摘要完成 |
| S-011 | 目标 URI 可重新以只读打开 | 写入后回读 | 摘要/长度匹配才标记 `verified` |
| S-012 | 目标 URI 只能写入，不能只读 | 写入后回读 | 保留文件，标记 `written_unverified`，提示另选可读位置 |
| S-013 | 目标文件截断、摘要不匹配或 I/O 异常 | 写入/回读 | 标记 `failed`，不得标记 `verified` |
| S-014 | 用户取消文件选择器 | 导出流程 | 不写导出成功记录，不报系统故障 |

### 2.3 权限与系统能力

| ID | Given | When | Then |
|---|---|---|---|
| S-020 | 原始、0%、10% APK 已安装于干净 API 37 现有虚拟机 | 读取包管理信息 | requested permissions、组件声明、PiP 标志和 overlay 声明一致 |
| S-021 | 夹具请求定位权限并处于允许状态 | 注入模拟位置 | 产生有效前台定位回调；拒绝时进入明确降级态 |
| S-022 | 夹具已获网络能力 | 请求本地 HTTP 服务 | 响应状态、内容摘要和超时行为符合基线 |
| S-023 | 夹具已获 overlay 特殊授权 | 启动悬浮服务 | 悬浮层可显示、拖动、关闭；撤销授权后不再显示 |
| S-024 | 夹具声明支持 PiP | 点击进入/退出 | Activity 进入 PiP、返回主窗口，状态与原包一致 |
| S-025 | 发生前后台切换、旋转或窗口切换 | 运行能力测试 | 不新增崩溃、ANR、权限死循环或 Dock 避让累加 |

## 3. 反向规格

| ID | 违反条件 | 必须结果 |
|---|---|---|
| B-001 | 同长度资源、SO 或 Manifest 内容被替换 | 摘要校验失败 |
| B-002 | 只有 package/versionCode 相同、Manifest 其他属性不同 | 不得通过 |
| B-003 | 目标 URI 回读失败 | 不得显示 `verified` |
| B-004 | 仅在 API 37 虚拟机完成 E2E | Android 9/API 28 兼容性仍为 not_evaluated，不得宣称已验证 |
| B-005 | 功能调用崩溃或 ANR | 该能力失败，不能以静态权限列表通过替代 |
| B-006 | 原包未声明或未支持某能力 | 不得由导出流程新增声明或静默授予 |

## 4. 证据格式

每个矩阵单元输出机器可读 JSON，最少包含：`platformApi`、`abi`、`apkSha256`、`packageName`、`versionCode`、`certificateSha256`、`requestedPermissions`、`grantedPermissions`、`appOps`、`capabilityResults`、`crashSummary`、`anrSummary`、`evidencePaths`。任何未运行项目使用 `not_evaluated` 和具体原因，不使用空字符串冒充通过。
