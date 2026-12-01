# 工具链

`toolchain.lock.json` 记录构建和运行所需工具的官方来源、版本与 SHA-256，工具本体放在被忽略的 `.tools/reverse/`（或用 `RE_TOOLBOX_ROOT` 指向别处）。`fetch.py` 按锁记录下载并校验归档，不运行安装器；`run.py` 是统一启动入口。

本项目用到的条目：

| 条目 | 用途 | 位置 |
| --- | --- | --- |
| `wine-stable`、`wine-stable-amd64`（WineHQ 11.0, jammy） | 运行原厂引擎 | `.tools/reverse/wine/opt/wine-stable` |
| `xvfb`、`libxfont2` | 引擎沙箱内的虚拟显示 | `.tools/reverse/wine/usr/bin/Xvfb` |
| `gcc-mingw-w64-*`、`mingw-w64-*`、`binutils-mingw-w64-*` | 编译 `host/*.c` | `.tools/reverse/mingw/usr` |
| `innoextract`（1.10-dev，源码构建） | 解包 Inno Setup 6.7 安装器；Ubuntu 自带 1.8 不支持 | `.tools/reverse/wine/usr/bin/innoextract` |

`.deb` 归档用 `dpkg-deb -x` 解到对应目录，不安装到系统。锁中其余条目（Ghidra、JDK、JADX、REA 等）用于逆向分析，构建不需要。

这些都是 Ubuntu 22.04 x86_64 的构建；其他发行版需选择对应版本并重新验证。
