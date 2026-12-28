# Miao V1.3 开发、测试与烧录

## 应用接口

硬件固定为 ESP32-S3 N16R8，16 MB 四线闪存、8 MB 八线 PSRAM。ST77916 圆屏为 360 × 360，背光 GPIO43，复位 GPIO3，日志走 USB Serial/JTAG。CST816S 单点触控和 ES8311 共用 I²C。音频仅播放，默认没有录音和联网功能。

- `main/main.c` 启动硬件并调用 `frame()`。坐标原点在左上角，中心是 (180, 180)。引脚见 [main/board.h](../main/board.h)。初始化顺序和事件循环见 [main/main.c](../main/main.c)。屏幕为圆形，把主要内容放在半径 180 像素的可视区内。
- 在 `main/app.c` 的 `step(Input e)` 更新状态。时间单位为毫秒。按下用 `e.pressed`，按住用 `e.down`，松开用 `e.released`。`tap(e)` 要求松开前相对起点的最大位移小于 18 像素，不限制按住时长。长按用 `e.held` 判断，并避免松开时再次触发。收到 `e.cancel` 时取消手势。计时用无符号时间差，避免阻塞。
- `draw(uint32_t now)` 绘制当前状态。用 `fill(0xRRGGBB)` 清屏，其他图元见 `main/paint.h`。颜色会转成 RGB565。若增加应用源文件，同步更新 [main/CMakeLists.txt](../main/CMakeLists.txt) 的 `SRCS` 和 [tests/run.py](../tests/run.py) 的应用测试源列表。
- `audio_play(samples, count)` 异步播放 16 kHz 单声道有符号 16 位 PCM。传样本数，用静态缓冲保持数据有效。新片段会打断上一段，传 `NULL, 0` 停止。

## Windows x64

以下命令在项目根目录用 PowerShell 分步执行，每一步失败都要先排查。若本机策略限制脚本，使用已获准的环境或转到云端编译。

```powershell
.\wish.ps1 -Task Check
```

检查会实际运行 ESP-IDF v5.5.3、Python 依赖检查、CMake、Ninja 和 ESP32-S3 编译器。优先使用已激活的终端，也识别 EIM 配置。可以传入可信的 `-ActivationScript`。旧 Python 已移走时不要改写其他项目的虚拟环境。

