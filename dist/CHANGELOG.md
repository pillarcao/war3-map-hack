# Changelog

## v1.11-detection — 2026-12-23（基于 v1.10-deadfix 的防检测分支）

- 分支基线：v1.10-deadfix（`main` 2092829），不影响 v1.10 主线。
- 保留 v1.10-deadfix：
  - 原生英雄小地图图标专用（1.27a `0x3BF12B` / 1.27b `0x3DC83B` = `90 90`）；无英雄圆点/大圆点；
  - 1.27a `0x3BAAD0` / 1.27b `0x3D81E0` = `EB 18` 强制每帧整幅 0x40000 字节背景恢复；
  - 已移除全部 legacy 过滤绕过站点；
  - 1.27a 6 个必选站点 / 1.27b 5 个必选站点。
- v1.11 防检测优化：
  - `writeProtected()` 临时写句柄（`VM_READ|VM_WRITE|VM_OPERATION|QUERY`），写完 `CloseHandle`；长期 `g_proc` 只读（`VM_READ|QUERY_INFORMATION`）。
  - `auto_elevate` 配置（默认 `1` 自动 UAC；`0` 手动）；`isUserAdmin()` 用 `TokenElevation`；`attachGame()` 保留启用自身 `SeDebugPrivilege`。
  - 默认不创建可见 overlay；`HWND_MESSAGE` 消息窗承载 TIMER；仅 `draw_status`/`esp` 时创建分层窗口。
  - 中性窗口/UI/互斥量/诊断字符串（`Display Control`、`开启显示`/`关闭显示`、`视野增强`/`单位显示增强`/`叠加辅助`、`Local\DispCtl_5a1f`）。
  - 实验 `[runtime] data_only=1`（仅 1.27a，仅写 FogEnable/FogMaskEnable，不写 `.text`），默认关闭、未实机验证。
