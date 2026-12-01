# 原厂拼音引擎：接入方式与已查明的行为

以下结论针对 Windows 1.0.0.23 的 `ImeService.exe`，在 Ubuntu 22.04 + Wine 11.0 上实测（2026-12-01），与此前使用的 0.9.2.7 逐项对比过，不同之处单独注明。其他版本需重新核对。

## 宿主协议

`host/doubao-engine-host` 启动沙箱，就绪后输出一行 `{"version":1,"event":"ready"}`，之后每行一个请求：

| 请求 | 作用 |
| --- | --- |
| `<id> FOCUS` | 清空组合并进入焦点（`RpcPipe_FocusIn`） |
| `<id> KEY <vk> 0` | 发送一个 Windows 虚拟键（`RpcPipe_KeyDown`），返回快照 |
| `<id> SELECT <i>` | 上屏完整候选列表中的第 i 个（从 0 起），返回快照，见“翻页与选词” |
| `<id> RESET` | 发送 Esc，丢弃当前组合 |
| `<id> READ` | 只读取快照 |
| `<id> QUIT` | 离开焦点并退出，无回复 |

快照为单行 JSON：`key_result`、`preedit`、`candidates_text`（换行分隔的完整候选列表）、`selected`（全局高亮下标）、`commit`（读取一次即被消费）。桥接源码为 `host/engine-bridge.c`，原厂命名管道为 `\\.\pipe\ObricIme\oime-server`，接口签名为本项目实测得出。1.0.0.23 的 `rpc.dll` 与 0.9.2.7 相比只多一个 C++ 导出，桥接用到的接口和管道名都没有变化。

`key_result`：0 未处理（应透传）、1 已处理/组合中、2 取消、3 上屏。

## Wine 兼容：词库目录的 DOS 设备别名

1.0.0.23 启动时用 `DefineDosDeviceW` 给系统词库（`files\data\dict`）、用户词库（`%APPDATA%\DoubaoIme\dict`）和 `%APPDATA%\DoubaoIme\EngineSync` 各起一个别名 `DoubaoImeDict-<随机 GUID>`，之后经 `\\.\<别名>\...` 打开这些目录；别名打不开就初始化失败并退出，管道不会出现。这正是此前桥接一直等不到就绪的原因。

Wine 11 的 `DefineDosDeviceW` 只在对象管理器里建立符号链接，而它的文件路径解析只认 `$WINEPREFIX/dosdevices/<名字>` 这个 Unix 符号链接，所以别名在 Wine 下永远打不开（旧版 Wine 的 `DefineDosDeviceW` 会建这个符号链接）。处理方式：

- `host/service-launcher.c`：挂起启动 `ImeService.exe`，在加载器完成、入口点尚未执行时注入 `alias-shim.dll`，再恢复运行；退出码与服务一致。
- `host/alias-shim.c`：只替换服务主程序对 `DefineDosDeviceW` 的导入。原函数照常调用，成功后把 `add <名字> <Unix 目标路径>`（或删除时的 `del <名字>`）写入沙箱内的 FIFO `/tmp/doubao-alias`，并等到别名可以打开再返回。
- 宿主脚本在沙箱里读取该 FIFO，创建 `prefix/dosdevices/<小写名字>` 符号链接，名字记在 `prefix/.doubao-aliases`，下次启动时先清理。

对 0.9.2.7 这套机制不起作用也无副作用，同一个宿主可以运行两个版本。

## 按键行为

1.0.0.23 与 0.9.2.7 的按键行为相同（同一套用例逐键比对）：

- 无组合时，`,` `.` `;` `[` `]` `\` `'` `` ` `` 由引擎转为中文标点（，。；【】、‘·）；`-` `=` `/` 原样透传。
- 组合中按 `,` 或 `;` 先上屏首选再接中文标点。
- 数字键按当前页选词；空格上屏首选；回车上屏原始字母；Esc 取消（`key_result` 为 2）；退格删一个字母。
- 组合中 `.` `]` `=` PgDn 向后翻页，`[` `-` PgUp 以及非首页上的 `,` 向前翻页；上下键按页移动、左右键逐个移动高亮。
- 单引号手动分隔音节。
- 候选中含 emoji、颜文字和 ⑩ 等符号，两版相同。
- **Shift 状态不生效**：`RpcPipe_KeyDown` 不读取修饰键，Shift+字母得到小写拼音。Shift+1 在 0.9.2.7 上屏“1”，在 1.0.0.23 被透传。插件自行处理带 Shift 的标点和大写字母，也不会在无组合时把数字键交给引擎，所以这一差异不影响使用。

## 翻页与选词

引擎的页最多 6 个候选，但常常更少，页的大小只能从引擎的翻页结果得知：

- 含颜文字、英文短语等较宽候选的页更短，例如 nihao 首页 5 个、woaini 首页 4 个；后续页也可能变短（haha 第 2 页只有 3 个）。页大小与虚拟屏幕尺寸无关，按字符宽度建模只能对上约 96%。
- 翻页后 `selected` 正好落在新页第一个候选上。
- 数字超出当前页时，引擎把它当作输入的字母（组合变成 `ni'hao'6`）；退格能把组合和候选完全恢复，但也会回到第一页。
- 个别候选在页内却无法用数字选中（woaini 首页数字只能选前 3 个，PgDn 却跳到第 5 个），只能用左右键高亮后按空格上屏。
- 翻页之后，在候选列表改变前，`,` 用来向前翻页而不再上屏；在本次组合结束前，回车上屏高亮的候选而不是字母。所以不能为了测量页大小而在打字时悄悄翻页（这样做还会让每键延迟从约 12 ms 升到约 33 ms）。
- PgDn 本身约 58 ms，其余按键 3–20 ms。

