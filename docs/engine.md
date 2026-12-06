# 原厂拼音引擎：接入方式与已查明的行为

以下结论针对 Windows 1.0.0.23 的 `ImeService.exe`，在 Ubuntu 22.04 + Wine 11.0 上实测（2026-12-01），与此前使用的 0.9.2.7 逐项对比过，不同之处单独注明。现在固定的 1.1.1.12 与 1.0.0.23 的差别见“版本迁移”，其余结论在 1.1.1.12 上同样成立。

## 宿主协议

`host/doubao-engine-host` 启动沙箱，就绪后输出一行 `{"version":1,"event":"ready"}`，之后每行一个请求：

| 请求 | 作用 |
| --- | --- |
| `<id> FOCUS` | 清空组合并进入焦点（`RpcPipe_FocusIn`） |
| `<id> KEY <vk> 0` | 发送一个 Windows 虚拟键（`RpcPipe_KeyEvent`），返回快照 |
| `<id> SELECT <i>` | 上屏完整候选列表中的第 i 个（从 0 起），返回快照，见“翻页与选词” |
| `<id> RESET` | 发送 Esc，丢弃当前组合 |
| `<id> READ` | 只读取快照 |
| `<id> SETTINGS <补丁 JSON>` | 经原厂设置管道修改运行中服务的设置，回复 `ok` 和 `settings_status`（0 为成功），见“设置” |
| `<id> QUIT` | 离开焦点并退出，无回复 |

快照为单行 JSON：`key_result`、`preedit`、`candidates_text`（换行分隔的完整候选列表）、`selected`（全局高亮下标）、`commit`（读取一次即被消费）。桥接源码为 `host/engine-bridge.c`，原厂命名管道为 `\\.\pipe\ObricIme\oime-server`，接口签名为本项目实测得出。1.0.0.23 的 `rpc.dll` 与 0.9.2.7 相比只多一个 C++ 导出，桥接用到的接口和管道名都没有变化。

按键经 `RpcPipe_KeyEvent` 发送，它的回复里带有发完这个键之后的组合文本、光标和上屏文本；`rpc.dll` 没有这个导出时退回 `RpcPipe_KeyDown`。上屏文本由回复取走后，`RpcPipe_GetCommitTextUtf8` 就是空的（两个版本相同），所以快照里的 `commit` 来自按键回复。组合文本在 1.0.0.23 上仍可由 `RpcPipe_GetCompTextUtf8` 读到，1.1.1.12 只在按键回复里给出（见“版本迁移”）；桥接优先用读取接口，为空时用最近一次按键回复。

`key_result`：0 未处理（应透传）、1 已处理/组合中、2 取消、3 上屏。

## Wine 兼容：词库目录的 DOS 设备别名

1.0.0.23 启动时用 `DefineDosDeviceW` 给系统词库（`files\data\dict`）、用户词库（`%APPDATA%\DoubaoIme\dict`）和 `%APPDATA%\DoubaoIme\EngineSync` 各起一个别名 `DoubaoImeDict-<随机 GUID>`，之后经 `\\.\<别名>\...` 打开这些目录；别名打不开就初始化失败并退出，管道不会出现。这正是此前桥接一直等不到就绪的原因。

Wine 11 的 `DefineDosDeviceW` 只在对象管理器里建立符号链接，而它的文件路径解析只认 `$WINEPREFIX/dosdevices/<名字>` 这个 Unix 符号链接，所以别名在 Wine 下永远打不开（旧版 Wine 的 `DefineDosDeviceW` 会建这个符号链接）。处理方式：

- `host/service-launcher.c`：挂起启动 `ImeService.exe`，在加载器完成、入口点尚未执行时注入 `alias-shim.dll`，再恢复运行；退出码与服务一致。
- `host/alias-shim.c`：只替换服务主程序对 `DefineDosDeviceW` 的导入。原函数照常调用，成功后把 `add <名字> <Unix 目标路径>`（或删除时的 `del <名字>`）写入沙箱内的 FIFO `/tmp/doubao-alias`，并等到别名可以打开再返回。
- 宿主脚本在沙箱里读取该 FIFO，创建 `prefix/dosdevices/<小写名字>` 符号链接，名字记在 `prefix/.doubao-aliases`，下次启动时先清理。

