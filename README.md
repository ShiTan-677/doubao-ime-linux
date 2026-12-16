# 豆包输入法 Linux 适配

[![install](https://github.com/ShiTan-677/doubao-ime-linux/actions/workflows/install.yml/badge.svg)](https://github.com/ShiTan-677/doubao-ime-linux/actions/workflows/install.yml)
[![release](https://img.shields.io/github/v/release/ShiTan-677/doubao-ime-linux)](https://github.com/ShiTan-677/doubao-ime-linux/releases/latest)
[![license](https://img.shields.io/github/license/ShiTan-677/doubao-ime-linux)](LICENSE)

在 Linux 上获得接近原版的豆包输入法体验：**原厂拼音引擎（离线沙箱运行） + 实时语音输入与 AI 文字整理 + 原生 GTK 4 独立设置窗口**。

- **当前支持**：Ubuntu 22.04 / 24.04（`x86_64`），基于 **Fcitx5**（每次提交与每周都会在全新 22.04 / 24.04 虚拟机自动装机并测试打字）
- **原厂引擎版本**：Windows 公开正式版 `1.1.1.12`（与官网同步，不分发厂商文件）

> 非官方社区项目，与字节跳动无关。本仓库不包含也不分发任何原厂二进制或资源；安装脚本直接从[豆包输入法官网](https://shurufa.doubao.com)下载公开安装包并做 SHA-256 校验。

---

## 快速安装

确认系统已安装 Fcitx5（若尚未安装，先运行 `sudo apt install fcitx5`），然后执行：

```bash
git clone https://github.com/ShiTan-677/doubao-ime-linux.git
cd doubao-ime-linux
./install.sh
```

- 默认会连同**语音输入与 AI 整理**一起装好；如果只需要拼音，可运行 `./install.sh --no-voice`（日后随时可用 `./install.sh --with-voice` 补装）。
- 在 GNOME 桌面上，脚本会自动把系统输入法配置为 Fcitx5（只补缺失项、改动前自动备份，可一键还原）。
- **安装完成后请注销并重新登录一次**，让整个桌面会话切换到 Fcitx5。

<details>
<summary>展开查看 <code>install.sh</code> 具体会做什么（透明可审查）</summary>

1. 用 `apt` 安装所需构建与运行依赖（需要 `sudo`；已装齐时自动跳过）；
2. 从 WineHQ（默认优先清华 TUNA 镜像，海外可用 `DOUBAO_WINE_MIRROR=<镜像地址> ./install.sh` 指定，过慢自动切换源）下载 Wine 11（独立解包到 `~/.local/share/doubao-ime-linux/runtime`，不写入系统），并从官网下载豆包输入法 `1.1.1.12` 安装包，按固定 SHA-256 校验后只解包引擎目录（不运行原厂安装程序）；
3. 编译 `innoextract`（首次解包时）与 `fcitx5-doubao` 插件并安装 deb 包；在 Ubuntu 24.04 上额外写入一条仅放行引擎宿主使用用户命名空间的 AppArmor 规则；
4. 编译并安装无 Qt GUI 的轻量版语音组件 `fcitx5-vinput-lite`（本机已装 `fcitx5-vinput` 时直接跳过，不覆盖）；
5. 写入 `~/.config/doubao-ime-linux/engine.env`，将“豆包拼音”加入 Fcitx5 输入法列表；
6. 在 GNOME 桌面补齐 `~/.config/environment.d/90-input-method.conf`、`~/.profile` Wayland 导出与 Fcitx5 自动启动，并记录备份清单（可随时 `./install.sh --desktop-setup --revert` 还原）。

首次安装约需 2 GB 磁盘空间（引擎首次启动时会初始化约 800 MB 的隔离 Wine 环境）；后续升级会复用已校验文件和依赖，常规小版本更新只需约半分钟。

</details>

---

## 上手使用

- **开始打字**：按 `Ctrl + 空格` 切换到 **豆包拼音**（首次启动后台初始化引擎约需 15 秒，之后常驻，日常按键响应约 13–20 ms）。
- **语音输入与 AI 整理**：按住或点按 **右 Alt** 开始 / 结束语音输入；按 **右 Shift** 打开菜单切换“豆包整理”场景（支持自动排版、纠错、润色）。
- **打开设置窗口**：从系统应用列表、输入法托盘菜单的“豆包输入法设置”，或 Fcitx5 配置页均可打开；改完立即生效，无需重启输入法。

---

## 功能现状

| 能力 | 状态 | 说明 |
| --- | --- | --- |
| 拼音整句、标点、翻页与选词 | 可日用 | Fcitx5 原生插件驱动原厂拼音引擎，体验贴近原版 |
| 用户词频学习与备份 | 可用 | 原厂引擎每 50 次选词自动保存，跨重启保留；设置窗口支持一键备份与恢复 |
| 语音输入与 AI 文字整理 | 可日用 | 基于 [fcitx5-vinput](https://github.com/fcitx5-vinput/fcitx5-vinput) 的 `doubaoime-stream` 与 `doubao-organize`，直连云端无需 Wine |
| 原生独立设置窗口（GTK 4） | 可用 | 覆盖全拼 / 小鹤与自然码双拼 / 五笔86、模糊音、翻页键、Emoji 与颜文字推荐、繁体、语音快捷键录键、麦克风、候选字大小、词库备份与检查更新 |
| 仿原厂皮肤、多发行版、IBus、账号同步 | 待办 | 将按早期用户反馈决定优先级，见 [TODO.md](TODO.md) |

---

## 安全、隐私与合规

1. **不分发原厂文件**：仓库内仅有自编代码、安装脚本与文档；原厂引擎由使用者在安装时直接从官网公开地址获取并校验 SHA-256。
2. **拼音引擎完全断网**：原厂拼音服务运行在 `bubblewrap` 无网络沙箱（`--unshare-all`）中，无法访问外网，打字内容与学习到的用户词库仅保存在 `~/.local/share/doubao-ime-linux/engine`。
3. **云端请求最小且透明**：
   - 语音识别与 AI 整理直连豆包输入法云端接口，仅在你主动触发语音时发送音频；
   - 设置窗口“关于”页每天最多向 GitHub Releases API 发一次检查请求，仅携带当前版本号，连不上时静默忽略，绝不后台静默安装。

---

## 更新与卸载

- **更新**：打开“豆包输入法设置 → 关于”，有新版本时点击**立即更新**即可在终端中一键更新（复用本地缓存，保留词库与设置）；也可以手动在仓库目录运行 `git pull && ./install.sh`，或用 `./install.sh --check` 仅检查版本。
- **卸载（保留词库）**：`./install.sh --uninstall`（同时还原 GNOME 桌面输入法改动）。
- **彻底清除（含词库与备份）**：`./install.sh --purge`（会二次确认）。
- 语音组件 `fcitx5-vinput-lite` 可独立使用，卸载时默认保留；如不需要，运行 `sudo apt-get remove fcitx5-vinput-lite`。
- 单独重跑或撤销 GNOME 桌面设置：`./install.sh --desktop-setup` / `./install.sh --desktop-setup --revert`。

---

## 工作原理

```text
应用 ──▶ Fcitx5 ──▶ fcitx5-doubao.so ──stdin/stdout──▶ doubao-engine-host
                                                        └─ bubblewrap（断网、独立文件系统）
                                                           ├─ Xvfb（不可见的虚拟显示）
                                                           ├─ Wine 11：service-launcher.exe ─▶ ImeService.exe（原厂引擎）
                                                           └─ engine-bridge.exe ──rpc.dll──▶ 原厂命名管道
```

- 插件加载时后台拉起引擎，未就绪或异常时按键直接透传并自动拉起恢复；带 Shift 的中文标点由插件负责映射，其余候选与词频逻辑均来自原厂引擎。
- 语音组件当前由安装脚本从经过验证的上游固定提交编译 Lite 版（去掉独立 Qt 窗口，统一归口到“豆包输入法设置”），以确保 Ubuntu 22.04（Fcitx5 5.0.14）上的数字选词等功能开箱可用。
- 更多引擎行为与实现细节见 [docs/engine.md](docs/engine.md)。

---

## 开发与反馈

- **问题反馈 / 功能建议**：欢迎在 [Issues](https://github.com/ShiTan-677/doubao-ime-linux/issues) 提交报告，或在 [Discussions](https://github.com/ShiTan-677/doubao-ime-linux/discussions) 交流使用体验。
- **手动构建插件**：

```bash
cmake -S fcitx5 -B fcitx5/build -DCMAKE_INSTALL_PREFIX=/usr -DDOUBAO_MINGW_CC=x86_64-w64-mingw32-gcc-posix
cmake --build fcitx5/build
(cd fcitx5/build && cpack) && sudo apt install ./fcitx5/build/fcitx5-doubao_*.deb
```

实验时请使用单独的 `DOUBAO_ENGINE_STATE`，避免与正在运行的 Fcitx5 共用同一个 Wine 环境。提交规范见 [CONTRIBUTING.md](CONTRIBUTING.md)，待办见 [TODO.md](TODO.md)，逆向分析工具版本见 [toolbox/](toolbox/README.md)。

## 许可证

本项目代码以 [GPL-2.0-or-later](LICENSE) 发布。许可证只覆盖本仓库自己编写的代码；豆包输入法原厂程序与资源归其权利人所有，不在本许可范围内，也不随本项目分发。
