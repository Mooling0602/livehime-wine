# Livehime Wine capture

让哔哩哔哩直播姬（Livehime）在 Linux/Wine 下使用 PipeWire 捕获桌面，同时保留它的预览和直播编码链路。

这个仓库只包含自己的 helper、DXVK 补丁和构建/安装描述，不携带 Wine、DXVK 或其他上游项目的完整源码。DXVK 源码由 nixpkgs 或构建脚本从上游固定 tag 临时提供，仓库只应用 `patches/dxvk/` 下的补丁。

没有 Nix 的 Arch、Debian/Ubuntu、Fedora 等发行版请直接看 [非 NixOS 使用指南](docs/non-nixos.md)。Nix 仍然可用，两条路径输出相同的目录布局。

## 原理

```mermaid
flowchart LR
  subgraph Host["Linux host"]
    PW["PipeWire portal"] --> HC["livehime-capture"]
    HC --> SHM[("/dev/shm/livehime-capture.bin<br/>BGRA frame + sequence")]
  end

  subgraph Wine["Wine / Livehime"]
    DXGI["DXVK dxgi.dll"] --> DUP["IDXGIOutputDuplication"]
    DUP --> CAP["OBS / Livehime capture"]
  end

  SHM -->|mmap| DXGI
```

1. helper 从 PipeWire 取一帧 BGRA 画面，写入共享内存；
2. 打过补丁的 DXVK `dxgi.dll` 在 `IDXGIOutput::DuplicateOutput1` 中直接创建 `IDXGIOutputDuplication` 实现；
3. `AcquireNextFrame` 读取共享内存，复制到调用方 D3D11 设备的纹理，交给 Livehime 的 OBS 采集链路；
4. 不再需要 Wine 侧 duplication 补丁或额外的 DLL shim。

## 依赖

- Linux + PipeWire
- Wine 10 或更新（Wine 11 已验证；stock wine-wow64 即可，不需要自编译 Wine）
- DXVK 3.1.1（通过本仓库补丁构建）
- 64 位 Livehime
- Nix（可选）或发行版提供的 mingw-w64 / meson / ninja / glslang

## 构建

不使用 Nix：

```bash
make -j"$(nproc)"
./scripts/build-dxvk.sh
```

结果分别在 `build/capture/bin/livehime-capture` 和 `build/dxvk/bin/`。依赖和发行版命令见 [docs/non-nixos.md](docs/non-nixos.md)。

DXGI 测试程序用 `make tests` 构建（需要 mingw-w64），输出在 `build/tests/*.exe`；Nix 下用 `nix build -f default.nix livehime-tests` 交叉编译，不需要本机 mingw。

使用 flake：

```bash
nix build .#livehime-capture --out-link result-capture
nix build .#dxvk-livehime --out-link result-dxvk
```

不使用 flake：

```bash
nix build -f default.nix livehime-capture --out-link result-capture
nix build -f default.nix dxvk-livehime --out-link result-dxvk
nix build -f default.nix livehime-tests --out-link result-tests
```

`result-capture/bin/` 下有 `livehime-capture`、`livehime-launch` 和 `livehime-helper`；`result-dxvk/bin/dxgi.dll` 是 DXVK 输出。

## 安装

```bash
# 非 NixOS
./scripts/install.sh build/dxvk build/capture

# Nix
./scripts/install.sh result-dxvk result-capture
```

脚本会把 helper 安装到 `~/.local/bin`（可用 `LIVEHIME_BIN_DIR` 覆盖），把 DXVK 的 DLL 安装到当前 `WINEPREFIX`，并清理旧方案遗留的 shim。安装前会把原有 DLL 备份到 `system32/.livehime-backup`。恢复请用 `scripts/uninstall.sh`，见非 NixOS 指南。

