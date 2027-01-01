# ISeeYou Replay · Flashback

**English** · [简体中文](./ZH-CN-README.md)

Record a player on a Leaves server, open the replay in [ReplayMod](https://www.replaymod.com/) or [Flashback](https://github.com/Moulberry/Flashback), and inspect the recorded inventory at a chosen moment. ICU stores game packets and a separate inventory track, not video frames.

| Component | What it does |
| --- | --- |
| [ISeeYou 2.3.0](./inventory/) | Server plugin. Records cameras, inventory changes, commands and optional EternalChest events. |
| [ReplayBridge 1.2.0](./ReplayBridge/) | Converts `.mcpr` to Flashback `.zip`. Windows GUI/CLI and Linux CLI. |
| [ICUViewer 1.3.0](./ICUViewer/) | Fabric client mod for read-only inventory inspection during playback. |

> **EternalChest (ETC)** is a separate plugin developed by MCFKLXP2. It is not currently available to the public. ISeeYou offers optional integration with ETC but does not include the plugin itself.

**Source available, not an open-source license for the additions.** MCFKLXP2 reserves all rights in the original contributions to these components. See [terms](./LICENSE) and the [upstream MIT notice](./notices/ISeeYou-MIT.txt).

## Record your first replay

1. Use Java 21 and a [Leaves](https://github.com/LeavesMC/Leaves) server with the Photographer API. The plugin checks protocols 767–774 (1.21–1.21.11). The build and playback test baseline is **1.21.8**; test other combinations on a staging server first.
2. Back up existing recordings and configuration. Remove old ISeeYou and separate ICUInventory JARs. Install only `ISeeYou-2.3.0.jar` in `plugins/`. The integrated plugin does not require CommandAPI.
3. Review [icu.conf](./inventory/src/main/resources/icu.conf) and [settings.yml](./inventory/src/main/resources/settings.yml) under `plugins/ISeeYou/`. **By default everyone is recorded, including inventory and command activity.** Inform players, restrict access and choose a retention period. Command argument masking is not a guarantee of anonymity.
4. Join with a test player, move items, disconnect and wait for the file under `replay/player/${name}@${uuid}/`. With `format: replay` (default), put the `.mcpr` in the client’s `replay_recordings/` folder.

## Flashback output

Put the matching converter beside the active `settings.yml`. On Linux choose the build matching `uname -m`, name it `ReplayBridge` and run `chmod 755 ./ReplayBridge`. On Windows use `ReplayBridge.exe`. Use a regular file, not a symlink.

```yaml
format: flashback
converter: ReplayBridge  # Windows: ReplayBridge.exe
```

Run `/icu reload`. Recordings still in progress use the selected format when they finish. A failed conversion keeps the `.mcpr`; a verified successful conversion can remove it. Back up important recordings. Renaming the extension does not convert the file.

## View a recording

Install Fabric Loader, Fabric API, the matching ICUViewer JAR and a compatible player. Use separate instances for ReplayMod and Flashback. Open the recording and seek to the event before running these local commands:

| Command | In playback |
| --- | --- |
| `/icuinv [player]` | Inventory, equipment, ender chest and current menu. |
| `/etcinv [player] [page]` | Recorded EternalChest pages, numbered from 1. |
| `/iculog` | Recent commands and item changes. Click an item entry for details. |
| `/icuhelp` | Show the guide again. |

Left-click a shulker box to open it, right-click an item for its recorded data, or press Esc in the grid to close the stack of windows. Reopen the view after seeking. The outer item is the root: **three levels inside it** are retained. Level four and `custom_data` are omitted. Unrecorded pages and data missing from older files cannot be reconstructed.

## Recording modes

| Mode | Default | Where to look |
| --- | --- | --- |
| Follow on join | On, subject to the player filter | `replay/player/` |
| Instant replay | Off; when enabled, save a recent segment on demand | `replay/instant/` |
| Anti-cheat alerts | Off; enable each installed integration separately | `replay/suspicious/` |

The [configuration defaults](./inventory/src/main/resources/icu.conf) also cover automatic cleanup and pausing at high speed. Both are off by default. The available alert integrations are Themis, Matrix, Vulcan, Negativity, Grim, LightAntiCheat and Spartan. Test the integration with your installed version before using it for moderation.

## Commands and permissions

| Command | Permission | Action |
| --- | --- | --- |
| `/icu reload` | `icu.reload` | Validate and reload both files. Invalid changes leave the previous settings in effect. |
| `/instantreplay` | `icu.instantreplay` | Save your recent segment if instant replay is enabled. |
| `/instantreplay <player>` | `icu.instantreplay` + `icu.instantreplay.player` | Save a player’s segment. The console must specify a player. |
| `/photographer create <name> [x y z] [world]` | `icu.photographer.create` | Place a camera. The console must specify coordinates. |
| `/photographer list` | `icu.photographer.list` | List cameras. |
| `/photographer remove <name>` | `icu.photographer.remove` | Remove a camera. |
| `/icutrack start <player> <camera>`, `/icutrack stop <camera>`, `/icutrack reload` | `icuinventory.console` | Server console only: start/stop tracking or reload configuration. |

Camera names must be 4–16 characters long and contain only letters, digits or underscores.

## Build from source

Follow the component instructions: [server](./inventory/README.md) · [converter](./ReplayBridge/README.md) · [viewer](./ICUViewer/README.md). Supply your own server and game dependencies.

The root `build.ps1` defaults to the **2.3.0** project in `inventory/`. The original Kotlin project in `src/`, root `shadowJar` task and [existing workflow](./.github/workflows/dev-build.yml) build **upstream 2.1.0**, not the integrated suite.

## Copyright and permissions

- **Upstream:** [MC-XiaoHei’s original ISeeYou](https://github.com/MC-XiaoHei/ISeeYou) remains under the [MIT license](./notices/ISeeYou-MIT.txt). Third-party components keep their own licenses.
- **Original material by MCFKLXP2:** [All rights reserved](./LICENSE). Unless otherwise permitted, copying, modifying, republishing or distributing that material, including modified builds, requires prior written permission. Please share a [link to this repository](https://github.com/MCFKLXP2/ISeeYou-Replay-FlashBack) instead of a mirror.
- **Public forks:** [GitHub’s terms](https://docs.github.com/en/site-policy/github-terms/github-terms-of-service#5-license-grant-to-other-users) allow users to view and fork public repositories on GitHub. That does not grant a separate license to modify or republish restricted material. Previously granted rights are unchanged.
