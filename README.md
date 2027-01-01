# ISeeYou Replay · Flashback

**English** · [简体中文](./ZH-CN-README.md)

ISeeYou (ICU) records Minecraft sessions on the server. A camera follows each eligible player and saves a `.mcpr` replay when they leave. Open it in [ReplayMod](https://www.replaymod.com/) to review the scene from different angles. The server records game packets, not video frames.

> **What is in this repository?** This public fork contains the **ISeeYou 2.1.0** recorder from [MC-XiaoHei/ISeeYou](https://github.com/MC-XiaoHei/ISeeYou). It produces `.mcpr` files. The Flashback converter (ReplayBridge), private inventory recording and the ICUViewer client mod are **not included** in this source tree. Renaming a `.mcpr` file to `.zip` does not convert it to Flashback.

## Record your first replay

1. Use **Java 21** and a server with the **Photographer** API. The build targets [Leaves](https://github.com/LeavesMC/Leaves) **1.21.10**. A standard Paper server without this API will not work. Check the API version before trying [Leaf](https://github.com/Winds-Studio/Leaf) or [Lophine](https://github.com/LuminolMC/Lophine).
2. Put a compatible [CommandAPI](https://docs.commandapi.dev/) build (11.0.0 or later) and the ISeeYou plugin JAR in `plugins/`. Start the server and check that both plugins load.
3. Review `plugins/ISeeYou/icu.conf` before opening the server to players. **The default blacklist is empty, so all joining players are recorded.** To limit recording, use the whitelist and select names or UUIDs.
4. Join with a test account, move around and disconnect. Look under `replay/player/${name}@${uuid}/` in the server directory. The placeholders are replaced with the player’s name and UUID.
5. Copy the finished `.mcpr` to the `replay_recordings/` folder in a matching Minecraft instance. Open the Replay Viewer and check the recording before relying on it.

Let players know what is recorded. Keep replay files out of public repositories, limit who can read them and set a retention policy. A camera recording alone cannot reconstruct private inventory slots that were never sent to it.

## Recording modes

| Mode | Default | Where to look |
| --- | --- | --- |
| Follow on join | On, subject to the player filter | `replay/player/` |
| Instant replay | Off; when enabled, save a recent segment on demand | `replay/instant/` |
| Anti-cheat alerts | Off; enable each installed integration separately | `replay/suspicious/` |

The [configuration defaults](./src/main/kotlin/cn/xor7/xiaohei/icu/config/ConfigModule.kt) also cover automatic cleanup and pausing at high speed. Both are off by default. The available alert integrations are Themis, Matrix, Vulcan, Negativity, Grim, LightAntiCheat and Spartan. Test the integration with your installed version before using it for moderation.

## Commands and permissions

| Command | Permission | Action |
| --- | --- | --- |
| `/icu reload` | `icu.reload` | Reread `icu.conf`. Check the console for errors. |
| `/instantreplay` | `icu.instantreplay` | Save your recent segment if instant replay is enabled. |
| `/instantreplay <player>` | `icu.instantreplay` + `icu.instantreplay.player` | Save a player’s segment. The console must specify a player. |
| `/photographer create <name> [x y z] [world]` | `icu.photographer.create` | Place a camera. The console must specify coordinates. |
| `/photographer list` | `icu.photographer.list` | List cameras. |
| `/photographer remove <name>` | `icu.photographer.remove` | Remove a camera. |

Camera names must be 4–16 characters long and contain only letters, digits or underscores.

## Build the public plugin

With JDK 21 installed, run:

```sh
git clone https://github.com/MCFKLXP2/ISeeYou-Replay-FlashBack.git
cd ISeeYou-Replay-FlashBack
./gradlew shadowJar
```

On Windows, use `.\gradlew.bat shadowJar` for the last step. The expected output is `build/libs/ISeeYou-2.1.0.jar`. Check [Releases](https://github.com/MCFKLXP2/ISeeYou-Replay-FlashBack/releases) for published builds or see the [build workflow](./.github/workflows/dev-build.yml).

## Copyright and permissions

- **Upstream:** [MC-XiaoHei’s original ISeeYou](https://github.com/MC-XiaoHei/ISeeYou) remains under the [MIT license](./notices/ISeeYou-MIT.txt). Third-party components keep their own licenses.
- **Original material by MCFKLXP2:** [All rights reserved](./LICENSE). Unless otherwise permitted, copying, modifying, republishing or distributing that material, including modified builds, requires prior written permission. Please share a [link to this repository](https://github.com/MCFKLXP2/ISeeYou-Replay-FlashBack) instead of a mirror.
- **Public forks:** [GitHub’s terms](https://docs.github.com/en/site-policy/github-terms/github-terms-of-service#5-license-grant-to-other-users) allow users to view and fork public repositories on GitHub. That does not grant a separate license to modify or republish restricted material. Previously granted rights are unchanged.
