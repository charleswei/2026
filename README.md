# 2026

## 纸间

本地 PDF 阅读器，整个程序在 `pdf-reader/zhijian.cpp` 这一个文件里。

打开后可以上下翻页，并把页面缩放到 50%、75%、100%、150% 和 200%。菜单里有「文件 / 打开、关闭」和「关于」。文件只在这台电脑上解析，不需要 GTK、Poppler、CMake 或其他第三方库。

Windows（在 MINGW64 窗口里）：

```bash
cd pdf-reader
g++ -std=c++17 -O2 -finput-charset=UTF-8 -fexec-charset=UTF-8 zhijian.cpp -o zhijian.exe -mwindows -static -static-libgcc -static-libstdc++ -luser32 -lgdi32 -lcomdlg32 -lshell32
./zhijian.exe
```

`-static` 会把 `libgcc_s_seh-1.dll` 和 `libstdc++-6.dll` 打进 exe，拷到别的目录也能运行。页面里的汉字按 PDF 内嵌字体绘制；这份 PDF 没有内嵌汉字时，Windows 会用系统里的微软雅黑。

Linux：

```bash
cd pdf-reader
g++ -std=c++17 -O2 zhijian.cpp -o zhijian -lX11
./zhijian
```

也可以直接打开一个文件，或先看内置的四页示例：

```bash
./zhijian.exe 某份.pdf
./zhijian.exe --sample
```