脚本还会安装 `livehime-launch` 和 `livehime-helper`，并根据 Wine 生成的 Livehime 入口新建一个独立的「哔哩哔哩直播姬（PipeWire 显示器捕获）」入口，`Exec` 前加 `livehime-launch`。原「哔哩哔哩直播姬」入口保持不变；两个入口按名称区分，卸载只移除新建的入口。若当时还没有 Wine 桌面入口，脚本会提示，启动一次 Livehime 后再运行安装即可。

安装器和卸载器都可以重复执行：重复安装不会重复备份或生成入口，重复卸载只删除已经存在的文件；原 Wine 入口始终不被改写。

## 运行

从应用菜单打开「哔哩哔哩直播姬（PipeWire 显示器捕获）」。`livehime-launch` 会先启动 helper，再执行原来的 Wine 命令；helper 已在运行时不会重复启动。helper 的日志在 `~/.local/state/livehime-capture/helper.log`，portal 选择屏幕的对话框会由 helper 弹出。捕获分辨率变化时 helper 会随 PipeWire 的格式更新尺寸，DXVK 侧按新尺寸重建纹理，不需要重启。下次启动会用保存的 restore token 恢复上次共享的屏幕。

helper 启动后一直在后台运行，Livehime 关闭或重启都不会结束它：portal 会话、PipeWire 流和共享内存都保留着，重新打开直播姬不再弹一次屏幕共享对话框。要结束 helper，用 `livehime-helper stop`。

设置 `LIVEHIME_CAPTURE_BIN` 可以覆盖 helper 路径，`LIVEHIME_CAPTURE_LOG` 可以覆盖日志路径。helper 始终输出 raw BGRA，颜色编码由预览侧的 gamma 补丁负责。

### 控制命令

`livehime-helper` 管理 helper 和各层进程，安装后就在 `~/.local/bin` 里，可以从任何 shell 调用；如果 shell 的 `PATH` 还没包含这个目录（NixOS 上的 fish 常见），先加一下（fish 用 `fish_add_path ~/.local/bin`，bash/zsh 把 `export PATH="$HOME/.local/bin:$PATH"` 写进 rc 文件），`scripts/install.sh` 安装时也会提示：

```bash
livehime-helper status              # helper、Livehime 进程、satellite、缓存占用
livehime-helper start | stop | restart
livehime-helper log -n 100          # 查看 helper 日志，-f 持续跟随
livehime-helper processes           # 列出 livehime.exe 与 CEF 进程及其 DISPLAY
livehime-helper stop-app            # 关闭 Livehime（TERM），--force 追加 KILL
livehime-helper clear-cache         # 清除 CEF 缓存；--dry-run 只列出，--stop-app 先关应用
```

### 黑窗与缓存

直播姬的主窗口偶尔会整片发黑，只剩黑底和一条分隔线：CEF 的缓存坏掉以后界面贴图全部丢失，DXVK 侧的 HUD 还照常显示，看起来像是渲染管线出了问题。此时先关掉 Livehime，再执行：

```bash
livehime-helper clear-cache
```

命令会删除 `Browser Cache */` 下的 `GPUCache`、`Cache`、`Code Cache`、`ShaderCache`、`GrShaderCache`，登录状态、场景和设置都不受影响。清完仍然发黑就关掉直播姬再打开一次。缓存出问题通常来自进程被强杀时正在写缓存，所以尽量用 `livehime-helper stop-app` 关闭，而不是直接 `kill -9`。

### 预览黑屏

界面和场景列表都正常、只有预览画布整片发黑时，先看 `显示器` 源的捕获方式：它被设成了「自动」的话，Livehime 在这套 Wine 上会把「自动」解析成 Windows Graphics Capture（WGC）。Wine 没有实现 WGC，OBS 一帧都拿不到，预览只剩画布底色；应用日志里能看到 `[duplicator-monitor-capture: '显示器']` 的 `method: WGC`，紧跟 `winrt_capture_cursor_toggle_supported (0x80004001): 尚未实现`。

