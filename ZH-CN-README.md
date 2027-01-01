# ISeeYou Replay · Flashback

[English](./README.md) · **简体中文**

ISeeYou（ICU）在 Minecraft 服务端为符合条件的玩家创建跟拍镜头。玩家退出后，服务端会保存一份 `.mcpr` 回放，用 [ReplayMod](https://www.replaymod.com/) 打开就能切换视角，查看当时发生了什么。录制的是游戏数据包，不是逐帧视频。

> **这个仓库包含什么？** 当前公开的是基于 [MC-XiaoHei/ISeeYou](https://github.com/MC-XiaoHei/ISeeYou) 的 **ISeeYou 2.1.0** 录制插件，输出为 `.mcpr`。本仓库**不包含** Flashback 转换器 ReplayBridge、私人背包录制功能或 ICUViewer 客户端模组。把 `.mcpr` 改名为 `.zip` 并不能转换成 Flashback 回放。

## 录制第一段回放

1. 准备 **Java 21** 和支持 **Photographer（摄影师）API** 的服务端。当前构建目标为 [Leaves](https://github.com/LeavesMC/Leaves) **1.21.10**。没有该接口的普通 Paper 服务端无法使用。若使用 [Leaf](https://github.com/Winds-Studio/Leaf) 或 [Lophine](https://github.com/LuminolMC/Lophine)，请先确认接口版本兼容。
2. 把适配服务端的 [CommandAPI](https://docs.commandapi.dev/)（11.0.0 或更高版本）和 ISeeYou 插件 JAR 放入 `plugins/`，启动服务器，确认两个插件均已加载。
3. 对外开放前检查 `plugins/ISeeYou/icu.conf`。**默认黑名单为空，所有加入的玩家都会被跟拍。** 如果只录制指定玩家，请改用白名单，并选择按玩家名或 UUID 匹配。
4. 用测试账号进服，移动一段距离后退出。在服务端目录下查看 `replay/player/${name}@${uuid}/`，两个占位符会替换为玩家名和 UUID。
5. 将保存好的 `.mcpr` 复制到对应 Minecraft 版本的客户端实例目录 `replay_recordings/`，打开 ReplayMod 的回放查看器，确认能够播放。

请提前告知玩家录制范围，限制回放的访问权限并设置保存期限，不要把实服录像上传到公开仓库。镜头没有收到的私人背包槽位，事后无法仅靠录像还原。

## 录制模式

| 模式 | 默认行为 | 保存位置 |
| --- | --- | --- |
| 进服跟拍 | 默认开启，按玩家过滤规则录制 | `replay/player/` |
| 即时回放 | 默认关闭，启用后可按需保存最近一段时间的回放 | `replay/instant/` |
| 反作弊告警录制 | 默认关闭，按已安装的反作弊插件分别启用 | `replay/suspicious/` |

[配置默认值](./src/main/kotlin/cn/xor7/xiaohei/icu/config/ConfigModule.kt)还包括自动清理旧录像和高速移动时暂停录制，两项默认均关闭。支持对接 Themis、Matrix、Vulcan、Negativity、Grim、LightAntiCheat 和 Spartan。正式使用前，请用服务器当前安装的版本测试能否触发录制。

## 命令与权限

| 命令 | 所需权限 | 用途 |
| --- | --- | --- |
| `/icu reload` | `icu.reload` | 重新读取 `icu.conf`，请在控制台确认没有报错。 |
| `/instantreplay` | `icu.instantreplay` | 即时回放开启后，保存自己最近一段时间的回放。 |
| `/instantreplay <player>` | `icu.instantreplay` + `icu.instantreplay.player` | 保存指定玩家的即时回放；控制台必须指定玩家。 |
| `/photographer create <name> [x y z] [world]` | `icu.photographer.create` | 创建摄影机；控制台必须指定坐标。 |
| `/photographer list` | `icu.photographer.list` | 列出摄影机。 |
| `/photographer remove <name>` | `icu.photographer.remove` | 移除指定摄影机。 |

摄影机名称长度为 4～16 个字符，只能使用英文字母、数字和下划线。

## 构建公开版插件

安装 JDK 21 后执行：

```sh
git clone https://github.com/MCFKLXP2/ISeeYou-Replay-FlashBack.git
cd ISeeYou-Replay-FlashBack
./gradlew shadowJar
```

Windows 用户将最后一行换成 `.\gradlew.bat shadowJar`。预期产物为 `build/libs/ISeeYou-2.1.0.jar`。可在[发布页](https://github.com/MCFKLXP2/ISeeYou-Replay-FlashBack/releases)查看已发布的构建，也可以查阅[构建流程](./.github/workflows/dev-build.yml)。

## 版权与使用限制

- **上游代码**：[MC-XiaoHei 的原版 ISeeYou](https://github.com/MC-XiaoHei/ISeeYou) 仍适用 [MIT 许可](./notices/ISeeYou-MIT.txt)。第三方组件分别遵循各自的许可。
- **MCFKLXP2 的原创部分**：[保留所有权利](./LICENSE)。除另有授权外，未经事先书面许可，不得复制、修改、转载或再发布这些内容，也不得分发含这些内容的修改版或编译产物。请分享[仓库原链接](https://github.com/MCFKLXP2/ISeeYou-Replay-FlashBack)，不要另建镜像。
- **公开仓库的 Fork**：[GitHub 服务条款](https://docs.github.com/en/site-policy/github-terms/github-terms-of-service#5-license-grant-to-other-users)允许用户在平台内查看和 Fork 公开仓库。这不等于额外取得对受限内容的修改或再发布许可。既有授权不受影响。
