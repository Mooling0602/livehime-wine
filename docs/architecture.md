# 架构与共享内存协议

## 组件

### livehime-launch

应用菜单里的 Livehime 入口会先执行 `livehime-launch`。它按需启动 `livehime-capture`，把 helper 的 stdout/stderr 追加到 `$XDG_STATE_HOME/livehime-capture/helper.log`，再用 `exec` 运行原来的 Wine 命令。helper 使用 `$XDG_RUNTIME_DIR/livehime-capture/lock` 的 `flock` 保证单实例；launcher 重复启动 helper 时，第二个实例会立即退出，不会清空共享内存。安装脚本不改动 Wine 生成的原始 `.desktop`，而是根据它新建一个 `livehime-pipewire.desktop`，名称为「哔哩哔哩直播姬（PipeWire 显示器捕获）」；`Exec` 前插入 launcher。这样原入口和新入口都可以从菜单打开，用户按名称区分，卸载时只删除新建的入口。

### livehime-capture

宿主进程，通过 PipeWire 的 `pipewire` 库连接屏幕捕获源。它把一帧 BGRA 数据写到 `/dev/shm/livehime-capture.bin`，不参与 Wine 进程。

portal 的每个请求最多等待 120 秒：方法调用和 `Response` 信号共用同一份预算，超时后打印错误并结束，不会无限挂住。

helper 不跟踪 `livehime.exe`：启动后它一直在后台运行，只有 `SIGTERM`/`SIGINT`、`livehime-helper stop` 或 PipeWire 报错才会结束。应用退出后 portal 会话、PipeWire 流和共享内存都保留着，重新打开 Livehime 不需要再次授权屏幕共享；最后一个 DXVK 客户端退出后 duplication 会返回 `DXGI_ERROR_WAIT_TIMEOUT`，这是预期行为。Wine 的启动进程在应用就绪后就退出，所以 helper 也不能按父进程判断生命周期。

### livehime-overlay-hide

预览遮罩清理器，由 launcher 在启动 Livehime 的同时拉起，连的是 Wine 实际使用的 `DISPLAY`（satellite 模式下就是 satellite 自己的 display）。它订阅根窗口的 `SubstructureNotifyMask`，每来一个 `MapNotify` 以及每两秒一次的全量扫描都会检查根窗口的子窗：`override_redirect` 为真、`WM_CLASS` 是 `livehime.exe`、设了 `WM_TRANSIENT_FOR`、并且恰好只有一个同尺寸且非 override-redirect 子窗的顶层会被 unmap。

这个形状对应 Wine 给 Livehime 的 `WS_EX_LAYERED` 子窗（`ViewsNativeControlContainer`，即预览画布）单独开的 X 顶层：应用把画面画进父窗口，那块顶层始终空着，于是以纯黑的样子跟着窗口走并永远压在它上面，override-redirect 又让合成器无法重新排列。弹出菜单、提示框一类窗口没有这种被包裹的子窗，因此不会命中。unmap 只改 X 侧状态，Win32 那边窗口依旧可见，应用不受影响。

程序用 `$XDG_RUNTIME_DIR/livehime-capture/overlay-hide.lock` 的 `flock` 保证单实例，扫描到 `argv[0]` 为 `livehime.exe` 的进程消失三秒后退出，启动后五分钟内没出现过该进程也会退出；日志和 helper 共用一份文件。

### livehime-helper

控制命令，负责启动、停止和检查 helper，列出 `livehime.exe` 与 `bililive_browser.exe` 进程（附 `DISPLAY` 和 CEF 的 `--type=`），关闭应用，以及清除 CEF 缓存。它通过扫描 `/proc/*/exe` 识别 helper 进程，通过 `argv[0]` 识别应用进程；缓存路径按 `$WINEPREFIX` 下的 `drive_c/users/*/AppData/Local/bililive/User Data/Browser Cache *` 查找，只删除其中的 `GPUCache`、`Cache`、`Code Cache`、`ShaderCache`、`GrShaderCache`，不动登录态和场景配置。