本项目的链路只走 DXGI 桌面复制：helper 把 PipeWire 帧写进共享内存，DXVK 的 `dxgi.dll` 实现 `IDXGIOutputDuplication` 提供帧，只有捕获方式为「DXGI 桌面复制」时 OBS 才会调用 `DuplicateOutput`。在 `显示器` 源属性里把捕获方式改成「DXGI 桌面复制」即可；应用关闭后，场景文件里 `monitor_capture` 源的 `"method"` 是 `0` 表示自动、`1` 表示 DXGI、`2` 表示 WGC，也可以直接改成 `1`。新建显示器源或把方式改回「自动」会再次黑屏。

### 预览上的黑块

预览画布的位置会浮着一块和画布同尺寸的黑矩形，它跟着窗口移动，始终压在最前面，切换工作区也不会消失；把窗口拖进合成器的 overview 反而能看到预览。原因是 Livehime 把预览画布做成了 `WS_EX_LAYERED` 子窗口（类名 `ViewsNativeControlContainer`），Wine 会给这种子窗口单独开一个 override-redirect 的 X 顶层，并把它标成主窗口的 transient；应用只往父窗口画预览，那块顶层一直空着，于是以纯黑的样子正好盖住预览。它不受窗口管理器管理，合成器没法把它压到下面，每次重建画布还会多开一个，重启后越积越多。

`livehime-launch` 会在启动 Livehime 的同时拉起 `livehime-overlay-hide`：它连上 Wine 实际使用的 X display，把「override-redirect + `WM_CLASS` 为 `livehime.exe` + 设了 `WM_TRANSIENT_FOR` + 恰好有一个同尺寸非 override-redirect 子窗」的顶层 unmap 掉，Livehime 退出后自己结束。弹出菜单和提示框没有那样的子窗，不会被误伤。日志追加到 helper 日志，能看到 `livehime-overlay-hide: hid overlay 0x... WxH`。`LIVEHIME_HIDE_OVERLAYS=0` 关闭这一步，`LIVEHIME_OVERLAY_HIDE_BIN` 指定二进制路径。

### 平铺式合成器

wlroots 系的平铺合成器（sway、Hyprland 等）自带的 Xwayland 会裁掉 Wine 的 offscreen swapchain 呈现，Livehime 主窗口整片发黑，CEF 界面一帧都不出。launcher 在这种环境下会单独启动一台 `xwayland-satellite`，用它分配到的 display 运行 Wine；display 号和 pid 记录在 `$XDG_RUNTIME_DIR/livehime-wine/satellite`，下次启动复用同一台服务器，不占用固定编号。Umbriel 是例外：它自己的 Xwayland 能正常呈现 Livehime，并排启动的 satellite 反而一帧画面都交不出来，所以 launcher 在 Umbriel 下直接用会话显示。

双显卡机器上 DXVK 选中哪块 GPU 同样决定画面：落在 Intel 核显上时 present 只出黑帧，Livehime 表现为整片黑或整片白，测试程序读回的像素是正确的绿色、屏幕上却是黑的；把 `DXVK_FILTER_DEVICE_NAME` 设成 `NVIDIA` 后正常。launcher 目前不自动选择，遇到这种情况在启动环境里设置该变量即可。

satellite 会把 Wine 的每个子表面提升成独立 Wayland 顶层，Livehime 退出后这些顶层不会跟着消失，下次启动时就会以无标题黑窗的形式盖在预览画布上。launcher 在启动新实例之前连上 Umbriel 的 IPC（端点取自 `WAYLAND_DISPLAY` 或 `UMBRIEL_SOCKET`，两者都没有时退回 `$XDG_RUNTIME_DIR/umbriel-wayland-0.sock`），把上一次遗留的无标题顶层关掉，过程写入 `$XDG_RUNTIME_DIR/livehime-wine/stray-windows.log`；新实例自己的窗口不会被动到，否则会直接把应用关掉。桌面入口可以安全地重复点击：launcher 发现 Livehime 已经在运行，就清理遗留顶层并把主窗口提到前面，不再开第二个实例；如果进程在但没有窗口，会先等它加载，等不到就把它停掉再重新启动。`LIVEHIME_REUSE_RUNNING=0` 关闭复用行为。

