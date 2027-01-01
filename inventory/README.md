# ISeeYou 2.3.0 · Server / 服务端

[English guide](../README.md) · [中文使用说明](../ZH-CN-README.md) · [Default configuration](src/main/resources/)

The integrated Java plugin replaces the original server JAR and the separate ICUInventory add-on. Do not load them together. The upstream Kotlin project at the repository root builds 2.1.0, not this plugin.

整合版使用 Java 21，需要支持 Photographer API 的 Leaves 服务端。不要和旧版 ISeeYou、独立的 ICUInventory 同时加载。

## Build / 构建

Use JDK 21 and a locally initialized Leaves 1.21.8 server with `versions/1.21.8/leaves-1.21.8.jar` and `libraries/`. Run from the **repository root**. Gradle 9.4.1 was used for verification. The server files are not included.

使用 JDK 21，并准备已初始化的 Leaves 1.21.8 服务端目录（包含上述版本文件与依赖库）。在**仓库根目录**执行，替换示例路径。

```powershell
./build.ps1 -JavaHome D:/jdk-21 -LeavesHome D:/leaves -GradlePath D:/gradle-9.4.1/bin/gradle.bat
```

```sh
# Linux, Gradle 9.4.1 on PATH, JAVA_HOME set to JDK 21
gradle -p inventory -PleavesHome=/opt/leaves clean build
```

Output / 产物：`inventory/build/libs/ISeeYou-2.3.0.jar`.

## Rights / 版权

Copyright © 2027 MCFKLXP2. **All rights reserved** for original contributions. See [LICENSE](../LICENSE) for scope, exceptions and third-party rights.

[Upstream ISeeYou (MIT)](../notices/ISeeYou-MIT.txt) · [Lightbend Config (Apache-2.0)](src/main/resources/META-INF/LICENSE-config.txt)
