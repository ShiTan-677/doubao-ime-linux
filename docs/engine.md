# 原厂拼音引擎：接入方式与已查明的行为

以下结论针对 Windows 0.9.2.7 的 `ImeService.exe`，在 Ubuntu 22.04 + Wine 11.0 上实测（2026-12-01）。其他版本需重新核对。

## 宿主协议

`host/doubao-engine-host` 启动沙箱，就绪后输出一行 `{"version":1,"event":"ready"}`，之后每行一个请求：

| 请求 | 作用 |
| --- | --- |
| `<id> FOCUS` | 清空组合并进入焦点（`RpcPipe_FocusIn`） |
| `<id> KEY <vk> 0` | 发送一个 Windows 虚拟键（`RpcPipe_KeyDown`），返回快照 |
| `<id> RESET` | 发送 Esc，丢弃当前组合 |
| `<id> READ` | 只读取快照 |
| `<id> QUIT` | 离开焦点并退出，无回复 |

快照为单行 JSON：`key_result`、`preedit`、`candidates_text`（换行分隔的完整候选列表）、`selected`（全局高亮下标）、`commit`（读取一次即被消费）。桥接源码为 `host/engine-bridge.c`，原厂命名管道为 `\\.\pipe\ObricIme\oime-server`，接口签名为本项目实测得出。

`key_result`：0 未处理（应透传）、1 已处理/组合中、2 取消、3 上屏。

## 按键行为

- `, . ; [ ] - = / \ '` 等未加 Shift 的标点由引擎转为中文标点；组合中按逗号会先上屏首选再接“，”。
- 数字键按当前页选词；空格上屏首选；回车上屏原始字母。
- 每页 6 个候选：`-` `=` 与 PgUp/PgDn 翻页，上下键按页移动、左右键逐个移动高亮。
- 单引号手动分隔音节。
- **Shift 状态不生效**：`RpcPipe_KeyDown` 不读取修饰键，Shift+1 得到“1”，Shift+字母得到小写拼音。插件因此自行处理带 Shift 的标点和大写字母。

## 延迟

稳定后每键约 13 ms（插件经 D-Bus 端到端约 20 ms）。启动后的头一两个键需 0.2–0.9 s 加载词库，插件在就绪时先发几个键预热。个别组合偶有约 190 ms 的停顿。联网与断网无差别。

## 用户词库

- 位置：`%APPDATA%\DoubaoIme\dict\`，共 8 个固定大小的文件（`usr.dat`、`usr_bigram.dat`、`usr_history_bigram.dat`、`usr_enhance.dat`、`common_phrase_dict.dat`、`usr_url.dat`、`usr_emailaddress.dat`、`asr_user_ner_dict.dat`）。
- **每 50 次选词或上屏自动保存一次**；首次保存时创建全部文件。运行期间的学习立即生效，两次保存之间的部分只在内存中。
- 正常退出不会补存，重启最多丢失最近 49 次选词，与原版一致。
- 少于 50 次选词的测试无法观察到保存。

## 引擎数据目录

- Wine 环境首次初始化若被中断会无法再启动。宿主在初始化成功后写入 `prefix/.doubao-initialized`，缺少该标记时重建。
- 原厂崩溃上报组件（parfait）在 Wine 下每次启动写入约 3 个 90 MB 的转储，宿主每次启动前清空并将目录设为只读。
- 设置保存在 `%APPDATA%\DoubaoIme\conf\config.json`（双拼方案、模糊音、云候选、翻页键等），可作为日后设置界面的读写对象。
- 退出时宿主先设置原厂的 `Local\DoubaoIme_ExitEvent`（`host/signal_exit.c`），再结束 Wine。

## 桌面环境

Ubuntu GNOME Wayland 下，`im-config` 的选择不一定生效：`gnome-session` 会把为空的 `QT_IM_MODULE`、`XMODIFIERS` 填成 IBus，`im-launch` 发现与 `~/.xinputrc` 不一致便不启动 Fcitx5。可靠做法：

- `~/.config/environment.d/90-input-method.conf` 写入 `GTK_IM_MODULE=fcitx`、`QT_IM_MODULE=fcitx`、`XMODIFIERS=@im=fcitx`；
- 在 `~/.profile` 中为 Wayland 会话导出同样三个变量；
- 将 `/usr/share/applications/org.fcitx.Fcitx5.desktop` 复制到 `~/.config/autostart/`。

Fcitx5 的左 Shift 默认是“临时切换到英文”，右 Shift 被 vinput 用作菜单键，因此插件不处理单独的 Shift。

## 版本迁移

官网 Windows 版本已到 1.0.0.23，用现有桥接无法就绪，通信接口需要重新核对。1.0.0.23 增加了账号 SDK 与 WebView2。
