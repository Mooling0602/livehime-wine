# 非 NixOS Linux 使用指南

本文面向没有 Nix 的 Arch、Debian/Ubuntu、Fedora 等发行版。仓库仍然只维护 helper、DXVK 补丁和构建脚本；DXVK 上游源码在构建时拉取，不进入仓库。

构建结果与 Nix 保持相同布局：

```text
build/capture/bin/livehime-capture
build/capture/bin/livehime-launch
build/capture/bin/livehime-helper
build/dxvk/bin/dxgi.dll
build/dxvk/bin/d3d11.dll
build/dxvk/bin/d3d10core.dll
build/dxvk/bin/d3d9.dll
build/dxvk/bin/d3d8.dll
```

当前流程只构建 **64 位** DXVK，面向 64 位 Livehime；32 位 prefix 不在支持范围内。运行时需要 **Wine 10 或更新**（本仓库在 Wine 11 上验证过）和可用的 PipeWire 桌面 portal。

## 1. 安装依赖

按发行版选择一组命令。包名以各发行版当前仓库为准；如果仓库中的 Wine 低于 10，请先安装 WineHQ 或其他提供 Wine 10+ 的软件源。

### Arch Linux

```bash
sudo pacman -S --needed base-devel git pkgconf meson ninja \
  pipewire glib2 mingw-w64-gcc glslang wine \
  xdg-desktop-portal
```

GNOME/KDE/wlroots 还需要对应的 portal 后端，例如 `xdg-desktop-portal-gnome`、`xdg-desktop-portal-kde` 或 `xdg-desktop-portal-wlr`。

### Debian / Ubuntu

```bash
sudo apt install build-essential pkg-config git meson ninja-build \
  libpipewire-0.3-dev libglib2.0-dev mingw-w64 glslang-tools wine \
  xdg-desktop-portal
```

Debian/Ubuntu 的 mingw-w64 有时默认使用 win32 线程模型。DXVK 需要支持线程的交叉编译器；如果构建时报 `std::cv_status` 或 pthread 相关错误，运行：

```bash
sudo update-alternatives --config x86_64-w64-mingw32-gcc
sudo update-alternatives --config x86_64-w64-mingw32-g++
```

选择带 `posix` 的项，然后重新运行构建。

### Fedora

```bash
sudo dnf install gcc gcc-c++ make pkgconf-pkg-config git meson ninja-build \
  pipewire-devel glib2-devel mingw64-gcc mingw64-gcc-c++ glslang wine \
  xdg-desktop-portal
```

其他发行版按对应关系安装：C/C++ 编译器、`pkg-config`、PipeWire 和 GLib 开发头文件、`meson`、`ninja`、x86_64-w64-mingw32 交叉编译器、`glslang`、Git、Wine。

可以先检查工具链：

```bash
pkg-config --modversion gio-2.0 libpipewire-0.3
meson --version
ninja --version
x86_64-w64-mingw32-g++ --version
command -v glslang || command -v glslangValidator
wine --version
```

## 2. 获取仓库

```bash
git clone https://github.com/Mooling0602/livehime-wine.git
cd livehime-wine
```

## 3. 构建 helper

`Makefile` 只使用 pkg-config 查找 `gio-2.0` 和 `libpipewire-0.3`：

```bash
make -j"$(nproc)"
file build/capture/bin/livehime-capture
```

不需要 root。也可以直接安装 helper 和 launcher：

```bash
make install PREFIX="$HOME/.local"
```

上面的路径是 `build/capture/bin/livehime-capture`，与 `install.sh` 期望的布局一致。`make clean` 只删除 helper 的构建目录。

## 4. 构建打过补丁的 DXVK

```bash
./scripts/build-dxvk.sh
```

脚本会：

1. 将 DXVK `v3.1.1` 克隆到 `build/dxvk-src`，并初始化和更新子模块；
2. 校验 release commit 为 `b1a1c99ab52b687cf950d62c88bc2fa316b41663`；
3. 应用 `patches/dxvk/*.patch`；
4. 用 `build-win64.txt`、Meson 和 Ninja 构建到 `build/dxvk`。

首次构建需要访问 GitHub。网络受限时可以替换克隆地址：

```bash
DXVK_GIT_URL=https://your-mirror/dxvk.git ./scripts/build-dxvk.sh
```

