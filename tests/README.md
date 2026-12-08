# DXGI 测试程序

这些程序用于在没有 Livehime 的情况下验证 DXVK 的 duplication 路径。

## 构建

使用 Makefile（需要 mingw-w64）：

```bash
make tests
```

输出在 `build/tests/*.exe`。使用 Nix 时不需要本机安装 mingw：

```bash
nix build -f default.nix livehime-tests --out-link result-tests
```

输出在 `result-tests/bin/*.exe`。手动编译单个程序：

```bash
x86_64-w64-mingw32-gcc -O2 -o dxgi-obs-test.exe dxgi-obs-test.c \
  -ld3d11 -ldxgi -ldxguid -lole32 -luuid
```

## 运行

运行前先启动 helper：

```bash
livehime-capture &
WINEPREFIX=$HOME/.wine wine ./dxgi-obs-test.exe
```

`dxgi-obs-test` 会打印 duplication 尺寸和成功帧数；如果 helper 未运行，
会全部是 `DXGI_ERROR_WAIT_TIMEOUT`。改变屏幕分辨率后重跑，尺寸应随之更新，
不再出现持续的 `DXGI_ERROR_WAIT_TIMEOUT`。
