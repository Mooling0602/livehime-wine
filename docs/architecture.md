# 架构与共享内存协议

## 组件

### livehime-launch

应用菜单里的 Livehime 入口会先执行 `livehime-launch`。它按需启动
`livehime-capture`，把 helper 的 stdout/stderr 追加到
`$XDG_STATE_HOME/livehime-capture/helper.log`，再用 `exec` 运行原来的 Wine
命令。helper 使用 `$XDG_RUNTIME_DIR/livehime-capture/lock` 的 `flock` 保证
单实例；launcher 重复启动 helper 时，第二个实例会立即退出，不会清空共享
内存。安装脚本不改动 Wine 生成的原始 `.desktop`，而是根据它新建一个
`livehime-pipewire.desktop`，名称为「哔哩哔哩直播姬（PipeWire 显示器捕获）」；
`Exec` 前插入 launcher。这样原入口和新入口都可以从菜单打开，用户按名称区分，
卸载时只删除新建的入口。

### livehime-capture

宿主进程，通过 PipeWire 的 `pipewire` 库连接屏幕捕获源。它把一帧 BGRA
数据写到 `/dev/shm/livehime-capture.bin`，不参与 Wine 进程。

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
| timestamp | uint64 | 帧时间戳 |

像素数据紧跟 header。写入方先让 sequence 变成奇数，写完再变偶数；读取方
只在偶数且与上次不同时复制，复制后再次确认 sequence 未变。

### DXVK dxgi.dll

`src/dxgi/dxgi_output_duplication.c` 实现 `IDXGIOutputDuplication`：

- `DuplicateOutput1` 把调用方的 `IUnknown` 转成 `ID3D11Device`；
- 用 `IDXGIOutput::GetDesc` 得到桌面尺寸和旋转；
- 如果 helper 已启动，优先使用 header 中的实际捕获尺寸；
- `AcquireNextFrame` 等待新 sequence，复制到 staging buffer，再通过
  `CreateTexture2D` 创建 `ID3D11Texture2D` 并返回其 `IDXGIResource`；
- `ReleaseFrame` 清除 acquired 状态。

纹理使用 `DXGI_FORMAT_B8G8R8A8_UNORM`、`D3D11_USAGE_DEFAULT`、
`D3D11_BIND_SHADER_RESOURCE`。

### 预览 gamma

Livehime 的 OBS 预览画布是 scRGB（`R16G16B16A16_FLOAT`）swapchain，但 DXVK
下缺少最后一步 sRGB 编码。补丁在创建这类 swapchain 时调用
`IDXGIVkSwapChain::SetGammaControl`，写入一条标准 sRGB 曲线。判定只按进程
（`livehime.exe`）和格式（`R16G16B16A16_FLOAT` / `R32G32B32A32_FLOAT`），
不按尺寸：Livehime 会随窗口改变画布尺寸，写死尺寸会让 gamma 在布局变化后
悄悄失效。

CEF 界面视图走 8-bit UNORM swapchain，present 只是普通拷贝，再叠加 gamma
会把界面提亮发白，因此补丁不处理它们。`DXVK_LIVEHIME_GAMMA=0` 关闭补偿，
`=all` 强制应用到所有 swapchain，仅用于对比排查。

## 为什么不再需要 Wine 侧 shim

旧方案把 Wine 的 duplication 实现单独编成一个 DLL，再让 DXVK 的
`dxgi.dll` 动态加载它。这样需要：

- 自编译 Wine 并打 duplication 补丁；
- 修改 PE export 名称，避免与系统 `dxgi.dll` 冲突；
- 维护 DLL 加载顺序和模块生命周期。

现在 duplication 对象直接存在于 DXVK 内，Wine 保持 stock，加载路径只有
`dxgi.dll` 一个。

## 调试

```bash
WINEDEBUG=+loaddll wine livehime.exe
```

检查 `dxgi.dll` 来自 DXVK、额外的 shim 不再出现；helper 可用
`strace -e openat` 确认共享内存写入。