如果已经有一份 DXVK 源码，也可以复用，但必须是固定 release commit 的 git checkout；建议使用专用副本，因为脚本不会重置这份外部源码，补丁会直接修改它：

```bash
DXVK_SRC=/path/to/dxvk ./scripts/build-dxvk.sh
```

构建完成后确认：

```bash
ls -l build/dxvk/bin/dxgi.dll
```

可调参数：`JOBS=4` 限制编译并行度；第一个参数可改输出目录。重复运行会重置仓库自己管理的 `build/dxvk-src` 并重新应用补丁，不会影响仓库其他文件。

## 5. 准备 Wine prefix 并安装

下列命令假设使用独立的 `~/.wine-livehime`。如果已有 prefix，把它们替换成实际路径。

```bash
export WINEPREFIX="$HOME/.wine-livehime"
wineboot -u
```

安装 helper 和 DXVK：

```bash
./scripts/install.sh build/dxvk build/capture
```

脚本会：

- 把 helper 安装到 `~/.local/bin/livehime-capture`；
- 把 `livehime-launch` 和 `livehime-helper` 安装到 `~/.local/bin`；
- 把 `dxgi.dll`、`d3d11.dll`、`d3d10core.dll`、`d3d9.dll` 复制到 prefix 的 `system32`；
- 首次安装时把原有 DLL 备份到 `system32/.livehime-backup`；
- 清理旧方案的 `lhd.dll`；
- 通过 `wine reg add` 设置 native DLL override；
- 根据 Wine 生成的 Livehime 桌面入口新建一个独立的「哔哩哔哩直播姬（PipeWire 显示器捕获）」入口，并在其 `Exec` 前加入 `livehime-launch`。原「哔哩哔哩直播姬」入口保持不变，两个入口按名称区分；卸载只删除新建的入口。

安装器和卸载器都可以重复执行；重复安装不会重复备份或生成入口，重复卸载只删除已经存在的文件，原 Wine 入口始终不被改写。

如果安装时还没有 Wine 桌面入口，脚本会提示，先启动一次 Livehime 生成入口，再重新运行安装脚本即可。只想安装文件和 DXVK、不生成新入口时可以设置 `LIVEHIME_SKIP_DESKTOP=1`。

如果 `~/.local/bin` 不在 `PATH`，可以改用：

```bash
LIVEHIME_BIN_DIR="$HOME/bin" ./scripts/install.sh build/dxvk build/capture
```

确认 override：

```bash
wine reg query 'HKCU\Software\Wine\DllOverrides' /v dxgi
```

如果系统没有 `wine` 命令或注册表设置失败，可以用 `winecfg` 的 Libraries 页面手动把 `dxgi`、`d3d11`、`d3d10core`、`d3d9` 设为 native。

## 6. 运行

从应用菜单打开「哔哩哔哩直播姬（PipeWire 显示器捕获）」。launcher 会启动 helper，portal 随后要求选择共享屏幕；选择 Livehime 所在显示器，Livehime 会同时启动。helper 已在运行时，launcher 不会重复启动它。原「哔哩哔哩直播姬」入口保持可用，适合先手动启动 helper 再打开。

helper 日志默认写到 `~/.local/state/livehime-capture/helper.log`。捕获分辨率变化时 helper 与 DXVK 会自行跟进，不需要重启。helper 启动后一直在后台运行，关闭或重启 Livehime 都不会结束它，重新打开直播姬不需要再选一次共享屏幕。

`livehime-helper` 是它的控制命令，安装后即可在任何 shell 里使用；如果 `PATH` 里没有 `~/.local/bin`，先把这个目录加进去（fish 用 `fish_add_path ~/.local/bin`），否则只能写全路径调用。安装脚本发现目录不在 `PATH` 时会给出警告。

```bash
livehime-helper status          # helper、Livehime 进程、satellite、缓存占用
livehime-helper start | stop | restart
livehime-helper processes       # livehime.exe 与 CEF 进程及其 DISPLAY
livehime-helper stop-app        # 关闭 Livehime，--force 追加 KILL
livehime-helper clear-cache     # 清 CEF 缓存，--dry-run 只列出
```

