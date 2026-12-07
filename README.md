# 2026

## 纸间

本地 PDF 阅读器，用 C++、GTK 3 和 Poppler 写成，在 `pdf-reader`。

打开后可以上下翻页，并把页面缩放到 50%、75%、100%、150%、200%。文件只在这台电脑上解析。

依赖：`g++`、`cmake`、`pkg-config`、`libgtk-3-dev`、`libpoppler-glib-dev`。

```bash
cd pdf-reader
cmake -S . -B build -DCMAKE_CXX_COMPILER=g++
cmake --build build
./build/zhijian
```

也可以直接打开一个文件，或先看示例：

```bash
./build/zhijian ~/文档/某份.pdf
./build/zhijian --sample
```
