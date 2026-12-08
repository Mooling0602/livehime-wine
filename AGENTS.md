# 开发规范

本仓库是 Livehime 在 Wine 下使用 PipeWire 捕获的长期维护实现。

## 仓库边界

- 不提交 Wine、DXVK 或其他上游项目的完整源码。
- 上游代码只通过 `patches/` 中的补丁、Nix 固定源或构建脚本临时拉取引用。
- 不提交构建产物、`result-*`、本地 prefix、日志或截图。
- 新增自有代码优先放在 `src/`；补丁放在 `patches/dxvk/`。

## 构建与验证

```bash
nix build -f default.nix livehime-capture --out-link result-capture
nix build -f default.nix dxvk-livehime --out-link result-dxvk
```

非 NixOS 路径使用：

```bash
make -j"$(nproc)"
./scripts/build-dxvk.sh
LIVEHIME_BIN_DIR="$HOME/.local/bin" ./scripts/install.sh build/dxvk build/capture
```

`scripts/build-dxvk.sh` 固定 DXVK 3.1.1 的 release commit `b1a1c99ab52b687cf950d62c88bc2fa316b41663`，并与 Nix 使用同一组 `patches/dxvk/` 补丁。更新 DXVK 时必须同步脚本、Nix 固定源和补丁。

- 修改 helper 后至少重新构建 `livehime-capture`。
- 修改 DXVK 补丁后至少验证补丁可应用到 nixpkgs 的 DXVK 源。
- DXGI duplication 改动应运行 `tests/dxgi-obs-test.exe`，确认有成功帧且 `fail=0`；用 `make tests` 或 `nix build -f default.nix livehime-tests` 构建这些测试程序。
- 预览 gamma 或捕获颜色改动需要人工确认预览和直播画面。
- 修改 shell 脚本后运行 `bash -n scripts/*.sh`；提交前确认脚本保持可执行。

## 提交信息

使用约定式提交，**只写标题，不写正文或 footer**。

格式：

```text
<type>(<scope>): <subject>
```

常用 type：

- `feat`：新增功能
- `fix`：修复缺陷
- `refactor`：不改变行为的重构
- `build`：Nix、依赖或构建配置
- `docs`：文档
- `test`：测试
- `chore`：不产生实际作用的维护性工作

`chore` 只用于不影响行为的维护性改动；有实际作用的改动按实际影响归类，例如补充日志、修正检测条件用 `fix`，不要用 `chore` 掩盖。

示例：

```text
feat: add Livehime Wine DXVK capture
fix(dxgi): handle padded capture stride
build(nix): pin DXVK patches
```

不要写：

```text
feat: add capture

This adds a new implementation...
```

提交前确认：

```bash
git status --short
git diff --check
```

## 代码风格

- C 代码使用 4 空格缩进，Windows COM 接口遵循现有命名。
- C++ 补丁尽量贴近 DXVK 原文件风格。
- Shell 使用 `set -euo pipefail`。
- 不引入与任务无关的格式化或大规模重排。

## 文档行宽

- 一个段落写成一行完整文本：不按列宽、词数或其他宽度折行，也不把长行当作需要修的问题，行内字符数没有上限；这条同时适用于仓库里的每个 Markdown 文档和提交信息（包含标题行）。
- 折行由渲染器完成，作者不折行：GitHub 之类的界面自己决定宽度并重排段落，写进源码的换行到了渲染器里是段落内的硬换行，会破坏排版、打断阅读。
- 块结束处的换行要保留：标题、表格行、列表项、代码块、引用以及块之间的空行各自独立成行，只去掉软换行插入段落内部的那一个换行。
- 本仓库的 `.markdownlint.json` 关闭了 `MD013`（行长度），lint 不会把长行报为问题，规则仍靠评审把关。

## 许可证

- 自有代码使用 MIT。
- 补丁作用于 DXVK（zlib），分发时同时遵守其许可证。
