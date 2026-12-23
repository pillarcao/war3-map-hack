# Changelog

## v1.11 — 2026-12-23（检测面优化 + 可配置自动提权）
- 固定最小代码补丁集：1.27a 5 个（`0x1BFEE5/0x370AD3/0x3BD7E5/0x3BF110/0x3BA9A2`）、1.27b 4 个；移除 6 个历史过滤绕过站点。移除 `0x3BDB07`（对象 +0x20 非零跳过）修复死亡单位仍被绘制成圆点/残影的问题；可选大圆点仍 2 处、默认关闭。
- 默认隐藏 overlay（message-only 窗口使用 style 0）：无 drawStatus/ESP 时 renderOverlay 立即返回并隐藏；wWinMain 仅在 drawStatus||espEnabled 时创建可见分层窗口，否则用 HWND_MESSAGE 消息窗承载 TIMER。
- 句柄收敛：长期 g_proc 改为 PROCESS_VM_READ|PROCESS_QUERY_INFORMATION；writeProtected 内部临时 OpenProcess(VM_WRITE|VM_OPERATION|VM_READ|QUERY)，写完即 CloseHandle；保留 attachGame 的 enableDebugPrivilege 调用（平台受保护 DACL 需要；仅调整自身令牌）。自动提权改为配置：`[runtime] auto_elevate=1` 默认保持 v1.10 的自动 UAC 行为（`KKR_NO_ELEVATE=1` 可跳过）；`auto_elevate=0` 时由用户手动右键管理员运行，写句柄失败会给出详细 err=5 诊断。
- 修复 `isUserAdmin()`：改用 `GetTokenInformation(TokenElevation)` 判断当前进程是否已提升，避免 UAC 过滤令牌下标准管理员被误判为已提权、导致 auto_elevate 不触发而 OpenProcess err=5。
- 修复 `isUserAdmin()` 改用 `TokenElevation`，并把自动提权改为 `auto_elevate=1` 默认开启；修复恢复 SeDebugPrivilege：v1.11 曾移除该调用，导致即使管理员也可能因平台 DACL 保护在 OpenProcess 报 err=5、界面误报“未检测到 war3.exe”；现保留 attachGame 启用自身 SeDebugPrivilege，并把未连接提示改为提示查看诊断 err=5。
- 中性字符串/命名：窗口标题 Display Control，按钮/复选框/状态文案去掉“开图/全图/迷雾/ESP”等明显词，互斥量改为 Local\DispCtl_5a1f，诊断标题/日志字符串更新为 v1.11。
- 新增实验配置 `[runtime] data_only=1`（仅 1.27a）：不解析/不写 .text 站点，只写 playerData+0x14 FogEnable / +0x10 FogMaskEnable 为 0，关闭/退出恢复；默认 0，未实机验证。
- 本版是基于 v1.10 的检测面优化测试版，尚未实机验证；1.27b 仍未同步残影修复。

## v1.10 — 2026-12-18
- 修复 KK/1.27a 小地图只显示普通单位颜色点、敌方英雄不出现（连圆点也没有）的问题。
- 1.27a `updateMiniMap`（0x3BD740）在插入 Hero marker 前有四处短路过滤；新增四个补丁站点并加入联合“全图视野”：
  - `0x3BDBC3` `74 2F` → `EB 2F`（隐藏/隐身 +0x5F bit0 块改为无条件跳到普通插入路径；实测视野外仍不显示后追加）
  - `0x3BDB07` `0F 85 B6 04 00 00` → `90×6`（忽略对象 +0x20 非零跳过）
  - `0x3BDB11` `0F 84 AC 04 00 00` → `90×6`（忽略 +0x20 bit1 可见性跳过；实测反馈视野内可见但视野外英雄不显示后追加）
  - `0x3BDB3D` `0F 85 7A 04 00 00` → `90×6`（忽略 +0x280 的 0x200 alt-icon 跳过）
  - `0x3BDB47` `0F 85 70 04 00 00` → `90×6`（忽略 +0x60 bit0 跳过）
  - `0x3BDB56` `0F 85 61 04 00 00` → `90×6`（忽略 HideOnMinimap 跳过）
  - `0x3BF110` `85 C9 74` → `33 C0 C3`（英雄判定恒返回 0，强制走与普通单位相同的圆点路径）
- 1.27b 对应站点同步加入（0x3DB2D3、0x3DB217、0x3DB221、0x3DB24D、0x3DB257、0x3DB266、0x3DC820），字节已对照官方 Game.dll 1.27.1.7085 校验。
- 1.27a/1.27b profile 由 3 个必选站点扩展为 10 个必选（7 个过滤绕过）+ 2 个可选英雄大圆点站点；其余版本不变；诊断版本字符串更新为 v1.10。
- **v1.10 追加英雄大圆点（可选，默认关闭）**：英雄大圆点两个站点从主 unitSites 分离到独立 `g_heroDotSites`，由 GUI 复选框 `英雄大圆点（可选，独立开关，比普通单位大）` 或 `runtime.cfg [runtime] hero_dot=1` 控制；关闭开图不再强制写大圆点，退出/重新连接会恢复可选站点。主 unitSites 现为 10 个必选站点，可选站点 2 个（共 12 个）。把 `0x3BDBB1`（1.27a，调用 0x66EA60 决定点大小/颜色）重定向到代码洞 stub `0x4CEEB2`；stub 对 rawcode 高字节 `A-Z` 的英雄返回 1，其余单位跳回原函数。返回值 1 使英雄走大圆点绘制分支（`0x3BDE8F` 大块），普通单位仍走小圆点分支（`0x3BDF7C`）。1.27b 对应调用点 `0x3DB2C1` → 代码洞 `0x808F32`，跳回原函数 `0x68C190`。
- 说明：KK 官方 FAQ 的“新版 UI 效果”主要控制英雄头像/名字显示；本次补丁让所有英雄统一显示为较大的普通圆点（不依赖英雄图标绘制），便于和其他单位区分。
- **实测结果（2026-12-18，KK + Warcraft III 1.27.0.52240，Windows VM）**：视野外敌方英雄普通圆点显示通过；“英雄大圆点（可选）”勾选/取消切换经用户确认通过。
- **v1.10 修复小地图残影（1.27a）**：在 `renderMinimap`（0x3BA960）背景恢复分流 `0x3BA9A2`（`je 0x3BAAB6`）改为无条件 `jmp 0x3BAAB6`（`E9 0F 01 00 00 90`），每帧强制走 0x40000 字节整幅背景恢复，清除旧单位圆点，解决单位路径残影/死亡残留；主特性 1.27a 现 11 个必选站点（+ 2 个可选），1.27b 仍 10 必选（+2 可选，残影修复未同步到 1.27b）。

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