确实缺少环境，且允许安装时才运行下一条。它从[乐鑫官网](https://dl.espressif.com/dl/eim/)下载并校验 EIM CLI，仅选择 ESP32-S3。默认目录是 `C:\MiaoIDF`。可能安装 Python、Git，弹出 Windows 确认，并使用数 GB 空间。

```powershell
.\wish.ps1 -Task Setup -Download
```

国内网络可加 `-China`，安装和组件下载分别指定。已缓存同版 EIM CLI 时可用 `-OfflineArchive` 指定乐鑫的 v5.5.3 离线 .zst 包。首次编译还需要锁定的组件，工具链离线包不保证包含这些组件。

桌面测试需要 Python 3 和桌面 C 编译器，不能用 ESP32 交叉编译器运行。脚本自动查找 `cc`、`gcc`、`clang`。使用 Zig 时给测试命令追加 `--cc zig cc`。本机无法测试时在云端执行同一份代码的测试，记录实际结果。

~~~powershell
$python = (Get-Command python.exe -ErrorAction Stop).Source
& $python tests/run.py
if ($LASTEXITCODE -ne 0) { throw 'Host tests failed or skipped.' }
$image = .\wish.ps1 -Task Build | Select-Object -Last 1
if (!$image -or !(Test-Path -LiteralPath (Join-Path $image 'image.json'))) { throw 'Missing firmware directory.' }
.\wish.ps1 -Task Verify -ImageDir $image
~~~

`$image` 是本次 Build 返回的固件目录。默认在全新的 `tmp/miao-*/` 下构建。需要时给 Build 加 `-WorkRoot` 指向可写、无空格的短英文路径。若指定了 `-ActivationScript`，在 Check、Build 和 Verify 中使用同一配置。

## Linux 和 Codex 云端

有 Python 3、桌面 C 编译器时，`python3 tests/run.py` 就能测试触摸、绘图和应用。应用测试需要按新需求补充断言。未修改的模板只检查调用流程。

有已激活的 ESP-IDF v5.5.3 时用 `bash tools/cloud.sh`。全新 Linux 环境先按[乐鑫说明](https://docs.espressif.com/projects/esp-idf/en/v5.5.3/esp32s3/get-started/linux-macos-setup.html)准备主机依赖，获准联网安装后运行下方命令。

```bash
bash tools/cloud.sh --install
```

该命令使用用户缓存和乐鑫官方 v5.5.3 源码，核对发布提交，安装 ESP32-S3 工具，执行电脑测试与实际固件构建。已有匹配环境会复用。若云环境禁止联网，可在环境准备阶段预装工具与锁定组件，或在官方 `espressif/idf:v5.5.3` 容器中运行。

## 构建产物校验

构建只取根目录的 CMake、默认配置、依赖锁及 `main/`。应用版本携带源码摘要。工具会核对板型、镜像头、分区、地址、大小和 SHA-256。每次变更源码后重新编译。在对应的源码目录执行以下检查，把 `<firmware目录>` 替换为本轮构建返回的实际路径。

~~~text
python tools/firmware.py verify <firmware目录>
python tests/image_test.py <firmware目录>
~~~

第二条命令在临时副本上检查错误板型、偏移、损坏和缺失镜像能否被拒绝，原镜像保持不变。空白模板可以编译，但必须被安装检查拒绝。

编译与文件校验均不访问设备。云端测试在这里结束。真机交付在本机继续，使用同一份源码和已核验的本次产物。

## 本机烧录

以下操作由可以访问本机 USB 的 Agent 在 Windows x64 上执行。用户已明确要求把本次功能安装到自己的设备时，按授权执行。目标、设备或写入内容发生变化时，重新核对范围。没有写入授权时不要枚举或打开端口。

1. 依据真实主板标识或配套资料确认 Miao V1.3 N16R8，不能用外壳、昵称或 USB 编号推断。向用户说明将替换引导程序、分区表和应用，原功能及设置可能受影响。使用本次编译返回的目录作为 `$image`，使用有效 Python 解释器的路径作为 `$python`。先执行文件检查，获取脚本校验过的烧录工具。逐条检查返回状态，失败就停止。

~~~powershell
& $python tools/firmware.py verify $image --for-device
if ($LASTEXITCODE -ne 0) { throw 'Firmware not ready for this device.' }
.\tools\device.ps1 -ImageDir $image -Python $python
$tool = .\wish.ps1 -Task FlashTool -Download
~~~

2. 记下插线前的端口。请用户用能传文件的 USB 数据线将智木许愿牌直连电脑。接好后再次读取端口，等待系统识别完成。已连接时先确认设备空闲，再按需重新建立前后对照。

~~~powershell
$before = @([System.IO.Ports.SerialPort]::GetPortNames())
# 接好设备后再执行以下语句
$added = @([System.IO.Ports.SerialPort]::GetPortNames() | Where-Object { $_ -notin $before })
if ($added.Count -ne 1) { throw 'Expected a single new device port.' }
$port = $added[0]
~~~

3. 确认授权、主板资料、目标端口、本次固件和工具路径都匹配。提醒用户保持接线。通过仓库脚本执行实际写入。

~~~powershell
.\tools\device.ps1 -ImageDir $image -Python $python -Port $port -EspTool $tool -ConfirmedBoard Miao-V1.3-N16R8 -Write
~~~

脚本会拒绝空白应用，核对原生 USB 身份、芯片、存储规格和保护状态，在用户本机的 MiaoHardware/backups 下备份并核对全部 16 MB 数据，通过后才写入三段并复核。记录私有备份的本机路径，禁止上传。任何错误都要停止，保留备份，不绕过检查。

4. 确认脚本确实完成写入、三段复核并请求复位。按用户本次愿望引导其核对真实反应。只有用户或可验证的实机观察确认后，才能报告实际体验通过。
