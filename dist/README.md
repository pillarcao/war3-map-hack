# DisplayHelper v1.11-detection

基于 **v1.10-deadfix（main 2092829）** 的防检测独立分支，不改变 v1.10 主线。  
目标：在保留 v1.10 原生英雄小地图图标、整幅小地图背景恢复与死亡对象过滤修复的前提下，完成检测面优化第 1–5 项；第 6 项作为未来升级方向保留，不在本版实现。

- 分支：`v1.11-detection`
- 基线：`v1.10-deadfix` / `main` `2092829`
- 当前合并提交：`d52d15b`
- 产物：`dist/DisplayHelper.exe`（x86）、`dist/DisplayHelper_x64.exe`（x64）、`dist/DisplayHelper-1.11.zip`
- 文档索引：[DETECTION.md](DETECTION.md)（检测面 review 与第 6 项路线）、[CHANGELOG.md](CHANGELOG.md)

---

## 1. 支持版本与补丁集

| 平台 / 版本 | Game.dll build | profile | 状态 |
|---|---:|---|---|
| KK / 16，1.27a | 52240 | 主特性 7 个必选站点；原生英雄图标专用 | v1.10 相关修复已实测；v1.11 防检测改动待回归 |
| 11，1.27b | 7085 | 主特性 6 个必选站点；原生英雄图标专用 | 官方 DLL 字节校验，未实机 |
| 11，1.24e | 6387 | 原 v1.10：2 迷雾 + 8 单位站点 | 静态校验，未实机 |
| 旧版兼容 1.26a | 6401 | 原 v1.10：2 站点 | 静态校验 |
| 1.36 / Reforged | — | 无 `Game.dll`，拒绝写入 | 显示不兼容 |

### 1.1 1.27a（52240）7 个必选站点

| 作用 | RVA | 原字节 | 补丁字节 |
|---|---|---|---|
| 主视野显示视野外单位/模型 | `0x1BFEE5` | `75` | `EB` |
| 显示隐身单位 | `0x370AD3` | `74` | `EB` |
| 小地图显示全部单位 | `0x3BD7E5` | `8B C6` | `33 C0` |
| 小地图背景恢复分流 | `0x3BA9A2` | `0F 84 0E 01 00 00` | `E9 0F 01 00 00 90` |
| 每帧整幅 256×256 背景恢复 | `0x3BAAD0` | `74 18` | `EB 18` |
| 视野外可见性过滤（+0x20 bit1） | `0x3BDB11` | `0F 84 AC 04 00 00` | `90×6` | 仅恢复视野外单位可见性，保证雾外英雄进入原生图标分支；不恢复 0x3BDB07 死亡对象跳过 |
| 原生英雄小地图图标 | `0x3BF12B` | `75 06` | `90 90` |

说明：

- `0x3BA9A2` 强制进入 `0x3BAAB6` 背景恢复路径；`0x3BAAD0` 强制跳过 `[ebx+0x640]` 偏移计算，固定 `eax=0x40000`、`edx/edi` 从行 0 开始，修复普通小兵/单位移动与死亡残影；
- `0x3BF12B` 是 `0x3BF110` 原生英雄图标判定中的 `jne`：NOP 后 rawcode `A-Z` 英雄必返回 1，进入 `updateMiniMap` 原生图标队列分支；
- 不再写 `0x3BF110`（圆点模式），也不再有英雄大圆点代码洞；
- **全部 legacy 过滤绕过站点已移除**（`0x3BDBC3/0x3BDB07/0x3BDB11/0x3BDB3D/0x3BDB47/0x3BDB56` 等），恢复死亡/隐藏对象原始跳过逻辑；
- 不启用点击旁路 `0x6516A3`，只做显示。

### 1.2 1.27b（7085）6 个必选站点