界面整片发黑、只剩黑底和一条分隔线时，先按 CEF 缓存损坏处理：`livehime-helper stop-app`，再 `livehime-helper clear-cache`，然后重新打开；清完仍然发黑就再关掉重开一次。命令只删除 `Browser Cache */` 下的 `GPUCache`、`Cache`、`Code Cache`、`ShaderCache`、`GrShaderCache`，登录状态和场景配置不受影响。

也可以手动启动 helper（例如排查问题）：

```bash
export WINEPREFIX="$HOME/.wine-livehime"
livehime-capture
```

然后从菜单或命令行启动 Livehime；launcher 会复用现有 helper。

helper 固定输出 raw BGRA；颜色编码由预览侧的 gamma 补丁负责，不需要在 helper 里预编码。

运行 Livehime 时保持相同的 `WINEPREFIX` 和 `PATH`。也可以用 `DXVK_HUD=version` 确认加载的是 DXVK。

## 7. 排错

### `pkg-config` 找不到 gio 或 pipewire

安装开发包而不是只安装运行时：Debian 是 `libglib2.0-dev` 和 `libpipewire-0.3-dev`；Fedora 是 `glib2-devel` 和 `pipewire-devel`。

### DXVK 配置阶段提示缺少 `d3d9`、`pthread` 或 `glslang`

说明 mingw-w64 安装不完整，或编译器不是 posix 线程模型。重新安装发行版的 mingw-w64 全套包和 glslang；Debian/Ubuntu 按上面的 alternatives 步骤切换。

### 补丁无法应用

先删除自动管理的源码目录再重试：

```bash
rm -rf build/dxvk-src build/dxvk-build build/dxvk
./scripts/build-dxvk.sh
```

如果仍失败，说明 `patches/dxvk/` 与固定 release 不匹配，应同时更新脚本中的版本/commit 和 Nix 的 DXVK 源，而不是强行应用。

### helper 连不上 portal 或没有画面

检查桌面 portal 和 PipeWire：

```bash
systemctl --user status xdg-desktop-portal
systemctl --user status xdg-desktop-portal-gnome   # 按桌面替换
pw-cli info 0
```

确认在 portal 对话框里选择了正确的显示器，并保持 helper 运行。helper 退出后 DXVK 的 duplication 会返回 `DXGI_ERROR_WAIT_TIMEOUT`。

### 画面发白或预览偏暗

预览 gamma 由 `0002-obs-preview-gamma.patch` 处理，按 swapchain 格式判定，窗口或画布尺寸变化后依然生效。界面整体发白说明 gamma 打到了 UNORM 界面 swapchain（旧版本的问题）；预览偏暗说明补偿没有命中 scRGB 画布，可以用 `DXVK_LIVEHIME_GAMMA=0` 对比确认。

### 确认 DXVK 是否生效

```bash
DXVK_HUD=version wine /path/to/Livehime.exe
```

或在 Livehime 启动环境中查看 `DXVK_LOG_PATH` 下的日志。

## 8. 卸载

使用与安装时相同的 `WINEPREFIX`：

```bash
export WINEPREFIX="$HOME/.wine-livehime"
./scripts/uninstall.sh
```

脚本会恢复 `.livehime-backup` 中的原 DLL、删除 native overrides 和 helper。同时删除安装器新建的「（PipeWire 显示器捕获）」入口、`livehime-launch` 和 `livehime-helper`；Wine 生成的原始「哔哩哔哩直播姬」入口不会被改动。如果没有备份目录，它不会删除现有 DLL，只移除 helper；此时请手动恢复 prefix，或运行 `wineboot -u` 后重新建立 prefix。

## 9. 与 Nix 构建的关系

Nix 路径仍然使用 `default.nix`/`flake.nix` 和 nixpkgs 固定的 DXVK 源；非 Nix 路径使用同一个 DXVK release 和同一组补丁，只是把源码拉取和工具链交给发行版。更新 DXVK 时必须同时更新：

- `scripts/build-dxvk.sh` 中的 `DXVK_VERSION`、`DXVK_COMMIT`；
- `default.nix`/`flake.lock` 所指向的 nixpkgs DXVK 版本；
- `patches/dxvk/`（如需适配新源码）。

两条路径的输出布局一致，`scripts/install.sh` 可以接受任意一条路径的结果。
