# 缓存清理

独立 Apache-2.0 C Cube。需要 P67 3.101.043 配套 Core 和获批包摘要。主仓执行 `python3 build.py --target p67-3.101.043 release`。

进入页面只读扫描。开始清理后十秒内再次确认，将删除四个所列目录中的普通文件和已清空的子目录，包括诊断日志。仅统计成功删除文件的逻辑大小。保留根目录、Chaos 截图及录屏（含临时文件），跳过未知类型和链接。每目录最多处理 400 项，最多向下 8 层。退出会停止后续批次，已删除的文件无法恢复。

行为参考旧 Chaos b2dcd6b 的 cacheclean.rs、settings.rs 和 capture_format.rs，独立实现 CH-CACHE-001。使用共享组件和公开 SDK，不提供远程删除。
