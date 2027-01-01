# ReplayBridge 1.2.0 · MCPR → Flashback

[English guide](../README.md) · [中文使用说明](../ZH-CN-README.md)

Windows x64 GUI and CLI; static Linux CLI for x86_64 and aarch64. Conversion keeps the recorded ICU inventory track when present. Conversion cannot recover items that were never recorded. Use a matching version of Flashback.

Windows 支持图形界面和命令行；Linux 提供静态命令行版。转换保留已有的 ICU 库存轨，无法补回未录制的数据。使用与录像对应的 Flashback 版本。

## Windows

Run from this directory with PowerShell, MSVC x64 (C++20), Windows SDK, and Python 3.10+ for the optional profile test. The script uses `VSINSTALLDIR` or `vswhere`.

请在本目录执行。`-Test` 检查物品和区块处理，第二行使用合成数据测试 1.21 至 1.21.11 的协议封装，不是游戏实播。

```powershell
./build.ps1 -Test
python -B tests/profiles.py
./dist/v2.3.0/ReplayBridge.exe --convert input.mcpr output.zip
```

## Linux

From this directory, use Python 3.10+ and Zig **0.14.1** on PATH (or set `ZIG` to the executable). The output folder is named after the suite, not the converter.

在本目录交叉构建。`dist/v2.3.0/linux/` 下的两个文件分别对应 x86_64 和 aarch64。部署时按 `uname -m` 选一个，复制到服务端配置目录并命名为 `ReplayBridge`。

```sh
python3 linux/build.py
# On the target host, next to settings.yml:
chmod 755 ./ReplayBridge
./ReplayBridge --version
./ReplayBridge --convert input.mcpr output.zip
```

## Rights / 版权

Copyright © 2027 MCFKLXP2. **All rights reserved** for original contributions. See [LICENSE](../LICENSE) for scope, exceptions and third-party rights.

[Third-party notices](NOTICE.txt) · [zlib / MiniZip](vendor/zlib/LICENSE) · [nlohmann/json](vendor/json/LICENSE.MIT) · [Linux toolchain notices](linux/licenses/)