因此插件自己每页显示 6 个候选，翻页和左右移动只改变显示，不经过引擎；选词时用 `SELECT` 按候选在完整列表中的下标上屏。桥接先在引擎首页试数字，不行就翻到候选所在的页再试，最后才用方向键高亮后按空格。插件也按上面的规则处理翻页后的 `,` 和回车。首页选词约 10 ms，后面页上的候选约 100–200 ms。

## 延迟

稳定后每键中位数约 13 ms，95% 在 19 ms 以内（630 键连续输入；0.9.2.7 为 17 ms / 22 ms）；插件经 D-Bus 端到端约 20 ms。启动后的头一两个键需 0.2–1.1 s 加载词库，插件在就绪时先发几个键预热。首次初始化 Wine 环境约 7 s，之后启动约 2.5 s 就绪。个别组合偶有约 100–280 ms 的停顿。联网与断网无差别。

## 用户词库

- 位置：`%APPDATA%\DoubaoIme\dict\`。1.0.0.23 有 7 个固定大小的 `.dat` 文件（`usr.dat`、`usr_bigram.dat`、`usr_history_bigram.dat`、`usr_enhance.dat`、`usr_url.dat`、`usr_emailaddress.dat`、`asr_user_ner_dict.dat`）和一个 `engine_storage.leveldb` 目录；0.9.2.7 另有 `common_phrase_dict.dat`。
- **每 50 次选词或上屏自动保存一次**（1.0.0.23 连续 110 次选词，恰在第 50、100 次后写入）；首次保存时创建全部 `.dat` 文件。运行期间的学习立即生效，两次保存之间的部分只在内存中。
- 正常退出不会补存，重启最多丢失最近 49 次选词，与原版一致。
- 少于 50 次选词的测试无法观察到保存。
- 从 0.9.2.7 升级时沿用原有引擎数据即可：在 0.9.2.7 中选了 50 次的词，在 1.0.0.23 中从默认第 4 位升到第 2 位（0.9.2.7 中为第 1 位），说明旧词频被读入但权重有差异；退回 0.9.2.7 仍可使用。

## 引擎数据目录

- Wine 环境首次初始化若被中断会无法再启动。宿主在初始化成功后写入 `prefix/.doubao-initialized`，缺少该标记时重建。
- 原厂崩溃上报组件（parfait）在 Wine 下每次启动写入约 3 个 90 MB 的转储，宿主每次启动前清空并将目录设为只读。
- 设置保存在 `%APPDATA%\DoubaoIme\conf\config.json`（双拼方案、模糊音、云候选、翻页键等），可作为日后设置界面的读写对象。1.0.0.23 的配置为 `schemaVersion` 16，默认翻页键为逗号句号、减号等号和方括号。
- 退出时宿主先设置原厂的 `Local\DoubaoIme_ExitEvent`（`host/signal_exit.c`），再结束 Wine。
- 1.0.0.23 增加了账号 SDK、WebView2 和超级互传运行时；在断网沙箱里它们只记录错误，不影响拼音。

## 桌面环境

Ubuntu GNOME Wayland 下，`im-config` 的选择不一定生效：`gnome-session` 会把为空的 `QT_IM_MODULE`、`XMODIFIERS` 填成 IBus，`im-launch` 发现与 `~/.xinputrc` 不一致便不启动 Fcitx5。可靠做法：

- `~/.config/environment.d/90-input-method.conf` 写入 `GTK_IM_MODULE=fcitx`、`QT_IM_MODULE=fcitx`、`XMODIFIERS=@im=fcitx`；
- 在 `~/.profile` 中为 Wayland 会话导出同样三个变量；
- 将 `/usr/share/applications/org.fcitx.Fcitx5.desktop` 复制到 `~/.config/autostart/`。

Fcitx5 的左 Shift 默认是“临时切换到英文”，右 Shift 被 vinput 用作菜单键，因此插件不处理单独的 Shift。

## 版本迁移

- 官网下载接口（`https://shurufa.doubao.com/api/v1/app/download_url?platform=windows`）在 2026-12-01 返回的已是 1.1.1.12（2026-11-23 发布）。1.0.0.23 的安装包仍在同一 CDN 路径上，`install.sh` 固定使用它，SHA-256 为重新下载后计算所得，MD5 与 CDN 的 ETag 一致。
- 1.1.1.12 不再需要上述别名处理，桥接能就绪，候选、选词和上屏都正常，但 `RpcPipe_GetCompTextUtf8` 始终返回空串，插件因此显示不出拼音组合。1.1.1.12 的 `rpc.dll` 新增了 V2 / 流式上屏和 Epoch 焦点等一组接口，组合文本可能改由这些接口提供，需要另行分析。
- 1.1.1.12 的 `rpc.dll` 会留下一个后台线程，桥接因此退出时不再卸载 `rpc.dll`，否则进程会在已卸载的代码里崩溃。