共享内存布局：

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| magic | uint32 | `LHC1`（0x3143484c） |
| header_size | uint32 | header 大小 |
| width / height | uint32 | 画面尺寸 |
| stride | uint32 | 每行字节数 |
| format | uint32 | 像素格式标记 |
| sequence | uint32 | 奇偶锁；写入时递增 |
| frame_size | uint32 | 像素数据长度 |
| timestamp | uint64 | `CLOCK_MONOTONIC` 纳秒，发布帧时取样 |
| refresh_num / refresh_den | uint32 | PipeWire 协商的帧率；0/0 表示未知 |

像素数据紧跟 header。写入方先让 sequence 变成奇数，写完再变偶数；读取方只在偶数且与上次不同时复制，复制后再次确认 sequence 未变。

### DXVK dxgi.dll

源文件由 `0001-dxgi-output-duplication.patch` 在 DXVK 树内创建（`src/dxgi/dxgi_output_duplication.c`），仓库本身不保存 `src/dxgi/`；`meson.build` 与 `dxgi_output.cpp` 的接入也在同一个补丁里。它实现 `IDXGIOutputDuplication`：

- `DuplicateOutput1` 把调用方的 `IUnknown` 转成 `ID3D11Device`；
- 用 `IDXGIOutput::GetDesc` 得到桌面尺寸和旋转；
- 如果 helper 已启动，优先使用 header 中的实际捕获尺寸和帧率；
- `AcquireNextFrame` 等待新 sequence，复制到 staging buffer，再通过 `CreateTexture2D` 创建 `ID3D11Texture2D` 并返回其 `IDXGIResource`；
- 帧尺寸与当前模式不一致时重新分配 staging buffer 并更新 `DXGI_OUTDUPL_DESC`，所以改变分辨率不需要重启 Livehime；
- `LastPresentTime` 由 header 的单调纳秒换算成 DXGI 使用的 100ns，`RefreshRate` 取自 header，未知时回退 60/1；
- `ReleaseFrame` 清除 acquired 状态。

纹理使用 `DXGI_FORMAT_B8G8R8A8_UNORM`、`D3D11_USAGE_DEFAULT`、`D3D11_BIND_SHADER_RESOURCE`。

### 预览 gamma

Livehime 的 OBS 预览画布是 scRGB（`R16G16B16A16_FLOAT`）swapchain，但 DXVK 下缺少最后一步 sRGB 编码。补丁在创建这类 swapchain 时调用 `IDXGIVkSwapChain::SetGammaControl`，写入一条标准 sRGB 曲线。判定只按进程（`livehime.exe`）和格式（`R16G16B16A16_FLOAT` / `R32G32B32A32_FLOAT`），不按尺寸：Livehime 会随窗口改变画布尺寸，写死尺寸会让 gamma 在布局变化后悄悄失效。

CEF 界面视图走 8-bit UNORM swapchain，present 只是普通拷贝，再叠加 gamma 会把界面提亮发白，因此补丁不处理它们。`DXVK_LIVEHIME_GAMMA=0` 关闭补偿，`=all` 强制应用到所有 swapchain，仅用于对比排查。

## 为什么不再需要 Wine 侧 shim

旧方案把 Wine 的 duplication 实现单独编成一个 DLL，再让 DXVK 的 `dxgi.dll` 动态加载它。这样需要：

- 自编译 Wine 并打 duplication 补丁；
- 修改 PE export 名称，避免与系统 `dxgi.dll` 冲突；
- 维护 DLL 加载顺序和模块生命周期。

现在 duplication 对象直接存在于 DXVK 内，Wine 保持 stock，加载路径只有 `dxgi.dll` 一个。

## 调试

```bash
WINEDEBUG=+loaddll wine livehime.exe
```

检查 `dxgi.dll` 来自 DXVK、额外的 shim 不再出现；helper 可用 `strace -e openat` 确认共享内存写入。
