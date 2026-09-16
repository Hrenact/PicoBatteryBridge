# PicoBatteryBridge

PicoBatteryBridge 是一个非官方 SteamVR 外部驱动。它读取 PICO Connect
提供的头显与手柄电量，并将这些数据写入 SteamVR 已有的 PICO 设备属性。
它不会创建虚拟设备，也不会接管定位或输入。

## 系统要求

- 64 位 Windows
- SteamVR
- PICO Connect 10.6.6（目前已验证版本）
- PICO 4 Pro（目前已验证设备）

## 安装

1. 完全退出 SteamVR；任务管理器中不应存在 `vrserver.exe`。
2. 解压整个 ZIP，不要只从压缩包内直接运行文件。
3. 双击 `Install.cmd`。
4. 看到安装成功提示后，再启动 PICO Connect 和 SteamVR。

默认安装目录为：

```text
%LOCALAPPDATA%\PicoBatteryBridge\picobatterybridge
```

安装不需要管理员权限。安装程序会查找当前 SteamVR 运行时，复制驱动，
并通过 SteamVR 自带的 `vrpathreg.exe` 注册外部驱动。

## 卸载

1. 完全退出 SteamVR。
2. 双击发布包中的 `Uninstall.cmd`。
3. 等待窗口显示卸载成功。

卸载程序只移除名为 `picobatterybridge` 的注册项和
`%LOCALAPPDATA%\PicoBatteryBridge`，不会删除 PICO Connect 或其他 SteamVR
驱动。

## 卸载程序无效时手动清理

先完全退出 SteamVR。然后打开 PowerShell，逐行运行：

```powershell
$openVr = Get-Content "$env:LOCALAPPDATA\openvr\openvrpaths.vrpath" -Raw | ConvertFrom-Json
$runtime = @($openVr.runtime)[0]
$vrPathReg = Join-Path $runtime "bin\win64\vrpathreg.exe"
& $vrPathReg removedriver "$env:LOCALAPPDATA\PicoBatteryBridge\picobatterybridge"
Remove-Item -LiteralPath "$env:LOCALAPPDATA\PicoBatteryBridge" -Recurse -Force
```

如果安装时使用了自定义目录，请把以上两个
`$env:LOCALAPPDATA\PicoBatteryBridge` 替换为实际的 `PicoBatteryBridge`
目录。例如本机开发测试目录为 `F:\VRTools\PicoBatteryBridge`。

如果 `vrpathreg.exe` 已丢失或 SteamVR 运行时记录损坏：

1. 备份 `%LOCALAPPDATA%\openvr\openvrpaths.vrpath`。
2. 用文本编辑器打开原文件。
3. 只从 `external_drivers` 数组中删除指向
   `PicoBatteryBridge\picobatterybridge` 的完整字符串及相邻逗号。
4. 保证文件仍是合法 JSON，再删除对应的 `PicoBatteryBridge` 安装目录。

不要删除整个 `openvrpaths.vrpath`，因为其中还包含 SteamVR 和其他外部驱动
的注册信息。

## 已知限制

- PICO Connect 10.6.6 未提供可靠的头显充电状态，因此当前版本只显示电量，
  不显示“正在充电”。
- 数据来自 PICO Connect 日志；日志超过 90 秒没有更新时，驱动会恢复原始
  OpenVR 属性，避免留下过期电量。

## 免责声明

本项目与 PICO 或 Valve 没有关联，也未获得其认可。

## 许可证

PicoBatteryBridge 使用 [MIT 许可证](LICENSE)发布。
