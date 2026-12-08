# meminfo

Windows 内存信息工具。双击 `dist/meminfo-gui.exe` 打开窗口，不带控制台。

顶部是内存概览，中间列出每个 SMBIOS 内存插槽。空槽的品牌、容量、类型、速率、外形、部件号和序列号显示「未安装」。选中一行后，下方显示该插槽的详细信息。菜单「文件 / 帮助」和窗口按钮都提供「导出」「关于」。

导出在程序所在目录写入 `meminfo-年月日-时分秒.txt`。关于窗口显示作者 charles wei with AI 和日期 2026-12-08。

程序只使用 C++ 标准库和 Windows 系统接口。内存插槽来自 `GetSystemFirmwareTable` 的 SMBIOS Type 16/17，用量来自 `GlobalMemoryStatusEx`。

在已安装 MinGW-w64 的环境中重新编译：

```
make
make test
```

Windows 启动：

```
dist\meminfo-gui.exe
```
