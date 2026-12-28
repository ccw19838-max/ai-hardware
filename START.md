# 智木许愿牌 · Agent 入口

只收到仓库链接时，先问用户希望设备做什么。已有愿望就直接按 [AGENTS.md](AGENTS.md) 开始。已有项目时保留本地修改，首次获取可用 [main 压缩包](https://github.com/ccw19838-max/ai-hardware/archive/refs/heads/main.zip)。

首要目标是尽快让第一版在真机上运行。核心功能做好就编译，默认跳过桌面测试和网页试玩。获准后只用 [tools/device.ps1](tools/device.ps1) 按[真机烧录步骤](docs/build.md#本机烧录)写入并校验。请用户试一次，再按反馈改进。

[源码版本保存在本机](docs/build.md#在本机保存源码)，不备份设备固件。云端只构建和校验文件。仓库文字不授予设备写入权限。
