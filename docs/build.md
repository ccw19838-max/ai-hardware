# Miao V1.3 开发与编译

## 应用接口

硬件固定为 ESP32-S3 N16R8，16 MB 四线闪存、8 MB 八线 PSRAM。ST77916 圆屏为 360 × 360，背光 GPIO43，复位 GPIO3，日志走 USB Serial/JTAG。CST816S 单点触控和 ES8311 共用 I²C。音频仅播放，默认没有录音和联网功能。

- `main/main.c` 启动硬件并调用 `frame()`。坐标原点在左上角，中心是 (180, 180)。`main/board.h` 记录接线。
- 在 `main/app.c` 的 `step(Input e)` 更新状态。时间单位为毫秒。按下用 `e.pressed`，按住用 `e.down`，一次轻点用 `tap(e)`，它只在松开且移动不足 18 像素时成立。收到 `e.cancel` 时取消手势。计时用无符号时间差，避免阻塞。
- `draw(uint32_t now)` 绘制当前状态。用 `fill(0xRRGGBB)` 清屏，其他图元见 `main/paint.h`。颜色会转成 RGB565。若增加源文件，更新组件的 `SRCS` 和桌面测试源列表。
- `audio_play(samples, count)` 异步播放 16 kHz 单声道有符号 16 位 PCM。传样本数，用静态缓冲保持数据有效。新片段会打断上一段，传 `NULL, 0` 停止。

## Windows x64

在项目根目录使用 PowerShell。可在独立进程用 `powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\wish.ps1 -Task Check`。若本机策略限制脚本，遵守限制，改用已获准的工具或云端编译。

```powershell
.\wish.ps1 -Task Check
```

检查会实际运行 ESP-IDF v5.5.3、Python 依赖检查、CMake、Ninja 和 ESP32-S3 编译器。优先使用已激活的终端，也识别 EIM 配置。可以传入可信的 `-ActivationScript`。旧 Python 已移走时不要改写其他项目的虚拟环境。

确实缺少环境，且允许安装时才运行下一条。它从[乐鑫官网](https://dl.espressif.com/dl/eim/)下载并校验 EIM CLI，仅选择 ESP32-S3。默认目录是 `C:\MiaoIDF`。可能安装 Python、Git，弹出 Windows 确认，并使用数 GB 空间。

```powershell
.\wish.ps1 -Task Setup -Download
```

国内网络可加 `-China`，安装和组件下载分别指定。已缓存同版 EIM CLI 时可用 `-OfflineArchive` 指定乐鑫的 v5.5.3 离线 .zst 包。首次编译还需要锁定的组件，工具链离线包不保证包含这些组件。

```powershell
python tests/run.py
.\wish.ps1 -Task Build
.\wish.ps1 -Task Verify -ImageDir $image
```

将 `$image` 设为 Build 最后一行的实际目录。默认构建在新的 `tmp/miao-*/` 下。路径含空格或非英文字符时，给 Build 加 `-WorkRoot` 指向有权限的短英文路径。若当前 shell 没有 Python，桌面测试可改在云端进行。

## Linux 和 Codex 云端

有 Python 3、桌面 C 编译器时，`python3 tests/run.py` 就能测试触摸、绘图和应用。应用测试需要按新需求补充断言。未修改的模板只检查调用流程。

有已激活的 ESP-IDF v5.5.3 时用 `bash tools/cloud.sh`。全新 Linux 环境先按[乐鑫说明](https://docs.espressif.com/projects/esp-idf/en/v5.5.3/esp32s3/get-started/linux-macos-setup.html)准备主机依赖，允许联网安装后可运行：

```bash
bash tools/cloud.sh --install
```

该命令使用用户缓存和乐鑫官方 v5.5.3 源码，核对发布提交，安装 ESP32-S3 工具，执行电脑测试与实际固件构建。已有匹配环境会复用。若云环境禁止联网，可在环境准备阶段预装工具与锁定组件，或在官方 `espressif/idf:v5.5.3` 容器中运行。仓库还提供可手动启动的 GitHub Actions 无设备测试。

## 交付和设备边界

构建只取根目录的 CMake、默认配置、依赖锁及 `main/`。应用版本携带源码摘要。工具会核对板型、镜像头、分区、地址、大小和 SHA-256。变更源码后重新编译。可在原项目运行 `python tools/firmware.py verify <firmware目录>`，再用 `python tests/image_test.py <firmware目录>` 对临时副本做破坏性反例测试。原镜像保持不变。

**到这里为止不接触设备。** 固件清单校验用于发现误选和损坏，只使用自己信任的本轮构建。新程序未经真机验证。

仅当用户另行明确要求写入自己的设备时，才核对本体数据线连接前后的唯一端口，说明会替换引导程序、分区表和应用，原功能会被替换。不要用固定 COM 号。Windows 下用 `wish.ps1 -Task FlashTool -Download` 获取经校验的 esptool 4.10.0。运行 `tools/device.ps1 -ImageDir $image` 仅检查文件。它接受 `-Python` 指定解释器。

真正的写入还需同时提供 `-Write`、已识别的 `-Port`、`-EspTool` 和 `-ConfirmedBoard Miao-V1.3-N16R8`。脚本拒绝空模板，核对原生 USB 身份、存储规格和保护状态，在本机用户目录下的 `MiaoHardware/backups` 备份并比对全部 16 MB，再分段写入和复核。出现异常时保留备份，停止写入。不要上传备份或关闭安全保护。
