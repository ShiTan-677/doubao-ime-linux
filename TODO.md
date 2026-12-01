# 待办

- [ ] 迁移到官网最新 Windows 版本（1.0.0.23）：核对 `rpc.dll` 导出与命名管道，让桥接就绪，再对比候选质量与按键行为。
- [ ] 设置界面：读写原厂 `config.json`（双拼方案、模糊音、云候选、翻页键），改动后重启引擎生效；之后评估原厂 `settings-rpc` 接口。
- [ ] 候选框外观接近原厂皮肤（Fcitx5 classicui 主题）。
- [ ] 一键安装：按 `toolbox/toolchain.lock.json` 下载并校验 Wine / Xvfb / innoextract，取得官网安装包并解包，路径写入 `engine.env`。
- [ ] 打包时不依赖开发机的 MinGW：预编译两个 Windows 小工具或在 CI 中构建。
- [ ] IBus 前端：复用宿主协议，GNOME 默认环境下无需切换框架。
- [ ] 账号登录、词库同步、超级互传：逐项确认原厂流程与网络边界后再接入。