对 0.9.2.7 这套机制不起作用也无副作用，同一个宿主可以运行两个版本。

这是 Wine 的缺陷，Wine 自带的 `subst` 同样受影响（`subst Q: C:\windows` 之后打不开 `Q:\` 下的文件），11.0 和 11.20 都能复现。上游报告为 [Wine bug 60888](https://bugs.winehq.org/show_bug.cgi?id=60888)，本项目在其中补充了命名别名的情况和复现程序；同类问题还有 [bug 60620](https://bugs.winehq.org/show_bug.cgi?id=60620)（`\??\GLOBALROOT`）。Wine 修复后，新版 Wine 上可以不再注入 `alias-shim.dll`。

## 按键行为

1.0.0.23 与 0.9.2.7 的按键行为相同（同一套用例逐键比对）：

- 无组合时，`,` `.` `;` `[` `]` `\` `'` `` ` `` 由引擎转为中文标点（，。；【】、‘·）；`-` `=` `/` 原样透传。
- 组合中按 `,` 或 `;` 先上屏首选再接中文标点。
- 数字键按当前页选词；空格上屏首选；回车上屏原始字母；Esc 取消（`key_result` 为 2）；退格删一个字母。
- 组合中 `.` `]` `=` PgDn 向后翻页，`[` `-` PgUp 以及非首页上的 `,` 向前翻页；上下键按页移动、左右键逐个移动高亮。
- 单引号手动分隔音节。
- 候选中含 emoji、颜文字和 ⑩ 等符号，两版相同。
- **Shift 状态不生效**：`RpcPipe_KeyEvent` 和 `RpcPipe_KeyDown` 都不读取修饰键，Shift+字母得到小写拼音。Shift+1 在 0.9.2.7 上屏“1”，在 1.0.0.23 被透传。插件自行处理带 Shift 的标点和大写字母，也不会在无组合时把数字键交给引擎，所以这一差异不影响使用。

## 翻页与选词

原厂候选窗口画在沙箱内看不见的虚拟屏幕上，截图可以看到它的版式，页的划分由此而来：

- 平时是一行横条；翻页后展开成每行 6 格的网格，高亮的那一行就是当前页，数字标在这一行上。每个候选按显示宽度占 1 格或几格：三字词占 1 格，四字词占 2 格，颜文字和英文短语占 2–3 格。一行放满 6 格为一页，所以 nihao 首页 5 个、woaini 首页 4 个、haha 第 2 页是 3 个四字词。按“6 格一行、宽候选占多格”估算，与 50 个词 280 页的实测有 278 页一致，剩下 2 页差在字体宽度上（拉丁字母和缺字形的生僻字）。
- 横条的宽度是固定的，右端还有展开和设置按钮，放不下的首页候选会被截掉，数字只对横条上看得见的候选有效。woaini 首页实际是 我爱你、🤟、颜文字、我带你 四个，横条只显示前三个，所以按 4 被当作输入；展开网格后它标为 4。左右键在横条末尾时，先把高亮移到展开按钮上（`selected` 不变），再按一次才展开网格。
- 页的宽度取决于沙箱里的字体。Wine 下颜文字里的假名和部分符号显示为方框，与 Windows 上的实际宽度可能不同，所以页的划分不一定与 Windows 完全相同。
- 翻页后 `selected` 正好落在新页第一个候选上。
- 数字超出当前页时，引擎把它当作输入的字母（组合变成 `ni'hao'6`）；退格能把组合和候选完全恢复，但也会回到第一页。
- 翻页之后，在候选列表改变前，`,` 用来向前翻页而不再上屏；在本次组合结束前，回车上屏高亮的候选而不是字母。所以不能为了测量页大小而在打字时悄悄翻页（这样做还会让每键延迟从约 12 ms 升到约 33 ms）。
- PgDn 本身约 58 ms，其余按键 3–20 ms。