| 1.27a RVA | 1.27b RVA | 原字节 | 补丁字节 | 作用 |
|---|---|---|---|---|
| `0x1BFEE5` | `0x1DDAF5` | `75` | `EB` | 主视野 |
| `0x370AD3` | `0x38E263` | `74` | `EB` | 隐身 |
| `0x3BD7E5` | `0x3DAEF5` | `8B C6` | `33 C0` | 小地图单位 |
| `0x3BAAD0` | `0x3D81E0` | `74 18` | `EB 18` | 整幅背景恢复 |
| `0x3BDB11` | `0x3DB221` | `0F 84 AC 04 00 00` | `90×6` | 视野外可见性过滤 |
| `0x3BF12B` | `0x3DC83B` | `75 06` | `90 90` | 原生英雄图标 |

1.27b 未实机验证；1.24e/1.26a 保持 v1.10 原逻辑。

---

### 1.3 可选英雄大圆点

界面复选框 `英雄大圆点（可选，仅 1.27a/1.27b）`；勾选时 `setHeroDot()` 应用 3 个站点：`0x3BF110`（强制圆点 predicate）、`0x3BDBB1`（call 0x66EA60 重定向到 0x4CEEB2）、`0x4CEEB2`（34 字节 stub，rawcode A-Z 返回 1）；1.27b 对应 `0x3DC820`/`0x3DB2C1`/`0x808F32`。取消勾选恢复原字节。

## 2. 检测面优化（1–5 已完成）

### 2.1 第 1 项：数据-only 原型（实验，默认关闭）

新增 `runtime.cfg`：

```ini
[runtime]
data_only=0   ; 0=默认关闭；1=仅 1.27a 启用数据-only 实验
```

`data_only=1` 时：

- `configureProfile()` 不解析、不写入任何 `.text` 站点，直接标记 profile 为可用；
- `setFog()/setUnitVisibility()` 走 `dataOnlySetFog()`：
  - `game = *(Game.dll + 0xBE4238)`
  - `playerData = *(game + 0x34)`
  - `playerData + 0x14`（FogEnable）写 0
  - `playerData + 0x10`（FogMaskEnable）写 0
- 关闭显示或退出时写回开启前保存的原值；
- 500ms 自愈路径在数据模式下只重写上述两个字段，不调用 `VirtualProtectEx`、不写代码页；
- 该原型仅 1.27a，未实机验证，默认关闭，不影响现有代码补丁路径；
- 若实测不足（仍需单位可见掩码/其他数据字段），属于后续扩展。

### 2.2 第 2 项：最小、确定的代码补丁集

- 1.27a 固定 7 个必选站点；1.27b 固定 6 个必选站点；
- 已删除 v1.10 中盲加的 6 个过滤绕过站点：
  - 1.27a：`0x3BDBC3/0x3BDB07/0x3BDB11/0x3BDB3D/0x3BDB47/0x3BDB56`
  - 1.27b：`0x3DB2D3/0x3DB217/0x3DB221/0x3DB24D/0x3DB257/0x3DB266`
- 删除 `0x3BDB07`（对象 `+0x20` 非零跳过）与 `0x3BDB47`（`+0x60` bit0 跳过）等，恢复死亡/隐藏对象原判断，避免死亡图标/圆点被持续绘制；
- 删除英雄圆点模式（`0x3BF110/0x3DC820`）与英雄大圆点代码洞/弹窗逻辑，只保留原生图标。

### 2.3 第 3 项：默认隐藏 overlay

- `renderOverlay()` 开头：`if (!g_cfg.drawStatus && !g_espOn) { 隐藏已有 overlay; return; }`，默认不再每 33ms 创建整幅客户区 GDI 位图；
- `wWinMain()` 只有 `[runtime] draw_status=1` 或 `[esp] enabled=1` 时才创建可见 `WS_EX_TOPMOST|WS_EX_LAYERED` overlay；
- 默认模式使用 `HWND_MESSAGE` 消息窗（style 0）承载 33ms TIMER，不产生可见顶置窗口；
- 消息窗仍负责 `attachGame`、热键轮询、`updatePanelUi`，不影响控制台功能。

