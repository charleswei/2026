# devdrv

用 C++ 读取 Windows 设备管理器。驱动程序已经装好的设备显示为已安装；没有安装驱动的设备，会到 Windows 更新里查找官方驱动，并给出芯片厂商或整机厂商的官网入口，建议安装。

程序不会打开第三方驱动站，也不会替你从网页下载安装包。只有你确认之后，才会通过 Windows 更新安装它已经匹配到的驱动。

## 它怎么判断

读取当前已连接的设备（设备管理器默认看到的那些），用问题代码和安装状态区分：

| 情况 | 显示 |
| --- | --- |
| 问题代码 28，或安装状态为失败 | 未安装驱动程序，并给出安装建议 |
| 问题代码 18（系统要求重新安装驱动） | 未安装驱动程序，并给出安装建议 |
| 没有驱动注册项，且问题代码为 1，或设备落在“其他设备” | 未安装驱动程序，并给出安装建议 |
| 问题代码 0，设备工作正常 | 已安装 |
| 驱动已登记，但设备被禁用、驱动加载失败等 | 已安装，并说明那个问题代码 |

缺驱动时，建议按这个顺序给出：

1. Windows 更新里硬件 ID 对得上的驱动。这是唯一可以让本程序直接安装的来源。
2. 芯片厂商官网，例如 Intel、NVIDIA、AMD、Realtek。按 PCI 的 `VEN_` / `DEV_` 或 USB 的 `VID_` / `PID_` 识别。
3. 硬件 ID 里的 `SUBSYS_` 若指向另一家整机或板卡厂商，再给出那家的官网。
4. 都认不出时，提示把硬件 ID 交给电脑制造商的官方支持页面，不要安装来路不明的驱动。

## 编译

需要 Windows 10 SDK。在项目目录 `devdrv` 中：

```bat
cmake -S . -B build -A x64
cmake --build build --config Release
```

也可以直接运行 `build.bat`。生成的程序是 `build\Release\devdrv.exe`。

用 MinGW-w64 时，打开开始菜单里的 **MSYS2 MINGW64**。提示符里应出现 `MINGW64`，不要用 MSYS2 MSYS。先安装编译器：

```sh
pacman -S --needed mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja
```

`which g++` 应显示 `/mingw64/bin/g++`。然后在 `devdrv` 目录里：

```sh
rm -rf build
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

生成的程序是 `build/devdrv.exe`。它已经把 C++ 运行库静态链接进程序，双击即可运行，不需要旁边再放 `libstdc++-6.dll`。若 `build` 里已经用过别的生成器，先执行 `rm -rf build` 再配置。

## 运行

双击 `devdrv.exe` 会打开驱动安装窗口：上面是电脑型号和系统版本，下面是驱动列表。已经装好的显示“已安装”，缺驱动或有官方更新的显示蓝色按钮。勾选后可以安装 Windows 更新里的驱动，或打开厂商官网。

```bat
devdrv
devdrv --demo
devdrv --console
devdrv --console --missing-only
devdrv --no-online
devdrv --install
```

`--demo` 打开同样布局的样例窗口，不读取本机，也不安装。`--console` 在终端里打印文字结果。

`--install` 留在终端里，需要管理员权限。它会先列出 Windows 更新匹配到的驱动，输入 `y` 才安装。加上 `--yes` 会安装全部匹配项，不再逐条询问。厂商官网的驱动仍要你自己下载。

退出码：`0` 表示没有缺驱动（或 Windows 更新安装已成功），`1` 表示扫描或安装失败，`2` 表示扫描完成但还有设备没有驱动。

## 不在 Windows 上时

设备管理器只有 Windows 才有。在其他系统上运行会打印同一套样例，用来看报告长什么样。判定、硬件 ID 匹配和报告可以用下面的命令检查，不需要 Windows：

```sh
make test
make demo
```

## 限制

- 只看当前连接着的设备，不包含设备管理器里“显示隐藏的设备”才会出现的项。
- Windows 更新搜索可能要几分钟，并且这台电脑的 Windows Update 服务要开着。
- 自动安装只提交 Windows 更新返回的驱动包。官网链接需要人工下载，避免装到来源不对的安装程序。
- 厂商表覆盖常见芯片和整机厂商，认不出的硬件 ID 会明确说没有匹配，而不是猜一个下载地址。
