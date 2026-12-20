# GitHub 公开仓库 · Bridge 0.1.10

在 Windows 的 `%LOCALAPPDATA%\NiveaInk\Bridge\github.json` 保存一份由 github.example.json 复制的配置。填 GitHub 登录名。repositories 留空时按最近推送自动选最多八个公开仓库；填仓库名称数组时按指定顺序展示同一账号名下匹配的公开仓库。默认 900 秒采集一次，intervalSeconds 支持 900–1500 秒。清空用户名或移除配置即可停用；修改后 Bridge 在下次轮询检查时刷新作用域。直接运行 Python 时可用 `--github-config` 指定独立文件。

公开模式无需 Token。电脑端可选进程环境变量 `NIVEA_GITHUB_TOKEN`，仅用于公开仓库清单，可选择最小只读权限。提交与 Release 查询使用匿名读取。Windows 启动器沿用当前用户环境，需在同一 Windows 进程会话中设置后重启 Bridge 才会看到新环境。请使用本机凭据管理工具在启动进程时注入，配置文件只存账号、选择与间隔。ESP32 接收经过筛选的公开展示字段。私有仓库、网页爬取与写操作留待后续授权设计。

部署见 [升级说明](README.md)。启动器继续校验可信 WLAN，保留现有 runtimeDirectory 与配对。GitHub Token 独立于 Bridge 配对密钥，Codex 子进程的环境也会剔除它。

GitHub HTTPS 由 Python urllib 发起，Windows 使用 truststore 0.10.5 和本机系统信任。连接或读取超时等待 0.5 秒后重试一次，每次仍使用 5 秒 socket 超时。Bridge 启动后，如果首次仓库列表采集遇到传输错误、超时或未要求等待的 HTTP 408、500、502、503、504，每轮失败后依次等待 15、30、60、120、300 秒，最多补采五次。成功获取列表（含空列表或部分详情缺失）、用完补采次数或出现其他错误后，恢复配置的常规周期，默认 15 分钟。证书、认证及响应格式错误不触发短间隔补采。遇到限流按 `Retry-After` 或速率重置时间调度下一轮，详情请求立即停止。

仓库列表成功时以 `ready` 发布。提交和 Release 请求分别降级，失败字段为 `null` 且 `partial: true`。真实空仓库列表的 `owned` 为 0。仓库列表遇到临时故障时，保留同一作用域的整个最近成功包与原 `updatedAt`。Snapshot 按时间标为 `cached` 或 `stale`，原因在 `errors` 中。认证失败或作用域变化会清除先前数据。缓存仅存在于当前 Bridge 进程内。

冷启动没有有效列表时，Snapshot 状态为 `no_data`，包内 `state` 可为 `unavailable`、`rate_limited`、`auth_failed` 或 `unconfigured`。单模块端点对这类诊断包保留旧 H716 接受的 `X-Nivea-Status: cached` 报头，仓库内容与业务状态以包内字段为准。

旧固件可继续轮询原来的模块。模块路由为 `GET /api/v1/github/repositories`；完整快照的 modules 下也包含该类型。未配置状态、限流、鉴权问题和过期快照均在页面或快照诊断中区分。无配置时无需连接 GitHub。修改现有 WLAN 设置和启用稀疏 Usage 均非部署所需步骤。

[GitHub REST 仓库列表](https://docs.github.com/en/rest/repos/repos#list-repositories-for-a-user) · [条件请求与速率限制](https://docs.github.com/en/rest/using-the-rest-api/best-practices-for-using-the-rest-api)

在 Windows 上执行 `python -B -m unittest discover -v` 前，将 NIVEA_RECEIVER_TEST_EXE 指到 M6.1 主机接收器，将 NIVEA_LEGACY_RECEIVER_EXE 指到 M5.3 主机接收器。二者用于验证真实序列化和版本兼容。公开 API 检查使用已知公开示例账号与仓库。
