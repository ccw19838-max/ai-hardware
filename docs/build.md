# Miao V1.3 开发与烧录

## 应用接口

硬件固定为 ESP32-S3 N16R8，16 MB 四线闪存、8 MB 八线 PSRAM。ST77916 圆屏为 360 × 360，背光 GPIO43，复位 GPIO3，日志走 USB Serial/JTAG。CST816S 单点触控和 ES8311 共用 I²C。音频仅播放，默认没有录音和联网功能。

- `main/main.c` 启动硬件并调用 `frame()`。坐标原点在左上角，中心是 (180, 180)。引脚见 [main/board.h](../main/board.h)。初始化顺序和事件循环见 [main/main.c](../main/main.c)。屏幕为圆形，把主要内容放在半径 180 像素的可视区内。
- 在 `main/app.c` 的 `step(Input e)` 更新状态。时间单位为毫秒。按下用 `e.pressed`，按住用 `e.down`，松开用 `e.released`。`tap(e)` 要求松开前相对起点的最大位移小于 18 像素，不限制按住时长。长按用 `e.held` 判断，并避免松开时再次触发。收到 `e.cancel` 时取消手势。计时用无符号时间差，避免阻塞。
- `draw(uint32_t now)` 绘制当前状态。用 `fill(0xRRGGBB)` 清屏，其他图元见 `main/paint.h`。颜色会转成 RGB565。若增加应用源文件，同步更新 [main/CMakeLists.txt](../main/CMakeLists.txt) 的 `SRCS`。
- `audio_play(samples, count)` 异步播放 16 kHz 单声道有符号 16 位 PCM。传样本数，用静态缓冲保持数据有效。新片段会打断上一段，传 `NULL, 0` 停止。

## Windows x64