### 2.4 第 4 项：句柄与提权收敛

- 长期游戏句柄 `g_proc`：`PROCESS_VM_READ | PROCESS_QUERY_INFORMATION`；
- `writeProtected()` 每次写代码页：
  - 临时 `OpenProcess(PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION | PROCESS_QUERY_INFORMATION)`；
  - `VirtualProtectEx` → `WriteProcessMemory` → `FlushInstructionCache` → 恢复保护；
  - 末尾 `CloseHandle()`；不再长期持有 `VM_WRITE/VM_OPERATION`；
- `attachGame()` 仍调用 `enableDebugPrivilege()` 启用当前进程自身 `SeDebugPrivilege`（平台 `war3.exe` DACL 受保护，不启用会 OpenProcess err=5；只调整自身令牌，不写游戏进程）；
- 自动提权可配置：
  - `[runtime] auto_elevate=1` 默认同 v1.10：非管理员双击自动 `ShellExecuteW("runas")` 弹 UAC；
  - `KKR_NO_ELEVATE=1` 可临时跳过；
  - `auto_elevate=0` 不自动 UAC，由用户右键以管理员身份运行（写失败诊断给出 err=5）；
- `isUserAdmin()` 使用 `GetTokenInformation(TokenElevation)` 判断当前进程是否已提升，避免 UAC 过滤令牌下 `CheckTokenMembership` 误判。

### 2.5 第 5 项：静态字符串与命名清理

- 窗口标题：`Display Control`；
- 按钮：`开启显示` / `关闭显示`；
- 复选框：`视野增强`、`单位显示增强`、`叠加辅助`（ESP 未标定默认禁用）；
- 状态行：`显示：未开启/部分开启/已开启`；
- 互斥量：`Local\DispCtl_5a1f`；
- 诊断/日志字符串去除 `DisplayHelper/开图/全图/ESP` 等明显词（保留 `runtime.cfg`/`runtime.log` 配置文件名兼容）；
- 诊断信息包含 `nativeHeroIcon`、`heroDotSafe/heroDotOn` 等兼容字段（大圆点 UI 已移除）。

---

## 3. 使用方法

1. 进入 KK / 11 / 16 的 DOTA1 对局，建议游戏窗口化/无边框。
2. 运行 `dist/DisplayHelper.exe`（默认 `auto_elevate=1` 会自动请求 UAC；`auto_elevate=0` 时需右键管理员运行）。
3. 控制台状态显示 `已连接 PID … · Game.dll 1.27.0.52240 · 显示：未开启`。
4. 点击 **开启显示**：写入当前 profile 全部 6/5 个站点；全部开启后按钮变为 **关闭显示**。
5. 退出点击 **退出并恢复补丁**：恢复仍为 patch 字节的站点并关闭句柄。右上角 X 只隐藏到后台。

热键：

| 热键 | 作用 |
|---|---|
| `Insert` | 显示/隐藏控制台（可配置 `panel_hotkey_vk`） |
| `Ctrl+Alt+Q` | 备用面板显隐组合（可关） |
| `Ctrl+Alt+F9` / `Ctrl+Alt+F10` | 1.27a/1.27b：切换联合显示；1.24e/1.26a：视野/单位独立切换 |
| `Ctrl+Alt+F11` | 叠加辅助开关（仅 ESP 标定且配置启用时有效） |

---

## 4. 配置（runtime.cfg 可选）

模板见 [runtime.cfg.example](runtime.cfg.example)。所有默认值已内嵌，不创建配置文件也能运行。

