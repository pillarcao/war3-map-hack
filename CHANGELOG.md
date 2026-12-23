# Changelog

## v1.11-detection — 2026-12-23（基于 v1.10-deadfix 的防检测分支）

- 分支基线：v1.10-deadfix（`main` 2092829），不影响 v1.10 主线；最新提交包含文档完善与 `DETECTION.md`。
- 继承 v1.10-deadfix：
  - 原生英雄小地图图标专用（1.27a `0x3BF12B` / 1.27b `0x3DC83B` = `90 90`）；移除英雄圆点/大圆点逻辑；
  - 1.27a `0x3BAAD0` / 1.27b `0x3D81E0` = `EB 18` 强制每帧整幅 0x40000 字节背景恢复；
  - 移除全部 legacy 过滤绕过站点（含 `0x3BDB07/0x3BDB47` 等）；
  - 1.27a 6 个必选站点 / 1.27b 5 个必选站点。
- 已完成防检测 1–5 项：
  1. `data_only=1` 数据-only 实验（仅 1.27a，FogEnable/FogMaskEnable；默认 0，未实机验证）；
  2. 固定最小补丁集（6/5 站点），无英雄圆点/代码洞/legacy 绕过；
  3. 默认不创建可见 overlay，`HWND_MESSAGE` 消息窗承载 TIMER；
  4. 长期只读句柄 + 临时写句柄写完即关；`auto_elevate` 可配置默认 1；`TokenElevation` 判定；保留自身 `SeDebugPrivilege`；
  5. 中性 UI/窗口/互斥量/诊断字符串（`Display Control`、`开启显示/关闭显示`、`视野增强/单位显示增强/叠加辅助`、`Local\DispCtl_5a1f`）。
- 第 6 项（进程内 DLL/manual map/shellcode 或内核驱动）作为未来升级方向记录在 [DETECTION.md](DETECTION.md)，当前未实现。
- 文档新增/更新：README、DETECTION.md、使用说明、配置模板；发布包包含 DETECTION.md。
- 当前 v1.11 防检测改动与 data_only 尚未在 Windows VM 实机回归；1.24e/1.27b/1.26a/x64 未单独实机验证。
