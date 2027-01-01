# ISeeYou Replay · Flashback

[English](./README.md) · **简体中文**

ISeeYou（ICU）在 Leaves 服务端录制玩家的游戏数据包和背包变化。用 [ReplayMod](https://www.replaymod.com/) 或 [Flashback](https://github.com/Moulberry/Flashback) 打开回放，跳到想复核的时间点，就能查看当时记录的物品。

| 组件 | 用途 |
| --- | --- |
| [ISeeYou 2.3.0](./inventory/) | 服务端跟拍，记录背包变化、命令及可选的无尽背包事件。 |
| [ReplayBridge 1.2.0](./ReplayBridge/) | 将 `.mcpr` 转为 Flashback `.zip`，提供 Windows 图形界面和命令行、Linux 命令行。 |
| [ICUViewer 1.3.0](./ICUViewer/) | Fabric 客户端模组，回放时以只读方式查看物品和容器。 |

> **EternalChest（ETC，无尽背包）** 是 MCFKLXP2 另行开发的独立插件，暂不公开。ISeeYou 仅提供可选的 ETC 联动功能，不包含该插件本身。

**源码公开可见，不代表授权二次开发。** MCFKLXP2 对上述组件中的原创部分保留所有权利。详见[使用条款](./LICENSE)与[上游 MIT 声明](./notices/ISeeYou-MIT.txt)。

## 录制第一段回放

1. 准备 Java 21 和支持 Photographer API 的 [Leaves](https://github.com/LeavesMC/Leaves) 服务端。插件接受协议 767～774（1.21～1.21.11）。构建和实播验证基线为 **1.21.8**，其他组合请先在测试服验证。
2. 备份配置和录像，移走旧版 ISeeYou 与独立的 ICUInventory，只将 `ISeeYou-2.3.0.jar` 放入 `plugins/`。整合版不依赖 CommandAPI。
3. 检查 `plugins/ISeeYou/` 下的 [icu.conf](./inventory/src/main/resources/icu.conf) 和 [settings.yml](./inventory/src/main/resources/settings.yml)。**默认跟拍全部玩家，并记录背包和命令。** 请提前告知玩家，限制访问并设置保存期限。部分命令参数会隐藏，但录像不能视作匿名数据。
4. 用测试账号进服，移动物品后退出。等待 `replay/player/${name}@${uuid}/` 生成文件。默认 `format: replay`，把 `.mcpr` 放入客户端 `replay_recordings/` 即可用 ReplayMod 查看。

## 自动转为 Flashback

把转换器放到实际生效的 `settings.yml` 旁。Linux 用 `uname -m` 确认架构，选择对应文件，命名为 `ReplayBridge`，执行 `chmod 755 ./ReplayBridge`。Windows 使用 `ReplayBridge.exe`。不要使用软链接。

```yaml
format: flashback
converter: ReplayBridge  # Windows 填 ReplayBridge.exe
```

保存后执行 `/icu reload`，正在录制的镜头在结束时按新格式发布。转换失败会保留 `.mcpr`；转换成功且核对一致后，原 `.mcpr` 可能被删除。重要录像请另行备份。直接改扩展名不能转换格式。

## 在回放中看物品

安装 Fabric Loader、Fabric API、匹配的 ICUViewer 和回放模组，建议 ReplayMod 与 Flashback 分实例安装。打开录像，跳到目标时刻后使用以下本地命令：

| 命令 | 回放内用途 |
| --- | --- |
| `/icuinv [玩家]` | 查看背包、装备、末影箱和当前容器。 |
| `/etcinv [玩家] [页码]` | 查看已录制的无尽背包页面，从第 1 页开始。 |
| `/iculog` | 重显近期命令和存取事件，点击物品条目查看详情。 |
| `/icuhelp` | 重新显示帮助。 |

左键点潜影盒逐层打开，右键查看物品原始记录，在格子界面按 Esc 关闭所有叠窗。跳转时间后请重新打开。外盒本身不计层数，**保留盒内三层**，不保存第四层内容及各层 `custom_data`。旧档缺失的数据和未录到的页面无法补回。

## 录制模式

| 模式 | 默认行为 | 保存位置 |
| --- | --- | --- |
| 进服跟拍 | 默认开启，按玩家过滤规则录制 | `replay/player/` |
| 即时回放 | 默认关闭，启用后可按需保存最近一段时间的回放 | `replay/instant/` |
| 反作弊告警录制 | 默认关闭，按已安装的反作弊插件分别启用 | `replay/suspicious/` |

[配置默认值](./inventory/src/main/resources/icu.conf)还包括自动清理旧录像和高速移动时暂停录制，两项默认均关闭。支持对接 Themis、Matrix、Vulcan、Negativity、Grim、LightAntiCheat 和 Spartan。正式使用前，请用服务器当前安装的版本测试能否触发录制。

## 命令与权限

| 命令 | 所需权限 | 用途 |
| --- | --- | --- |
| `/icu reload` | `icu.reload` | 同时校验并重读两份配置；校验失败保留原配置。 |
| `/instantreplay` | `icu.instantreplay` | 即时回放开启后，保存自己最近一段时间的回放。 |
| `/instantreplay <player>` | `icu.instantreplay` + `icu.instantreplay.player` | 保存指定玩家的即时回放；控制台必须指定玩家。 |
| `/photographer create <name> [x y z] [world]` | `icu.photographer.create` | 创建摄影机；控制台必须指定坐标。 |
| `/photographer list` | `icu.photographer.list` | 列出摄影机。 |
| `/photographer remove <name>` | `icu.photographer.remove` | 移除指定摄影机。 |
| `/icutrack start <玩家> <镜头>`、`/icutrack stop <镜头>`、`/icutrack reload` | `icuinventory.console` | 仅服务端控制台：启动或停止跟拍、重载配置。 |

摄影机名称长度为 4～16 个字符，只能使用英文字母、数字和下划线。

## 从源码构建

按组件查看构建说明：[服务端](./inventory/README.md) · [转换器](./ReplayBridge/README.md) · [客户端](./ICUViewer/README.md)。服务端和游戏依赖需自行准备。

根目录的 `build.ps1` 默认构建 `inventory/` 下的 **2.3.0**。`src/` 下原有的 Kotlin 工程、根目录 `shadowJar` 任务与[原构建工作流](./.github/workflows/dev-build.yml)仍对应**上游 2.1.0**，不是新版整合包。

## 版权与使用限制

- **上游代码**：[MC-XiaoHei 的原版 ISeeYou](https://github.com/MC-XiaoHei/ISeeYou) 仍适用 [MIT 许可](./notices/ISeeYou-MIT.txt)。第三方组件分别遵循各自的许可。
- **MCFKLXP2 的原创部分**：[保留所有权利](./LICENSE)。除另有授权外，未经事先书面许可，不得复制、修改、转载或再发布这些内容，也不得分发含这些内容的修改版或编译产物。请分享[仓库原链接](https://github.com/MCFKLXP2/ISeeYou-Replay-FlashBack)，不要另建镜像。
- **公开仓库的 Fork**：[GitHub 服务条款](https://docs.github.com/en/site-policy/github-terms/github-terms-of-service#5-license-grant-to-other-users)允许用户在平台内查看和 Fork 公开仓库。这不等于额外取得对受限内容的修改或再发布许可。既有授权不受影响。
