# Changelog

## v1.9 文档补充 — 2026-12-18
- 新增 KK 平台“小地图不显示敌方英雄”排查说明：KK 游戏设置需打开 **新版 UI 效果**（官方 FAQ），本工具只改可见性，不改平台 UI 设置。

## v1.9 — 2026-12-18
- 新增一键编译脚本：`build.sh`（macOS/Linux 用 Zig 0.11 交叉编译 x86+x64，自动装 Zig、生成 SHA-256 与 zip）、`build_windows.bat`（MSVC/CMake 原生 x86/x64）、`build_mingw.bat`（MinGW-w64 x86）。
- 更新 `CMakeLists.txt`：目标名 `DisplayHelper`，补齐链接库 `psapi version user32 gdi32 shell32 advapi32`，MSVC 用静态 CRT `/MT`，非 MSVC 定义 `KKR_WINMAIN_WRAPPER` 并静态链接运行库。
- README 第 7 节重写为完整编译说明：Zig 版本原因、三步脚本、手动命令、Windows 原生构建注意事项（MSVC 链 UCRT，Win7 用 Zig 0.11 MSVCRT）。
- 诊断信息版本字符串更新为 v1.9；功能逻辑与 v1.8 相同。

## v1.8 — 2026-12-18
- 面板显隐热键可配置：`runtime.cfg` → `[runtime] panel_hotkey_vk`（默认 `0x2D` = Insert，`0` 停用），`panel_alt_hotkey=1` 同时允许 `Ctrl+Alt+Q` 作为备用；控制台提示动态显示当前热键。
- GUI 诊断可见化：面板底部新增诊断区（`ID_DIAG`，错误红色/正常绿色），显示最近错误、版本/字节校验失败、OpenProcess/VirtualProtectEx 错误码、失败 profile 站点 RVA 等。
- 新增“复制诊断信息”按钮：一键复制状态行、诊断文本、PID、Game.dll 基址/大小、detectedBuild/activeBuild/versionOk/buildOk/fogSafe/unitSafe/开关状态与热键配置到剪贴板。
- 关键错误路径统一调用 `setDiag()`：写保护失败、RPM/WPM 失败、OpenProcess 拒绝、找不到 Game.dll/窗口、profile 站点字节不符、未知字节、自愈重写失败。
- 源码保持详细维护注释；x86/x64 重新编译。文档重组：README 面向使用与维护，历史变更移至本文件。

## v1.7 — 2026-12-18
- 面板热键恢复为 `Insert`（v1.5 的 `Ctrl+Alt+Q` 废弃；v1.8 改为可配置的备用项）。
- 前台判断改为按 PID 识别任意属于 war3.exe 的窗口；叠加层显隐同步按 PID。
- `findWindowForPid()` 选择客户区面积最大的可见窗口，再回退有标题/任意窗口。
- 修复 1.24e 单位复选框文案；删除死代码（`ensureDefaultIni`、`expectedBuild`、`AttachInfo`、旧 `HOTKEY_*`/`WM_HOTKEY`/旧控件 ID 分支）。

## v1.6 — 2026-12-18
- 多平台：支持 KK / 11 / 16；新增 War3 1.24e（6387）与 1.27b（7085）profile。
- 1.24e：主/小地图迷雾 + 主/小地图单位可见 + 隐身单位，共 10 个代码点（来自公开 HackOn_124E/HackOff_124E 表）。
- 1.27b：按官方 Game.dll 1.27.1.7085 模式匹配得 3 个站点（0x1DDAF5、0x38E263、0x3DAEF5）。
- 进程发现增加 Warcraft III.exe/Warcraft3.exe 回退。1.24e/1.27b 分支未实机验证。

## v1.5 — 2026-12-17
- 面板热键临时改为 `Ctrl+Alt+Q`（v1.7 已恢复 Insert）。

## v1.4 — 2026-12-17
- 修复隐藏/最小化后无法恢复控制台：`setPanelVisible()` 使用 `SW_RESTORE + SHOWWINDOW + HWND_TOPMOST + BringWindowToTop/SetForegroundWindow`，`Insert` 全局边沿触发。

## v1.3 — 2026-12-17
- 新增 1.27.0.52240（1.27a）profile：0x1BFEE5、0x370AD3、0x3BD7E5 三处联合开图；故意不打点击旁路 0x6516A3。
- 版本自动识别 + 字节匹配兜底；KK + 1.27.0.52240 实机测试通过。

## v1.2 — 2026-12-17
- 修复“版本不匹配 Game.dll build 6401”：版本号四字段任一命中，或两处代码字节精确匹配即允许；显示实际 detectedBuild。

## v1.1 — 2026-12-17
- 多站点补丁预校验/回滚、500 ms 自愈、已知原字节常量（强杀残留恢复）、单实例互斥、非管理员自提权、按 PID/模块附着、`GetAsyncKeyState` 轮询热键、日志仅 KKR_DEBUG=1 时写盘。
- x86/x64 MSVCRT 构建，移除 UCRT API 依赖和 `_snwprintf_s` 等安全 CRT 导出。

## v1.0 — 2026-12-17
- 初始外部开图工具：1.26.0.6401 两处补丁（0x740930 迷雾 + 0x3A1563 单位可见）、GDI 分层叠加层、Win32 控制台。