| 节 | 键 | 默认 | 说明 |
|---|---|---|---|
| target | process / window_title | war3.exe / Warcraft III | 进程名与窗口标题回退 |
| patches | fog_aob / fog_orig / fog_patch / fog_preferred_rva / fog_fallback_rva | 1.26a 内置值 | 仅覆盖 1.26a profile |
| patches | unit_rva / unit_orig / unit_patch | 1.26a 内置值 | 仅覆盖 1.26a profile |
| esp | enabled / unit_list_rva / matrix_ptr_rva 等 | 0 | ESP 未标定保持关闭 |
| runtime | auto_elevate | `1` | 1=默认自动 UAC；0=手动右键管理员；`KKR_NO_ELEVATE=1` 临时跳过 |
| runtime | data_only | `0` | 1=1.27a 数据-only 实验（不写 .text）；未实机验证 |
| runtime | panel_hotkey_vk | `0x2D` Insert | 面板主热键 VK；0 停用 |
| runtime | panel_alt_hotkey | `1` | 是否启用 Ctrl+Alt+Q 备用 |
| runtime | draw_status | `0` | 1=创建可见 overlay 并画状态文字；0=仅 message-only 消息窗 |
| runtime | overlay_only_foreground | `1` | 仅游戏前台时显示 overlay |

`KKR_DEBUG=1` 时写 `runtime.log`；正常使用不写盘。

---

## 5. 构建与产物

```bash
cd kk-dota-reveal
ZIG_BIN=/tmp/zigtool11/ziglang/zig ./build.sh
```

输出：

```text
dist/DisplayHelper.exe            x86 主程序
dist/DisplayHelper_x64.exe        x64 备用程序
dist/DisplayHelper-1.11.zip       发布包（含 README/CHANGELOG/DETECTION/使用说明）
```

也提供 `build_windows.bat`（MSVC/CMake）与 `build_mingw.bat`（MinGW）。

---

## 6. 验证状态与已知限制

- 已实测（继承自 v1.10 / KK + War3 1.27.0.52240）：视野外敌方英雄显示、小地图残影/死亡修复经用户反馈；
- v1.11 防检测改动（只读长期句柄、临时写句柄、默认隐藏 overlay、可配置提权、中性字符串）与 `data_only=1` 尚未在 Windows VM 重新实机验证；
- 1.24e、1.27b、1.26a、x64 版未单独实机验证；
- 外部进程方案无法消除“存在一个进程读写 war3.exe”的事实；短句柄只降低持续性，平台内核 `ObRegisterCallbacks`/句柄审计仍可看到瞬时写句柄；
- `.text` 站点仍可被代码段 CRC/特征扫描发现；本版将站点压到 6/5 个并去除代码洞/legacy 绕过；
- `data_only=1` 是下一步验证方向；若效果不足需扩展单位可见掩码等数据字段；
- `verifyActivePatches()` 每 500ms 重写被还原站点仍无重试上限/退避，后续可加 3 次后停用与退避；
- ESP 未标定默认关闭；1.36/Reforged 不支持。

---

## 7. 后续升级方向（第 6 项，未实现）

第 6 项仅作为 **未来升级方向** 记录，当前代码不包含：

1. **进程内方案**：DLL 注入 / manual map / 无模块 shellcode / 线程或 hook，避免外部进程长期 `VM_WRITE` 句柄和 `VirtualProtectEx`；但会引入模块、线程、内存分配、PEB/模块枚举等新特征，复杂度和维护成本高；
2. **内核/驱动方案**：驱动级 `ObRegisterCallbacks` 隐藏句柄访问、保护/隐藏内存修改，只在确认平台有内核级反作弊且前 5 项仍无法解决时评估；涉及驱动签名、HVCI、平台驱动冲突和高风险维护；
3. **中间方案**：只读 `VM_READ` + 外部 overlay 渲染（不改 `.text`、不写内存），但需要解决 minimap 屏幕坐标映射与 overlay 自身窗口特征。

详细检测面分析与第 6 项评估见 [DETECTION.md](DETECTION.md)。
