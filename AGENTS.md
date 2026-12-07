# 开发规范

本仓库是 Livehime 在 Wine 下使用 PipeWire 捕获的长期维护实现。

## 仓库边界

- 不提交 Wine、DXVK 或其他上游项目的完整源码。
- 上游代码只通过 `patches/` 中的补丁或 Nix 固定源引用。
- 不提交构建产物、`result-*`、本地 prefix、日志或截图。
- 新增自有代码优先放在 `src/`；补丁放在 `patches/dxvk/`。

## 构建与验证

```bash
nix build -f default.nix livehime-capture --out-link result-capture
nix build -f default.nix dxvk-livehime --out-link result-dxvk
```

- 修改 helper 后至少重新构建 `livehime-capture`。
- 修改 DXVK 补丁后至少验证补丁可应用到 nixpkgs 的 DXVK 源。
- DXGI duplication 改动应运行 `tests/dxgi-obs-test.exe`，确认有成功帧且 `fail=0`。
- 预览 gamma 或捕获颜色改动需要人工确认预览和直播画面。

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
- `chore`：维护性工作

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

## 许可证

- 自有代码使用 MIT。
- 补丁作用于 DXVK（zlib），分发时同时遵守其许可证。
