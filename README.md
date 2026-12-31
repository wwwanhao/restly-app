<p align="center">
  <img src="docs/images/restly.png" alt="小憩的橘白猫图标" width="72" height="72">
</p>

<h1 align="center">小憩 Restly</h1>

<p align="center">让窗台上的猫提醒你喝水、远眺、起身走走。</p>

<p align="center">
  <a href="https://github.com/wwwanhao/restly-app/releases/latest"><strong>⬇ 下载 Windows 版</strong></a>
  · <a href="CHANGELOG.md">更新记录</a>
</p>

<p align="center"><sub>Windows 10 / 11 x64 · 免费开源 · 免安装 · 离线运行 · 默认静音</sub></p>

![小憩主窗口。左侧是海边窗台上打盹的猫，右侧是日常提醒和下一次提醒时间。](docs/images/home.png)

**第一次使用**　打开[最新版发布页](https://github.com/wwwanhao/restly-app/releases/latest)，点页面顶部的「下载 Windows 便携版」。把 ZIP 完整解压到可写的文件夹，再双击里面的 `Restly.exe`。

想先看一次提醒？点「设置 → 弹窗与声音 → 预览合并提醒」，不会打乱日程。

## 一张卡片，按你的节奏处理

比如下午三点，你已经喝了水，还想写完手上这几行。勾掉「喝水」，把「起身活动」推迟 5 分钟。下一轮仍按原来的时间提醒。

<p align="center">
  <img src="docs/images/reminder.png" width="490" alt="合并提醒卡。喝水已完成，远眺护眼和起身活动仍可单独延后或跳过。">
</p>

- **间隔和定时可以一起用。** 每半小时休息一次，也能把另一项设在每天的 10:30 和 15:30。
- **不用急着点完。** 鼠标停在卡片上时倒计时暂停。处理一项后重新计时。没空理会，卡片会自己收起。
- **专心时少打扰。** 全屏、离座和安静时段可自动暂停。错过的每日定时提醒不会补发。
- **抬头看看远处。** 开启声音后，点「远眺 20 秒」，听到结束音再看回来。六种提示音可选，首次开声默认用风铃。

## 1.2.0 新增拾句和独立远眺

- **现在就想休息**　从托盘选择「远眺 20 秒」，不改变下一轮提醒。合并卡上的远眺结束后，喝水和起身等项目仍可单独处理。临时开会时，可在托盘暂停并查看恢复时间。
- **偶尔读一段**　从主窗打开「拾句」，可以收藏、检索、手动添加，或从「最近读过」接着看。在弹窗点「深读」，原文会留在旁边，方便对照。
- **自己定时间**　在「设置 → 拾句」选择自动安排或每天最多 5 个固定时刻。开机首句计入每日上限，手动预览和换句不计入。关闭自动展示仍可手动阅读。
- **到点没弹出**　主窗可见、暂停、离座、全屏、免打扰或健康提醒前后 3 分钟内会跳过，错过不补发。固定时刻如果刚操作过键鼠，小憩会等到停手满 3 秒，最多等到原定时刻后 30 秒。

## 使用前想知道的事

**附件里选哪个？**　只需下载以 `Windows-x64.zip` 结尾的便携包。`.sha256` 是校验文件，`Source code` 是给开发者的源码。

**遇到 SmartScreen 提示怎么办？**　小憩目前未签名，Windows 可能显示「Windows 已保护你的电脑」。请先取消运行，确认下载来自 `github.com/wwwanhao/restly-app`，再按下方步骤核对原始 ZIP。若来源不明、校验不符或安全软件报告威胁，请勿运行。请保持系统保护开启。

<details>
<summary><strong>怎样校验下载的 ZIP？</strong></summary>

在存放压缩包的目录打开 PowerShell，将示例文件名换成下载的版本后运行

~~~powershell
Get-FileHash .\Restly-1.2.0-Windows-x64.zip -Algorithm SHA256
~~~

将输出的 Hash 与同一版本发布页列出的 64 位十六进制值逐位比较，大小写无关。若不一致，请勿运行。校验值用于确认文件是否一致，不能证明发布者身份。

</details>

**隐私与权限**　无需账号。提醒安排和偏好保存在程序旁的 `Restly.ini`。带拾句的版本还会在同一目录保存 `Restly-Quotes.ini`，其中包含个人摘录、收藏、阅读记录和展示设置。小憩通过 Windows 提供的最近输入时间判断空闲，通过前台窗口范围和系统状态判断全屏，判断空闲时不采集按键内容。只有你确认开启自启动，才会在当前账户的启动文件夹创建快捷方式。

**退出与移除**　关掉主窗口后，小憩会留在系统托盘。要完全退出，右键托盘图标，点「退出小憩」。移除前先在「设置 → 通用」关闭已开启的自启动，再退出并移除解压文件夹。

<details>
<summary><strong>如何升级或回退？</strong></summary>

退出小憩，备份旧程序和原始 `Restly.ini`。如有 `Restly-Quotes.ini`，请一并备份。将新版解压到新目录，把配置的副本放在新程序旁。1.2.0 可以读取 1.1.0 的提醒设置。需要回退时，用旧程序搭配保留的旧配置。移动目录后请核对自启动路径。

</details>

<details>
<summary><strong>如何自行编译和测试？</strong></summary>

在 64 位 Windows 上准备 PowerShell 5.1 或更高版本，以及 MSYS2 UCRT64 的 `g++.exe` 和 `windres.exe`。确保两个工具来自同一套工具链，且都在 PATH 中。进入源码根目录运行

```powershell
.\build.ps1 -Test
```

脚本先运行拾句、日程、平台、像素、动画和界面测试，全部通过后生成 `release\Restly.exe`。只编译可运行 `.\build.ps1`。程序直接嵌入 `assets/windows/` 中的资源，无需另行下载字体、插画或录音。使用 `.\build.ps1 -Preview` 可单独生成 `work\native\preview\Restly.exe`，请在独立的可写目录试用。工具链版本不同可能产生不同的文件哈希。

仅在复算已有性能测试数据时才需要 `scripts/report-native.ps1`，该脚本要求 PowerShell 7.3 或更高版本。

</details>

## 反馈与贡献

**发现安全问题？** 请按[安全报告说明](SECURITY.md)私下联系维护者，避免在公开 Issue 或 PR 中披露细节。

欢迎[提交 Issue](https://github.com/wwwanhao/restly-app/issues) 或 [Pull Request](https://github.com/wwwanhao/restly-app/pulls)。报告问题时请附上小憩版本、Windows 版本和复现步骤。截图前请遮住私人提醒、个人摘录和文件路径。请勿上传配置文件。

改动代码时，请运行上面的测试，并在 PR 中说明改动和验证结果。界面调整可以附一张前后对比图。

[所有版本](https://github.com/wwwanhao/restly-app/releases) · [代码许可](LICENSE) · [素材与内容说明](THIRD_PARTY.md)
