# DisplayHelper v1.11-detection（基于 v1.10-deadfix 的防检测分支）

Windows x86/x64 外部进程小地图/视野显示工具。v1.11-detection 是独立分支，**不影响 v1.10 `main`**：

- 继承 v1.10-deadfix：
  - 原生英雄小地图图标专用（不显示英雄圆点/大圆点）；
  - 1.27a `0x3BAAD0`（1.27b `0x3D81E0`）每帧整幅 256×256 背景恢复，修复普通小兵/单位移动与死亡残影；
  - 移除全部 legacy 过滤绕过站点（含 `0x3BDB07/0x3BDB47` 等）；
  - 1.27a 主特性 6 个必选站点 / 1.27b 5 个必选站点。
- 叠加 v1.11 检测面优化：
  1. 长期 `g_proc` 仅 `PROCESS_VM_READ | PROCESS_QUERY_INFORMATION`；`writeProtected()` 每次写代码页临时 `OpenProcess(VM_READ|VM_WRITE|VM_OPERATION|QUERY)`，写完立即 `CloseHandle`；
  2. `auto_elevate` 可配置（默认 `1`，同 v1.10 自动 UAC；`KKR_NO_ELEVATE=1` 可跳过；`0` 手动管理员）；`isUserAdmin()` 用 `GetTokenInformation(TokenElevation)` 避免 UAC 过滤令牌误判；`attachGame()` 保留启用自身 `SeDebugPrivilege`（平台受保护 DACL 需要）；
  3. 默认不创建可见 overlay：`renderOverlay()` 无 `drawStatus/ESP` 立即返回；`wWinMain()` 使用 `HWND_MESSAGE` 消息窗承载 TIMER；仅 `draw_status=1` 或 `[esp] enabled=1` 才创建分层顶置窗口；
  4. 中性 UI/命名：窗口标题 `Display Control`、按钮 `开启显示/关闭显示`、复选框 `视野增强/单位显示增强/叠加辅助`、互斥量 `Local\DispCtl_5a1f`、诊断/日志字符串去除明显词；界面恢复为 3 个复选框；
  5. 新增 `[runtime] data_only=1` 实验（仅 1.27a）：不解析/不写 `.text`，仅写 `[*Game.dll+0xBE4238]+0x34` 玩家的 `FogEnable(+0x14)`/`FogMaskEnable(+0x10)`；默认 `0`，未实机验证。

## 版本 profile

### 1.27a（52240）主特性 6 个站点

| 作用 | Game.dll RVA | 原字节 | 补丁字节 |
|---|---|---|---|
| 主视野显示视野外单位 | `0x1BFEE5` | `75` | `EB` |
| 显示隐身单位 | `0x370AD3` | `74` | `EB` |
| 小地图显示全部单位 | `0x3BD7E5` | `8B C6` | `33 C0` |
| 小地图背景恢复分流 | `0x3BA9A2` | `0F 84 0E 01 00 00` | `E9 0F 01 00 00 90` |
| 强制每帧整幅 256×256 背景恢复 | `0x3BAAD0` | `74 18` | `EB 18` |
| 原生英雄小地图图标 | `0x3BF12B` | `75 06` | `90 90` |

不再包含：英雄圆点判定 `0x3BF110`、全部 legacy 过滤绕过、英雄大圆点代码洞。

### 1.27b（7085）主特性 5 个站点（未实机）

| 1.27a RVA | 1.27b RVA | 原字节 | 补丁字节 | 作用 |
|---|---|---|---|---|
| `0x1BFEE5` | `0x1DDAF5` | `75` | `EB` | 主视野 |
| `0x370AD3` | `0x38E263` | `74` | `EB` | 隐身 |
| `0x3BD7E5` | `0x3DAEF5` | `8B C6` | `33 C0` | 小地图单位 |
| `0x3BAAD0` | `0x3D81E0` | `74 18` | `EB 18` | 整幅背景恢复 |
| `0x3BF12B` | `0x3DC83B` | `75 06` | `90 90` | 原生英雄图标 |

1.24e/1.26a profile 保持 v1.10 逻辑不变。

## 使用方法

1. 进入 KK / 11 / 16 的 DOTA1 对局。
2. 运行 `dist/DisplayHelper.exe`；默认 `auto_elevate=1` 会自动请求 UAC（若设 0 则手动右键以管理员运行）。
3. 点击 `开启显示`（1.27a/1.27b 一次写入 6/5 个站点）；点击 `关闭显示` 恢复原字节。
4. 退出点击 `退出并恢复补丁`。右上角 X 仅隐藏到后台。

## 配置（runtime.cfg 可选）

- `[runtime] auto_elevate=1`：默认自动 UAC；`0` 关闭自动提权。
- `[runtime] data_only=0`：1.27a 实验数据-only 原型；默认关闭、未实机。
- `[runtime] panel_hotkey_vk=0x2D`（Insert），`panel_alt_hotkey=1`（Ctrl+Alt+Q）。
- `[runtime] draw_status=0`（默认不创建可见 overlay），`overlay_only_foreground=1`。
- `[target]` / `[patches]` / `[esp]` 保持 v1.10 字段。

## 验证状态

- 继承的 v1.10 原生图标/整幅背景恢复修复经用户实测反馈；v1.11 检测面优化本身尚未在 Windows VM 重新实机验证（包括 `data_only=1`）。
- 1.24e/1.27b/1.26a 与 x64 版未单独实机验证。

## 构建

```bash
ZIG_BIN=/tmp/zigtool11/ziglang/zig ./build.sh
```

产物：`dist/DisplayHelper.exe`、`dist/DisplayHelper_x64.exe`、`dist/DisplayHelper-1.11.zip`（本分支）。
