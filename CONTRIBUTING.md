# 提交约定

本项目使用 [Conventional Commits 1.0.0](https://www.conventionalcommits.org/en/v1.0.0/)。

```text
type(scope): description

可选正文

可选 footer
```

- 新增功能用 `feat`，错误修复用 `fix`；文档、构建、重构、性能与测试分别用 `docs`、`build`、`refactor`、`perf`、`test`。
- scope 描述修改的模块，例如 `fcitx5`、`host`、`toolbox`；可省略。
- 标题简洁说明结果，冒号后留一个空格；正文与标题之间空一行。
- 破坏性变更在冒号前加 `!`，或使用 `BREAKING CHANGE:` footer 说明影响。
- 按可独立审阅的变更提交，在正文记录必要的验证和限制。

示例：

```text
feat(fcitx5): add Doubao pinyin engine backed by the original Windows service
fix(host): rebuild the Wine prefix after an interrupted first start
docs: describe the user dictionary save threshold
```

不要提交任何原厂二进制、资源、安装包、日志或个人数据，见 [AGENTS.md](AGENTS.md)。
