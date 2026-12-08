# 2026

## 纸间

本地 PDF 阅读器，整个程序在 `pdf-reader/zhijian.cpp` 这一个文件里。

打开后可以上下翻页，并把页面缩放到 50%、75%、100%、150% 和 200%。菜单里有「文件 / 打开、关闭」和「关于」。文件只在这台电脑上解析，不需要 GTK、Poppler、CMake 或其他第三方库。

Windows（在 MINGW64 窗口里）：

```bash
cd pdf-reader
g++ -std=c++17 -O2 zhijian.cpp -o zhijian.exe -mwindows -luser32 -lgdi32 -lcomdlg32 -lshell32
./zhijian.exe
```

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