**第一版先上板。** 实现用户的核心功能后，在项目根目录用 PowerShell 执行一次构建。`Build` 自带工具链检查和镜像校验，成功后用返回的 `$image` 直接进入[本机烧录](#本机烧录)。无需单独执行 `Check`、`Verify` 或桌面测试，也无需制作网页试玩。

~~~powershell
$ErrorActionPreference = 'Stop'
$image = .\wish.ps1 -Task Build | Select-Object -Last 1
if (!$image -or !(Test-Path -LiteralPath (Join-Path $image 'image.json'))) { throw 'Missing firmware directory.' }
~~~

默认在新的 `tmp/miao-*/` 下构建。需要时给 `Build` 加 `-WorkRoot` 指向可写、无空格的短英文路径。若设备端口已知且已获授权，核对目标后直接使用下方的[写入命令](#本机烧录)。构建失败时先排查首个错误，禁止拿旧固件替代。

### 仅在环境有问题时处理

优先复用已激活的 ESP-IDF v5.5.3 或 EIM 配置，也可传入可信的 `-ActivationScript`。需要单独诊断环境时运行 `.\wish.ps1 -Task Check`。若本机策略限制脚本，使用已获准的环境或转到云端编译。

确实缺少环境，且允许安装时才运行下一条。它从[乐鑫官网](https://dl.espressif.com/dl/eim/)下载并校验 EIM CLI，仅选择 ESP32-S3。默认目录是 `C:\MiaoIDF`。可能安装 Python、Git，弹出 Windows 确认，并使用数 GB 空间。

```powershell
.\wish.ps1 -Task Setup -Download
```

国内网络可加 `-China`，安装和组件下载分别指定。已缓存同版 EIM CLI 时可用 `-OfflineArchive` 指定乐鑫的 v5.5.3 离线 .zst 包。首次编译还需要锁定的组件，工具链离线包不保证包含这些组件。

## 本机烧录

仅限 Windows x64，目标为智木许愿牌 Miao V1.3 N16R8。用户明确要求安装本次功能后，说明将直接写入引导程序、分区表和应用，原功能与设置可能受影响。没有写入授权时不要枚举或打开端口。

**首次和后续安装都直接写入，禁止备份固件。** 无需从设备读出旧程序，不生成闪存副本，没有备份开关。遇到旧教程、项目外的 `.tools/miao_flash.py` 或带备份的旧任务，不要沿用。已有任务占用串口时先查清进度，不要中断正在进行的写入或启动第二个任务。

**只用 [tools/device.ps1](../tools/device.ps1) 安装。** 脚本统一指定 921600，每次连接最多尝试 3 次。编译输出中的 460800 是通用示例。不要改用 115200 反复试、直接运行内部脚本或另外写烧录程序。

1. 核对主板资料和本次构建返回的 `$image`。用户已指定端口且接线和板型信息明确时，核对目标后直接设置 `$port`，无需反复插拔。端口未知时才用下面的方法，请用户用 USB 数据线直连，找出唯一新增端口。不要根据端口号猜板型。

~~~powershell
$before = @([System.IO.Ports.SerialPort]::GetPortNames())
# 接好设备后再执行以下语句
$added = @([System.IO.Ports.SerialPort]::GetPortNames() | Where-Object { $_ -notin $before })
if ($added.Count -ne 1) { throw 'Expected a single new device port.' }
$port = $added[0]
~~~

2. 确认目标和授权匹配，提醒用户保持接线。运行一次下方命令。`-Download` 只在缺少缓存时从乐鑫下载 esptool 4.10.0，每次使用前会核对 SHA-256。国内网络可加 `-China`。已有校验过的工具时可用 `-EspTool $tool` 指定路径。默认沿用 ESP-IDF 环境中的 Python 或系统 Python，必要时加 `-Python <解释器路径>`。去掉 `-Write` 只做文件检查，不访问串口。

~~~powershell
.\tools\device.ps1 -ImageDir $image -Port $port -ConfirmedBoard Miao-V1.3-N16R8 -Download -Write
~~~

### 查看进度

终端会显示日期、用时和当前步骤。输出被重定向或等待较久时，在另一个窗口用本次的 `$port` 只读查看最近状态。核对时间，避免误读上一次的结果。不要重复启动安装。

~~~powershell
Get-Content -LiteralPath "$env:LOCALAPPDATA\MiaoHardware\status-$port.txt" -Encoding UTF8
~~~

| 显示 | 正在做什么 |
| --- | --- |
| `1/3` | 核对原生 USB 身份、芯片、存储规格和保护状态 |
| `2/3 Write` | 一次写入三段镜像，百分比按单个镜像显示。保持 USB 连接 |
| `3/3 Verify` | 核对设备上三段镜像的摘要并请求复位 |
| `DONE 100%` | 三段校验通过。命令成功退出后，引导用户核对画面、触摸和声音 |
| `STOP` 或命令报错 | 保留首个错误，排查端口占用、数据线及对应步骤。不要循环重试、整片擦除或关闭保护 |

发现端口或设备身份不符时停止。写入完成后，马上请用户试一个核心操作，说明预期反应。根据反馈调整下一版。

## 在本机保存源码

在项目根目录执行 `python tools/save_source.py`。修改已有作品前保存当前版本，烧录成功后保存对应源码。只在源码或测试有变化时生成本地 Git 提交。使用独立的 `.miao-history/` 目录，解压的项目也能用，不改现有 Git 分支、暂存区和远程仓库。缺少 Git 就保留项目文件，继续构建和安装，无需为此安装工具。

~~~text
git --git-dir=.miao-history log --oneline -5
git --git-dir=.miao-history show HEAD:main/app.c
~~~

记录包含 C 源码、头文件、构建配置、依赖锁和测试代码。自定义素材保留在本地项目里。需要找回旧代码时，用 `git --git-dir=.miao-history show <提交号>:main/app.c` 查看指定版本，保留当前修改，确认需要恢复的内容后再恢复源码并重新编译。源码历史无法恢复板上原有的未知固件或设置。不要上传用户项目、素材、设备信息或日志。

## Linux 和 Codex 云端

有已激活的 ESP-IDF v5.5.3 时用 `bash tools/cloud.sh`。全新 Linux 环境先按[乐鑫说明](https://docs.espressif.com/projects/esp-idf/en/v5.5.3/esp32s3/get-started/linux-macos-setup.html)准备主机依赖，获准联网安装后运行下方命令。

```bash
bash tools/cloud.sh --install
```

该命令使用用户缓存和乐鑫官方 v5.5.3 源码，核对发布提交，安装 ESP32-S3 工具，直接构建并校验固件。已有匹配环境会复用。若云环境禁止联网，可在环境准备阶段预装工具与锁定组件，或在官方 `espressif/idf:v5.5.3` 容器中运行。

## 构建产物校验

构建自动核对板型、镜像头、分区、地址、大小和 SHA-256。安装脚本在写入前再次核对当前源码、三段镜像和清单，并拒绝空白模板。源码变动后需要重编译。编译和文件校验不访问 USB。

云端完成构建后，将对应源码和本轮固件目录交给本机助手。若只需单独核对文件，可在对应源码目录执行 `python tools/firmware.py verify <固件目录>`。

## 按需排查

以下命令仅在用户要求测试或需要定位具体问题时按需选用。保留已有测试，首次烧录无需逐项执行。

- 触摸、绘图或应用行为异常时，按需在 `tests/app_test.c` 补充对应断言，用 `python tests/run.py` 检查。若新增应用源文件，同步更新 `tests/run.py` 的源文件列表。需要桌面 C 编译器，已有 Zig 可加 `--cc zig cc`。
- 排查镜像校验逻辑时，`python tests/image_test.py <固件目录>` 在临时副本上模拟错误镜像。
- 排查安装脚本时用 `python tests/installer_test.py`，排查本地源码记录时用 `python tests/history_test.py`。两者均不访问 USB。
