# PotPlayer 字幕下载

本项目提供 PotPlayer 字幕搜索下载插件及安装器。插件通过已部署的 HTTP 服务获取字幕列表和下载内容，服务地址可在安装器中配置。

- 从播放器右键一级菜单进入“搜索在线字幕…”。
- 输入片名或编号，点击搜索后展示可下载的语言与版本。
- 显示搜索进度、空结果、网络错误和部分结果状态。
- 选中列表项后使用播放器原生操作下载或加载字幕。
- 安装器检测本机 64 位 PotPlayer，并提供服务地址设置及卸载入口。

## PotPlayer 版本

当前适配基准为 **PotPlayer 1.7.23172（Windows 64 位）**，播放器入口程序为 `PotPlayerMini64.exe`。搜索窗口与菜单集成基于此版本开发和调试，其他版本的兼容性待验证。

可在播放器的“关于 PotPlayer”窗口查看版本。本次核对的核心文件 `PotPlayer64.dll` 文件版本为 `1.7.23172.0`。

## 安装

从 Releases 下载 `PotPlayer-Subtitle-Download-Setup-1.0.1.exe`，关闭播放器后运行，确认播放器位置，使用预填的字幕服务地址完成安装。安装完成后正常启动 PotPlayer。

当前安装包为预发布版。已完成源码编译与安装资源校验，交互安装流程待验证。

默认服务地址为 `http://45.38.190.187:18761`，指向已部署的字幕搜索服务。播放器通过该服务搜索和下载字幕。从 1.0.0 升级时，可在安装器中将原来的本机地址改为上述地址。

## 构建

插件和安装器使用 C++17、Win32、PowerShell 及 MinGW-w64。准备可运行的 64 位 `g++`、`windres` 和 Windows 自带的 `makecab.exe`。

```powershell
.\build.ps1
```

也可以通过 `-Compiler` 和 `-Windres` 指定编译器的完整路径。安装包和 SHA-256 校验文件输出至 `release` 目录。

## 源码

- `native` 包含搜索扩展脚本、窗口状态增强、HTTP 客户端和安装器。
- `third_party/json.hpp` 为 nlohmann/json 3.11.3，其许可文本随安装包提供。
- `build.ps1` 构建插件和安装包。

安装后的服务地址保存在当前用户的 `%LOCALAPPDATA%\PotPlayerSubtitleDownload\Settings` 下。安装器会记录被替换的菜单和扩展，供卸载时恢复。
