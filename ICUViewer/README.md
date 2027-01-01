# ICUViewer 1.3.0 · Fabric

[English guide](../README.md) · [中文使用说明](../ZH-CN-README.md)

Open a recording in ReplayMod or Flashback, then type `/icuhelp`. Install only the matching client JAR. Minecraft 1.21 and 1.21.1 share the 1.21.1 profile.

使用 ReplayMod 或 Flashback 打开录像，输入 `/icuhelp`。只安装对应游戏版本的一个客户端 JAR，1.21 和 1.21.1 共用 1.21.1 版。

## Build / 构建

Windows, PowerShell, JDK 21. Run from the **repository root**. Use your own Fabric Loom intermediary cache and a javac argument file with absolute paths to Fabric Loader, Mixin, Gson, Brigadier, DataFixerUpper and other required game libraries. No game JARs or local classpaths are shipped.

从**仓库根目录**执行。`-ClasspathFile` 是单行 javac 参数文件，格式为 `-cp "D:/deps/a.jar;D:/deps/b.jar"`，用本机实际依赖的绝对路径替换示例。`-LoomRoot` 指向以下缓存布局的根目录：

```text
1.21.N-*/minecraft-merged-intermediary-1.21.N-*.jar
```

```powershell
./ICUViewer/build.ps1 -JavaHome D:/jdk-21 -ClasspathFile D:/deps/cp.txt -LoomRoot D:/loom/minecraft-merged-intermediary -Profiles 8
```

`-Profiles 8` builds only 1.21.8. Omit it to build all eleven profiles if all corresponding game libraries are present.

省略 `-Profiles 8` 可构建全部 11 个版本，需备齐各版本依赖。产物位于 `ICUViewer/build/ICUViewer-1.3.0-mc1.21.N.jar`。

Copyright © 2027 MCFKLXP2. **All rights reserved** for original contributions. See [LICENSE](../LICENSE) for scope, exceptions and third-party rights.
