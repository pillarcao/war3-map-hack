## v1.11-detection — 2026-12-27（用户实测通过登记）

- 用户实测确认：英雄大圆点、死亡不残留、模式切换、重新连接后大圆点恢复均正常；本分支作为 v1.11-detection 已验证版本保留。
- 构建：DisplayHelper.exe SHA-256 `8cc001edc25a3941a691ba5a58866883de8f84fbf9fb967572b19a16cbd31537`；DisplayHelper_x64.exe SHA-256 `49a11b39b18eb46ff4fafbc1b6ddac0a1b9b5de414be6f15218910cc924b538d`。

## v1.11-detection — 2026-12-27（Review 修复：重连恢复英雄大圆点）

- `ID_REATTACH` 保存并恢复 `g_heroDotOn` / `heroDotDefault`；detach/attach 后重新开启基础站点，并在大圆点安全时调用 `setHeroDot(true)`，修复重连后大圆点丢失。
- 其余分支防检测 1–5 项与第 6 项文档保持。

## v1.11-detection — 2026-12-27（修复英雄大圆点死亡残留）

- 恢复原始 `0x3BDB11`（1.27b `0x3DB221`）`+0x20 bit1` 跳过逻辑，不再 NOP 该可见性/存活位；6.83 dump 中死亡英雄 H006 该位为 0，活英雄为 1，原逻辑会跳过死亡对象。
- 英雄大圆点模式：可选站点仍为 `0x3BF110` + `0x3BDBB1` + `0x4CEEB2`（1.27b 对应），配合原始死亡跳过与 `0x3BAAD0` 整幅背景恢复，死亡后大圆点应消失。

## v1.11-detection — 2026-12-27（分支支持英雄大圆点）

- v1.11-detection 分支新增 `英雄大圆点（可选，仅 1.27a/1.27b）` 复选框；勾选时启用 3 个可选站点：
  - 1.27a：`0x3BF110`=`33 C0 C3`（圆点 predicate）、`0x3BDBB1`（call 0x66EA60 重定向到 `0x4CEEB2`）、`0x4CEEB2` 34 字节大圆点 stub；
  - 1.27b：`0x3DC820`、`0x3DB2C1`、`0x808F32`。
- 取消勾选恢复原字节，回到基础原生图标模式；主按钮关闭时同步恢复大圆点站点。
- 分支原有防检测 1–5 项与第 6 项文档保持。

# Changelog

## v1.11-detection — 2026-12-26（修复视野外英雄原生图标不显示）

- 恢复 1.27a `0x3BDB11` / 1.27b `0x3DB221`（`0F 84 AC 04 00 00 -> 90×6`，`+0x20` bit1 可见性跳过）：缺失该项会把视野外英雄在进入原生图标分支前过滤掉。
- 仍不恢复 `0x3BDB07`/`0x3DB217`（对象 `+0x20` 非零跳过），保留死亡对象过滤，避免死亡英雄/小兵图标残留。
- 主特性站点数更新：1.27a 7 个必选（`0x1BFEE5/0x370AD3/0x3BD7E5/0x3BDB11/0x3BA9A2/0x3BAAD0/0x3BF12B`）；1.27b 6 个（对应 `0x1DDAF5/0x38E263/0x3DAEF5/0x3DB221/0x3D81E0/0x3DC83B`）。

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
