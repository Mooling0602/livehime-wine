# DXGI 测试程序

这些程序用于在没有 Livehime 的情况下验证 DXVK 的 duplication 路径。

编译示例（需要 mingw-w64）：

```bash
x86_64-w64-mingw32-gcc -O2 -o dxgi-obs-test.exe dxgi-obs-test.c \
  -ld3d11 -ldxgi -lole32 -luuid
```

运行前先启动 helper：

```bash
livehime-capture &
WINEPREFIX=$HOME/.wine wine ./dxgi-obs-test.exe
```

`dxgi-obs-test` 会打印 duplication 尺寸和成功帧数；如果 helper 未运行，
会全部是 `DXGI_ERROR_WAIT_TIMEOUT`。
