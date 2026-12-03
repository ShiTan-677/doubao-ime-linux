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

# 版本与发布

版本号遵循[语义化版本 2.0.0](https://semver.org/lang/zh-CN/)，标签写作 `v0.2.0`。

对外接口指用户和脚本可以依赖的部分：`install.sh` 的用法和选项，设置页里的选项和 `~/.config/doubao-ime-linux/engine.env`，`~/.local/share/doubao-ime-linux/engine` 里的用户数据，以及支持的系统（目前为 Ubuntu 22.04、24.04）。插件和引擎宿主之间的行协议总是一起安装，不算对外接口。

1.0.0 之前：

- 修订号（0.2.x）：只修问题，升级无需用户留意；
- 次版本号（0.x.0）：新功能、更换固定的原厂引擎版本，或任何需要用户留意的变化，并在发布说明里写明；
- 任何版本都不得丢失用户学到的词频。

别人能在支持的系统上顺利安装使用、设置和数据格式稳定后，发布 1.0.0。此后不兼容的变化（例如不再支持某个系统，或设置需要重新配置）升主版本号。

发布时先把 `fcitx5/CMakeLists.txt` 里的版本号改为新版本，提交为 `chore(release): x.y.z`；CI 通过后打标签，在 GitHub Releases 写发布说明。
