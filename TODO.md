# 待办

- [ ] 候选框外观接近原厂皮肤（Fcitx5 classicui 主题）。原厂翻页后展开为每行 6 格的网格、宽候选占多格，若要还原这种版式需要自绘候选窗口，并在桥接中按原厂字体测量候选宽度。
- [ ] 支持 Debian 12 等其他发行版（Wine 包、依赖包名、Fcitx5 版本）；Ubuntu 22.04、24.04 已由 CI 覆盖。
- [ ] IBus 前端：复用宿主协议，GNOME 默认环境下无需切换框架。
- [ ] 账号登录、词库同步、超级互传：逐项确认原厂流程与网络边界后再接入。
- [ ] 两处上游改动已合入、尚未发版，目前按固定提交使用；发版后换回正式版本：
  - fcitx5-vinput [PR #804](https://github.com/fcitx5-vinput/fcitx5-vinput/pull/804)：Fcitx5 5.0.20 才有数字选词接口，补丁让 22.04 的 5.0.14 也能正常选词。最新正式版 v2.4.2 不含它，发版后 `--with-voice` 和 README 的语音安装说明改用正式版源码包。
  - innoextract [PR #210](https://github.com/dscho/innoextract/pull/210)：1.10 才支持 Inno Setup 6.7，Ubuntu 只到 1.8，`install.sh` 现在编译固定提交 `376a13e`。1.10 正式发布后改用发行版的包，去掉源码编译。