Fcitx 的候选框是一行列表，没有网格，也就没有“占几格”的依据，照搬原厂的分页反而显得忽多忽少；而精确的分页要么靠引擎翻页得知（代价见上），要么按原厂字体测量每个候选的宽度。因此插件自己每页显示 6 个候选，翻页和左右移动只改变显示，不经过引擎；选词时用 `SELECT` 按候选在完整列表中的下标上屏。桥接先在引擎首页试数字，不行就翻到候选所在的页再试，最后才用方向键高亮后按空格。插件也按上面的规则处理翻页后的 `,` 和回车。首页选词约 10 ms，后面页上的候选约 100–200 ms。

## 延迟

稳定后每键中位数约 13 ms，95% 在 19 ms 以内（630 键连续输入；0.9.2.7 为 17 ms / 22 ms）；插件经 D-Bus 端到端约 20 ms。启动后的头一两个键需 0.2–1.1 s 加载词库，插件在就绪时先发几个键预热。首次初始化 Wine 环境约 12 s，之后启动约 2 s 就绪。个别组合偶有约 100–280 ms 的停顿。联网与断网无差别。

## 用户词库

- 位置：`%APPDATA%\DoubaoIme\dict\`。1.0.0.23 有 7 个固定大小的 `.dat` 文件（`usr.dat`、`usr_bigram.dat`、`usr_history_bigram.dat`、`usr_enhance.dat`、`usr_url.dat`、`usr_emailaddress.dat`、`asr_user_ner_dict.dat`）和一个 `engine_storage.leveldb` 目录；0.9.2.7 另有 `common_phrase_dict.dat`。
- **每 50 次选词或上屏自动保存一次**（1.0.0.23 连续 110 次选词，恰在第 50、100 次后写入）；首次保存时创建全部 `.dat` 文件。运行期间的学习立即生效，两次保存之间的部分只在内存中。
- 正常退出不会补存，重启最多丢失最近 49 次选词，与原版一致。
- 少于 50 次选词的测试无法观察到保存。
- 从 0.9.2.7 升级时沿用原有引擎数据即可：在 0.9.2.7 中选了 50 次的词，在 1.0.0.23 中从默认第 4 位升到第 2 位（0.9.2.7 中为第 1 位），说明旧词频被读入但权重有差异；退回 0.9.2.7 仍可使用。

## 引擎数据目录

- Wine 新建环境时立即写入 `.update-timestamp`，注册表却只在内存里，每 30 秒或 `wineserver` 退出时才写盘。在这之前被强制结束（Fcitx5 崩溃、注销等）的环境没有注册表，Wine 也不会再重做初始化，之后每次启动都卡在第一个请求上。因此宿主先单独运行 `wineboot -u`，再用 `wineserver -k` 让它保存并退出，然后才写 `prefix/.doubao-initialized` 并启动服务。缺少标记的环境还没有用户数据，直接重建；有标记但注册表缺少 Wine 默认项的旧环境（旧版宿主在服务就绪时就写标记），删掉 `.update-timestamp` 让 Wine 原地重做初始化，用户词库保留。
- 原厂崩溃上报组件（parfait）在 Wine 下每次启动写入约 3 个 90 MB 的转储，宿主每次启动前清空并将目录设为只读。
- 设置保存在 `%APPDATA%\DoubaoIme\conf\config.json`，见下面的“设置”。
- 退出时宿主先设置原厂的 `Local\DoubaoIme_ExitEvent`（`host/signal_exit.c`），再结束 Wine。0.9.2.7 收到它会退出；1.0.0.23 既不退出也不保存用户词库，所以宿主只等 1 秒，整个退出约 1.4 秒（此前等满 10 秒，插件 3 秒后就强行结束了）。
- 1.0.0.23 增加了账号 SDK、WebView2 和超级互传运行时；在断网沙箱里它们只记录错误，不影响拼音。

## 设置

原厂设置程序经命名管道 `\\.\pipe\DoubaoIme\settings-rpc` 修改运行中服务的设置（0.9.2.7、1.0.0.23 的服务里也有这个管道名，未在这两版上实测）。每个请求单独连接，来回各一条消息：4 字节小端长度，接着是 UTF-8 JSON。修改设置的请求是 `{"version":1,"requestId":"…","method":"settings.update","payload":{"patch":{"keyboard":{…}}}}`，补丁只需包含要改的项；回复 `{"ok":true,"payload":{"snapshot":{…}}}` 带回全部设置，失败时 `ok` 为 false，`error` 里有 `code` 和 `message`。服务随即按新设置工作，并自己把改动写入 `config.json`。读取全部设置用 `settings.get`。每次修改约 4 ms。

原厂设置程序修改 Emoji、颜文字推荐时同时写入 `hasUserModifiedEmojiRecommendation`、`hasUserModifiedKaomojiRecommendation` 为 true，修改模糊音时同时写入 `fuzzyFlagsMark: true`，表示这是用户的选择；插件照做。

Fcitx5 设置里的“豆包拼音”页（插件 `fcitx5/src/config.h`）保存到 `~/.config/fcitx5/conf/doubao.conf`。保存后插件经桥接（宿主协议的 `<id> SETTINGS <补丁 JSON>`）把这些项发给运行中的服务，不重启引擎；同时写到 `~/.config/doubao-ime-linux/engine-settings.json`，宿主每次启动服务前把它合并进 `config.json`，所以引擎重启或尚未就绪时设置也不会丢。全新安装时 `config.json` 尚不存在，宿主只写入这几项，服务对其余项使用默认值，第一次启动就按设置工作。

设置窗口 `doubao-ime-settings`（源码 `settings/`）不保存自己的一份设置：豆包拼音的选项、vinput 的语音模式与快捷键、候选字大小都经 Fcitx5 的 D-Bus 接口 `org.fcitx.Fcitx.Controller1` 的 `GetConfig` / `SetConfig` 读写，和 Fcitx5 配置工具是同一份；vinput 的场景（“豆包整理”）和麦克风经 `vinput scene use`、`vinput device use` 修改，vinput 每次识别结束时重新读取场景。窗口回到前台时重新读取，所以在别处改过的设置会显示出来。恢复用户词库时，窗口先备份当前词库，把选中的备份放到 `~/.config/doubao-ime-linux/restore-dict.tar.gz`，再让 Fcitx5 重新载入插件设置；插件发现这个文件就重启引擎，宿主在服务启动前换入词库并删除该文件，服务运行中不会碰它的文件。

繁体是例外：`defaultTraditional` 经管道写入后，服务照常保存到 `config.json`，但正在运行的服务仍输出简体，`FocusOut` / `FocusIn`、`DeActivate` 之后也不变，重启后才输出繁体。所以只有繁体改变时插件才重启引擎（约 2 秒）。服务拒绝补丁或管道不通时，插件同样退回到重启引擎。

| 设置 | `config.json` 的 `keyboard` 项 | 实测 |
| --- | --- | --- |
| 输入方案 | `keyboardType_v3`：`pinyin` / `shuangpin` / `wubi`；双拼另设 `shuangpinScheme_v3`：`xiaohe` / `ziranma`；五笔另设 `wubiScheme`：`86` | 小鹤 nihc、自然码 nihk 得“你好”；五笔 wqiy 得“你”。旧的 `keyboardType` 不起作用 |
| 模糊音 | `enableFuzzy`，`fuzzyFlags` 按位：z/zh 1、c/ch 2、s/sh 4、l/n 8、f/h 16、r/l 32、an/ang 64、en/eng 128、in/ing 256、ian/iang 512、uan/uang 1024、un/ong 2048、hui/fei 4096、huang/wang 8192、eng/ong 16384；默认 455，但默认不启用 | z/zh 打开后 zi 出现“只、之”；l/n 打开后 lan 出现“男” |
| 智能模糊音 | `enableSmartFuzzy`，默认开 | |
| 翻页键 | `turnPageKeys`：`comma_period`、`minus_equal`、`brackets`，默认三组都有 | 去掉 `comma_period` 后，组合中 `.` `,` 上屏首选并接“。”“，” |
| Emoji 推荐 | `enableEmoji`，默认开 | 关闭后 haha 不再出现 😃 🐸，xiao 不再出现 😁 |
| 颜文字推荐 | `enableKaomoji`，默认开 | 关闭后 woaini 不再出现“I Love You..〆(・∀・＊)” |
| 繁体 | `defaultTraditional`，只在服务启动时生效 | guojia 得“國家” |

以上各项经管道修改都立即生效（繁体除外），在 1.1.1.12 上逐项实测；写进 `config.json` 后启动服务同样生效。插件自己处理翻页（见“翻页与选词”），所以同样按这几项决定哪些标点用来翻页。

## 桌面环境

Ubuntu GNOME Wayland 下，`im-config` 的选择不一定生效：`gnome-session` 会把为空的 `QT_IM_MODULE`、`XMODIFIERS` 填成 IBus，`im-launch` 发现与 `~/.xinputrc` 不一致便不启动 Fcitx5。可靠做法是：

- `~/.config/environment.d/90-input-method.conf` 写入 `GTK_IM_MODULE=fcitx`、`QT_IM_MODULE=fcitx`、`XMODIFIERS=@im=fcitx`、`SDL_IM_MODULE=fcitx`、`GLFW_IM_MODULE=ibus`；
- 在 `~/.profile` 中为 Wayland 会话导出同样三个变量；
- 将 `/usr/share/applications/org.fcitx.Fcitx5.desktop` 复制到 `~/.config/autostart/`。

`install.sh` 在 GNOME 会话里自动完成这些（`--desktop-setup` 只做这一步）。它只补缺失的变量：已有的同名变量值不同时只提示、不覆盖；改动的文件都留在旁边做备份，并把改动记录在 `~/.config/doubao-ime-linux/desktop-changes` 里。`./install.sh --desktop-setup --revert`（`--uninstall` 也会调用）按记录还原；如果文件在安装之后被手工改过，就保留不动并给出备份位置。已经不是 Fcitx5 的机器、或不是 GNOME 的桌面，这一步不改任何文件。

Fcitx5 的左 Shift 默认是“临时切换到英文”，右 Shift 被 vinput 用作菜单键，因此插件不处理单独的 Shift。

## 版本迁移

- 官网下载接口（`https://shurufa.doubao.com/api/v1/app/download_url?platform=windows`）在 2026-12-01 返回的是 1.1.1.12（2026-11-23 发布）。`install.sh` 固定使用它，安装包的 SHA-256 为下载后计算所得，MD5 与 CDN 的 ETag 一致；1.0.0.23 的安装包仍在同一 CDN 路径上。
- 1.1.1.12 不再需要上述别名处理。它的 `RpcPipe_GetCompTextUtf8` 始终返回空串，组合文本只出现在 `RpcPipe_KeyEvent` 的回复里（原厂 Windows 前端同样用这个接口）。早先桥接用 `RpcPipe_KeyDown`，候选、选词和上屏正常，却显示不出拼音组合。改用 `RpcPipe_KeyEvent` 后，同一组 24 个用例、147 个键（空格、数字选词、翻页、超出当前页的数字、退格、Esc、回车、`SELECT`、标点）在 1.0.0.23 和 1.1.1.12 上逐键结果完全相同，每键中位数都约为 11 ms。1.1.1.12 的 `rpc.dll` 还新增了 V2 / 流式上屏和 Epoch 焦点等接口，桥接没有使用。
- 1.1.1.12 沿用 1.0.0.23 的用户词库：在 1.0.0.23 中选词超过保存门槛后，1.1.1.12 打开同一个 Wine 环境时候选顺序与 1.0.0.23 重启后完全相同；1.1.1.12 同样每 50 次选词保存一次，文件名和大小不变；之后退回 1.0.0.23 也能读到 1.1.1.12 学到的顺序。启动约 2.4 秒就绪，退出约 1.2 秒，与 1.0.0.23 相同。
- 宿主仍会注入 `alias-shim.dll`，1.1.1.12 不再调用 `DefineDosDeviceW`，注入不起作用也无副作用。
- 1.1.1.12 的 `rpc.dll` 会留下一个后台线程，桥接因此退出时不再卸载 `rpc.dll`，否则进程会在已卸载的代码里崩溃。
