# Livehime Wine capture

让哔哩哔哩直播姬（Livehime）在 Linux/Wine 下使用 PipeWire 捕获桌面，
同时保留它的预览和直播编码链路。

这个仓库只包含自己的 helper、DXVK 补丁和构建/安装描述，不携带 Wine、DXVK
或其他上游项目的完整源码。DXVK 源码由 nixpkgs 提供，仓库只应用
`patches/dxvk/` 下的补丁。

## 原理

```text
PipeWire portal
      |
      v
livehime-capture (host helper)          Wine / Livehime
      |                                      |
      +-- /dev/shm/livehime-capture.bin <--- DXVK dxgi.dll
                (BGRA frame + seq)            |
                                              v
                                  IDXGIOutputDuplication
                                  (OBS / Livehime capture)
```

1. helper 从 PipeWire 取一帧 BGRA 画面，写入共享内存；
2. 打过补丁的 DXVK `dxgi.dll` 在 `IDXGIOutput::DuplicateOutput1` 中直接
   创建 `IDXGIOutputDuplication` 实现；
3. `AcquireNextFrame` 读取共享内存，复制到调用方 D3D11 设备的纹理，
   交给 Livehime 的 OBS 采集链路；
4. 不再需要 Wine 侧 duplication 补丁或额外的 DLL shim。

## 依赖

- Linux + PipeWire
- Wine 11（stock wine-wow64 即可，不需要自编译 Wine）
- DXVK 3.1.1（通过本仓库补丁构建）
- Nix（推荐）或手动安装的 mingw-w64 / meson / ninja

## 构建

使用 flake：

```bash
nix build .#livehime-capture --out-link result-capture
nix build .#dxvk-livehime --out-link result-dxvk
```

不使用 flake：

```bash
nix build -f default.nix livehime-capture --out-link result-capture
nix build -f default.nix dxvk-livehime --out-link result-dxvk
```

两个结果分别在 `result-capture/bin/livehime-capture` 和
`result-dxvk/bin/dxgi.dll`。

## 安装

```bash
./scripts/install.sh result-dxvk result-capture
```

脚本会把 helper 安装到 `~/.local/bin`，把 DXVK 的 DLL 安装到当前
`WINEPREFIX`，并清理旧方案遗留的 shim。安装前建议备份已有的 `dxgi.dll`。

## 运行

先启动 helper（保持运行）：

```bash
livehime-capture
```

再启动 Livehime。捕获分辨率变化时重启 helper 和 Livehime。

默认输出 raw BGRA。`LIVEHIME_CAPTURE_SRGB=1` 可让 helper 预编码 sRGB，
但直播链路通常应保持默认的 raw 模式，否则可能出现发白。

## 预览 gamma

`0002-obs-preview-gamma.patch` 只对 `livehime.exe` 的 1452x886 swapchain
应用 sRGB gamma，用于补偿 DXVK 下缺失的最终编码。直播和采集纹理不受影响。

如果窗口尺寸改变，需要同步修改补丁中的条件；否则预览可能偏暗或偏亮。

## 目录

- `src/capture/`：PipeWire helper
- `src/runtime/`：Livehime 预览窗口处理脚本
- `patches/dxvk/`：DXVK 直连 duplication 与预览 gamma 补丁
- `nix/`、`default.nix`、`flake.nix`：构建描述
- `tests/`：DXGI/捕获测试程序
- `docs/architecture.md`：共享内存协议和实现细节

## 已知限制

- 当前按单显示器、单 helper 设计；多显示器需要额外路由。
- `GetFramePointerShape` / `MapDesktopSurface` 未实现，返回空或 unsupported。
- 预览 gamma 条件是 Livehime 当前窗口尺寸的临时兼容处理。
- helper 退出后，DXVK 的 duplication 会返回 `DXGI_ERROR_WAIT_TIMEOUT`。

## 许可证

本仓库自有代码使用 MIT。补丁作用于 DXVK（zlib），分发时请同时遵守 DXVK
的许可证。