已经有正常呈现的桌面不需要这一步：KDE Plasma 与 GNOME 自带的 Xwayland 正常，niri 从 25.08 起默认就用 `xwayland-satellite`（launcher 看到 `NIRI_SOCKET` 且已经导出 `DISPLAY` 时直接跳过），Umbriel 则直接用会话显示，这些情况下 launcher 不做任何改动。`LIVEHIME_SATELLITE=on|off` 可以强制开关，`LIVEHIME_SATELLITE_BIN` 指定 satellite 二进制，`LIVEHIME_SATELLITE_WINDOWS=off` 跳过多余顶层的清理。

## 预览 gamma

`0002-obs-preview-gamma.patch` 只对 `livehime.exe` 的 scRGB （`R16G16B16A16_FLOAT`）预览画布 swapchain 应用 sRGB gamma，用于补偿 DXVK 下缺失的最终编码。CEF 界面用的 8-bit UNORM swapchain 保持不动，否则整个界面会被提亮发白；直播和采集纹理同样不受影响。

条件按 swapchain 格式而不是窗口尺寸判断，所以 Livehime 改变窗口大小或切换布局后依然生效。`DXVK_LIVEHIME_GAMMA=0` 关闭补偿，`=all` 会强制应用到所有 swapchain（仅用于排查）。

重新构建 DXVK 之后要先把产物装进 Wine 前缀（`scripts/install.sh`，或手动把 `bin/dxgi.dll`、`d3d11.dll`、`d3d10core.dll`、`d3d9.dll` 覆盖到 `drive_c/windows/system32`），再重启 Livehime 才会加载新的 `dxgi.dll`，否则前缀里还是旧产物，调试很容易一直被这个坑住。生效时启动日志会打印 `Livehime gamma: <宽>x<高> format 10 hwnd ... hr 0`：`format 10` 是 `R16G16B16A16_FLOAT` 预览画布，`hr 0` 表示 `SetGammaControl` 成功；没有这行说明补丁没跑到。

## 目录

- `src/capture/`：PipeWire helper
- `src/runtime/`：自动拉起 helper 的 launcher、隐藏预览遮罩的 `livehime-overlay-hide`，以及 `livehime-helper` 控制命令
- `patches/dxvk/`：DXVK 直连 duplication 与预览 gamma 补丁
- `nix/`、`default.nix`、`flake.nix`：构建描述
- `Makefile`、`scripts/build-dxvk.sh`：非 NixOS 构建入口
- `scripts/install.sh`、`scripts/uninstall.sh`：安装与恢复
- `tests/`：DXGI/捕获测试程序
- `docs/architecture.md`：共享内存协议和实现细节
- `docs/non-nixos.md`：非 NixOS 发行版使用指南

## 已知限制

- 当前按单显示器、单 helper 设计；多显示器需要额外路由。
- `GetFramePointerShape` / `MapDesktopSurface` 未实现，返回空或 unsupported。
- 预览 gamma 只覆盖 `livehime.exe` 的 scRGB 预览画布；若 Livehime 改用其他格式呈现预览，需要同步补丁里的格式判断。
- helper 退出后，DXVK 的 duplication 会返回 `DXGI_ERROR_WAIT_TIMEOUT`。
- 非 NixOS 构建脚本只生成 64 位 DXVK，不支持 32 位 Livehime。
- satellite 遗留的无标题顶层只在下次启动时清理；`livehime-overlay-hide` 只处理应用运行期间出现的遮罩。

## 许可证

本仓库自有代码使用 MIT。补丁作用于 DXVK（zlib），分发时请同时遵守 DXVK 的许可证。
