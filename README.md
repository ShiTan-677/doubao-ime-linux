# 豆包输入法 Linux 适配

[![install](https://github.com/ShiTan-677/doubao-ime-linux/actions/workflows/install.yml/badge.svg)](https://github.com/ShiTan-677/doubao-ime-linux/actions/workflows/install.yml)

在 Linux 上使用豆包输入法：拼音由原厂引擎提供，语音和 AI 整理直连豆包输入法的云端服务。目标是尽量接近 Windows / macOS 原版的完整体验。

> 非官方项目，与字节跳动无关。仓库不包含、也不分发任何原厂二进制或资源；原厂安装包由使用者自行从[官网](https://shurufa.doubao.com)取得。

## 现状

| 能力 | 状态 | 实现 |
| --- | --- | --- |
| 拼音、候选、标点、翻页、整句 | 可日用 | `fcitx5-doubao`：Fcitx5 输入法插件，后端是 Wine 中运行的原厂 `ImeService` |
| 用户词频学习 | 可用 | 原厂引擎每 50 次选词自动保存，跨重启保留 |
| 语音输入、AI 整理 | 可日用 | [fcitx5-vinput](https://github.com/xifan2333/fcitx5-vinput) 的 `doubaoime-stream` 与 `doubao-organize` |
| 设置：输入方案（全拼、小鹤 / 自然码双拼、五笔86）、模糊音、翻页键、Emoji 和颜文字推荐、繁体 | 可用 | “豆包输入法设置”窗口，保存后立即生效；只有繁体需要引擎重启（约 2 秒，自动进行）。设置只存在 Fcitx5 的 `doubao.conf` 里，Fcitx5 的“豆包拼音”页只保留打开窗口的按钮 |
| 设置窗口：语音模式与快捷键、麦克风、智能文字整理、候选字大小、用户词库备份与恢复 | 可用 | `doubao-ime-settings`（GTK 4 + libadwaita），页面按原版设置窗口排列 |
| 皮肤、账号、词库同步 | 未开始 | |
| IBus | 暂缓 | 先做 Fcitx5，引擎接口与框架无关，之后补 IBus 前端 |

已在 Ubuntu 22.04（GNOME Wayland，Fcitx5 5.0.14）上日常使用；每次提交和每周都会在全新的 Ubuntu 22.04 和 24.04 上自动安装并测试打字（见上方徽章）。原厂引擎版本为 Windows 1.1.1.12，与官网当前版本相同（见 [docs/engine.md](docs/engine.md#版本迁移)）。

## 架构

```text
应用 ──▶ Fcitx5 ──▶ fcitx5-doubao.so ──stdin/stdout──▶ doubao-engine-host
                                                        └─ bubblewrap（断网、独立文件系统）
                                                           ├─ Xvfb（不可见的虚拟显示）
                                                           ├─ Wine 11：service-launcher.exe ─▶ ImeService.exe（原厂引擎，带 alias-shim.dll）
                                                           └─ engine-bridge.exe ──rpc.dll──▶ 原厂命名管道
```

- 引擎在断网沙箱中运行，打字内容不会离开本机。Wine 环境保存在 `~/.local/share/doubao-ime-linux/engine`，用户词库随之持久保存。
- 插件在 Fcitx5 加载时后台启动引擎，约 2.5 秒就绪，之后每个按键同步往返约 13–20 ms。引擎未就绪或异常时按键直接透传，并自动重启引擎。
- 1.0.0.23 经 DOS 设备别名打开词库目录，Wine 无法解析这种别名；`alias-shim.dll` 把别名同步为 Wine 能识别的符号链接（1.1.1.12 不再使用别名，宿主仍保留这一处理以便运行旧版本），详见 [docs/engine.md](docs/engine.md#wine-兼容词库目录的-dos-设备别名)。
- 带 Shift 的标点（！？：（）《》等）由插件转换，因为原厂引擎收不到 Shift 状态；其余按键行为均来自原厂引擎。

细节和已查明的引擎行为见 [docs/engine.md](docs/engine.md)。

## 安装

适用于 Ubuntu 22.04 和 24.04（x86_64），需要已安装 Fcitx5：

```bash
git clone https://github.com/ShiTan-677/doubao-ime-linux.git
cd doubao-ime-linux
./install.sh
```

默认会连**语音输入和 AI 整理**一起装好。语音是豆包输入法最关键的一部分，第一次装建议就用这条命令。只要拼音、不装语音也可以：

```bash
./install.sh --no-voice
```

两者只在构建语音组件上不同：语音要多装一批 Qt6 等构建依赖（几百 MB），多等三到五分钟；不影响拼音和设置窗口。装完想补上语音，运行 `./install.sh --with-voice` 即可；机器上已经装着 fcitx5-vinput 时脚本会跳过，不会覆盖你自己编的版本。

脚本会：

1. 用 apt 安装构建依赖（需要 sudo）；
2. 下载 WineHQ 的 Wine 11 和官网的豆包输入法 1.1.1.12 安装包，按固定的 SHA-256 校验后解包到 `~/.local/share/doubao-ime-linux/runtime`（安装包只解包，不运行，只取引擎目录，解出后再按固定的校验和核对；Wine 不安装到系统）；
3. 编译 innoextract 1.10-dev 和 `fcitx5-doubao`，安装 `fcitx5-doubao` 软件包；
   Ubuntu 24.04 起系统默认限制普通程序使用用户命名空间，脚本会安装一条 AppArmor 规则，只允许引擎宿主为沙箱使用它；
4. 编译并安装语音组件 `fcitx5-vinput-lite`（上游 main 的固定提交，`--no-voice` 时跳过）；
5. 写入 `~/.config/doubao-ime-linux/engine.env`，重启 Fcitx5 并把“豆包拼音”加入输入法列表；
6. 在 GNOME 桌面里把输入法指向 Fcitx5：写入 `~/.config/environment.d/90-input-method.conf`，在 `~/.profile` 里为 Wayland 会话导出同样几个变量，并把 Fcitx5 的 autostart 复制到 `~/.config/autostart/`。只补缺失的部分，改动前留备份，已配置好则不改动。

约占 2 GB 磁盘（语音的构建依赖再多几百 MB），首次使用时引擎再初始化约 800 MB 的 Wine 环境。Wine 默认先从清华 TUNA 镜像下载，海外可用 `DOUBAO_WINE_MIRROR=<wine-builds/ubuntu 镜像地址> ./install.sh` 指定镜像；任何下载过慢都会自动换下一个来源。

之后按 Ctrl+空格切到“豆包拼音”。设置在“豆包输入法设置”里修改：可以从应用列表打开，也可以点输入法菜单里的“豆包输入法设置”，或 Fcitx5 配置（`fcitx5-configtool`）里“豆包拼音”页的“打开豆包输入法设置…”。装完注销再登录一次，整个会话才会都用 Fcitx5；只想重新处理桌面设置可单独运行 `./install.sh --desktop-setup`，还原用 `./install.sh --desktop-setup --revert`（`--uninstall` 也会还原）。其他桌面环境不会被改动，细节见 [docs/engine.md](docs/engine.md#桌面环境)。

更新：“豆包输入法设置”的“关于”页每天查一次有没有新版本，有的话显示版本号和更新说明，点“立即更新”会在终端里运行 `git pull && ./install.sh`（需要输入 sudo 密码，不会在后台自动安装）。也可以自己在仓库目录里运行这两条命令，或用 `./install.sh --check` 只查不装。已下载的文件会复用，学到的词频会保留；从 0.9.2.7 升级时同样沿用原有引擎数据。

检查更新只向 GitHub 的 Releases 接口（`api.github.com`）发一个请求，除了当前版本号不发送任何信息；连不上时不提示、不影响使用。
卸载：`./install.sh --uninstall` 保留学到的词频，`./install.sh --purge` 一并删除（会先确认，默认不删；设置窗口做的词库备份在 `~/.local/share/doubao-ime-linux/backups`，同样会被删除）。语音组件 `fcitx5-vinput-lite` 会保留，它也能独立使用；不需要时运行 `sudo apt-get remove fcitx5-vinput-lite`。

## 开发

手动构建插件：

```bash
cmake -S fcitx5 -B fcitx5/build -DCMAKE_INSTALL_PREFIX=/usr -DDOUBAO_MINGW_CC=x86_64-w64-mingw32-gcc-posix
cmake --build fcitx5/build
(cd fcitx5/build && cpack) && sudo apt install ./fcitx5/build/fcitx5-doubao_*.deb
```

引擎宿主从 `~/.config/doubao-ime-linux/engine.env` 读取 `DOUBAO_WINE_TOOLS`、`DOUBAO_PAYLOAD`、`DOUBAO_ENGINE_VERSION`、`DOUBAO_ENGINE_STATE`，也可以只设 `DOUBAO_IME_ROOT` 指向一个含 `.tools/reverse/wine` 和 `local-samples/windows/payload` 的检出。实验时请用单独的 `DOUBAO_ENGINE_STATE`，不要和正在运行的引擎共用 Wine 环境。逆向分析用到的工具版本记录在 [toolbox/](toolbox/README.md)。

## 语音

语音和 AI 整理由 fcitx5-vinput 提供（右 Alt 开始 / 结束，右 Shift 打开菜单切换“豆包整理”场景），`install.sh` 默认就会装好。装的是 Lite 版：纯云端识别，不带本地模型；也不带上游那个独立的 Qt 配置窗口，语音相关的设置集中在“豆包输入法设置”里。

它由脚本从上游 main 的固定提交编译，因为最新正式版 v2.4.2 还不包含 22.04 需要的数字选词兼容补丁（[#804](https://github.com/fcitx5-vinput/fcitx5-vinput/pull/804)）。上游发版后这里会换回正式版本，见 [TODO](TODO.md)。

## 历史

早期还尝试过在 Wine 中运行整个原厂客户端（包括语音）并分别接入 IBus / Fcitx，因维护成本高已放弃，相关实验不包含在本仓库中。

## 协作

提交遵循 [Conventional Commits](CONTRIBUTING.md)。未决事项见 [TODO.md](TODO.md)。

## 许可证

本项目代码以 [GPL-2.0-or-later](LICENSE) 发布。许可证只覆盖本仓库自己编写的代码；豆包输入法原厂程序与资源归其权利人所有，不在本许可范围内，也不随本项目分发。
