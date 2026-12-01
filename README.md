# 豆包输入法 Linux 适配

在 Linux 上使用豆包输入法：拼音由原厂引擎提供，语音和 AI 整理直连豆包输入法的云端服务。目标是尽量接近 Windows / macOS 原版的完整体验。

> 非官方项目，与字节跳动无关。仓库不包含、也不分发任何原厂二进制或资源；原厂安装包由使用者自行从[官网](https://shurufa.doubao.com)取得。

## 现状

| 能力 | 状态 | 实现 |
| --- | --- | --- |
| 拼音、候选、标点、翻页、整句 | 可日用 | `fcitx5-doubao`：Fcitx5 输入法插件，后端是 Wine 中运行的原厂 `ImeService` |
| 用户词频学习 | 可用 | 原厂引擎每 50 次选词自动保存，跨重启保留 |
| 语音输入、AI 整理 | 可日用 | [fcitx5-vinput](https://github.com/xifan2333/fcitx5-vinput) 的 `doubaoime-stream` 与 `doubao-organize` |
| 设置界面、皮肤、账号、词库同步 | 未开始 | |
| IBus | 暂缓 | 先做 Fcitx5，引擎接口与框架无关，之后补 IBus 前端 |

已在 Ubuntu 22.04（GNOME Wayland，Fcitx5 5.0.14）上验证。原厂引擎版本为 Windows 0.9.2.7。

## 架构

```text
应用 ──▶ Fcitx5 ──▶ fcitx5-doubao.so ──stdin/stdout──▶ doubao-engine-host
                                                        └─ bubblewrap（断网、独立文件系统）
                                                           ├─ Xvfb（不可见的虚拟显示）
                                                           ├─ Wine 11：ImeService.exe（原厂引擎）
                                                           └─ engine-bridge.exe ──rpc.dll──▶ 原厂命名管道
```

- 引擎在断网沙箱中运行，打字内容不会离开本机。Wine 环境保存在 `~/.local/share/doubao-ime-linux/engine`，用户词库随之持久保存。
- 插件在 Fcitx5 加载时后台启动引擎，约 2 秒就绪，之后每个按键同步往返约 13–20 ms。引擎未就绪或异常时按键直接透传，并自动重启引擎。
- 带 Shift 的标点（！？：（）《》等）由插件转换，因为原厂引擎收不到 Shift 状态；其余按键行为均来自原厂引擎。

细节和已查明的引擎行为见 [docs/engine.md](docs/engine.md)。

## 构建与安装

需要：Ubuntu 22.04 x86_64、Fcitx5、`bubblewrap`，以及 `libfcitx5core-dev`、`fcitx5-modules-dev`、`cmake`。

1. **工具链。** Wine 11.0、Xvfb、MinGW-w64 和 innoextract 1.10-dev 的官方来源与 SHA-256 记录在 [toolbox/toolchain.lock.json](toolbox/toolchain.lock.json)，按 [toolbox/README.md](toolbox/README.md) 放到 `.tools/reverse/`。
2. **原厂引擎。** 下载官网公开的 Windows 安装包并解包（不运行安装器）：

   ```bash
   python3 scripts/download_official_samples.py windows
   .tools/reverse/wine/usr/bin/innoextract -d local-samples/windows/payload local-samples/windows/DoubaoIME_Installer_0.9.2.7_release.exe
   ```

   解包后应有 `local-samples/windows/payload/app/versions/v0.9.2.7/ImeService.exe`。
3. **插件。**

   ```bash
   M=$PWD/.tools/reverse/mingw/usr
   cmake -S fcitx5 -B fcitx5/build -DCMAKE_INSTALL_PREFIX=/usr -DDOUBAO_MINGW_CC=$M/bin/x86_64-w64-mingw32-gcc-10-posix
   PATH=$M/bin:$PATH LD_LIBRARY_PATH=$M/lib/x86_64-linux-gnu cmake --build fcitx5/build
   (cd fcitx5/build && cpack) && sudo dpkg -i fcitx5/build/fcitx5-doubao_*.deb
   ```

4. **路径配置。** 引擎宿主默认在 `~/projects/software/doubao-ime-linux` 下找工具链和原厂文件。位置不同时写入 `~/.config/doubao-ime-linux/engine.env`：

   ```sh
   DOUBAO_IME_ROOT=/path/to/doubao-ime-linux
   # 也可分别指定 DOUBAO_WINE_TOOLS、DOUBAO_PAYLOAD、DOUBAO_ENGINE_VERSION、DOUBAO_ENGINE_STATE
   ```

5. 重启 Fcitx5（`fcitx5 -r -d`），在输入法列表中加入“豆包拼音”。GNOME Wayland 下若登录后仍是 IBus，见 [docs/engine.md](docs/engine.md#桌面环境) 的环境变量说明。

卸载：`sudo apt remove fcitx5-doubao`，再删除 `~/.local/share/doubao-ime-linux`。

## 语音

语音和 AI 整理使用 fcitx5-vinput（右 Alt 开始 / 结束，右 Shift 打开菜单切换“豆包整理”场景）。Ubuntu 22.04 需从源码构建，兼容补丁已提交上游 [fcitx5-vinput#804](https://github.com/fcitx5-vinput/fcitx5-vinput/pull/804)。

## 历史

早期还尝试过在 Wine 中运行整个原厂客户端（包括语音）并分别接入 IBus / Fcitx，因维护成本高已放弃，相关实验不包含在本仓库中。

## 协作

提交遵循 [Conventional Commits](CONTRIBUTING.md)。未决事项见 [TODO.md](TODO.md)。

## 许可证

本项目代码以 [GPL-2.0-or-later](LICENSE) 发布。许可证只覆盖本仓库自己编写的代码；豆包输入法原厂程序与资源归其权利人所有，不在本许可范围内，也不随本项目分发。
