# DisplayHelper — KK / 11 / 16 平台 DOTA1 6.83d 开图工具（War3 1.24e / 1.26a / 1.27a / 1.27b）

Windows x86/x64 外部进程工具：`OpenProcess` + `ReadProcessMemory` / `WriteProcessMemory` + 置顶 GDI 分层叠加层。
不注入 DLL、不开远程线程、不加载驱动；只修改本机 `war3.exe` 内存映像中的可见性相关代码点，退出时写回原始字节，磁盘上的 `Game.dll` 不变。

> **当前版本：v1.10**（2026-12-18；新增 1.27a/1.27b 小地图敌方英雄可见补丁 + 可选英雄大圆点开关）。实机通过：Windows 虚拟机 + **KK 平台 + Warcraft III 1.27.0.52240**：v1.3 主视野/基础开图通过；v1.10 视野外敌方英雄显示及可选英雄大圆点勾选/取消经用户实测通过。1.24e/1.27b/1.26a 分支与 x64 版做了静态校验，未单独实机测试。
> 本文件面向使用与维护；完整版本历史见 [CHANGELOG.md](CHANGELOG.md)。源码 `src/main.cpp` 头部有详细的架构/profile/扩展说明。

---

## 1. 支持平台与版本

| 平台 | 常用 War3 版本 | Game.dll build | profile 行为 | 验证状态 |
|---|---|---|---|---|
| KK | 1.27a | `52240` | 联合“全图视野”（1.27a 11+2 可选 / 1.27b 10+2 可选） | **已实机通过** |
| 16（官方要求 1.27a） | 1.27a | `52240` | 同上 | 与 KK 同代码路径 |
| 11（经典 DOTA 房） | 1.24e | `6387` | 迷雾 + 单位可见两组独立开关（共 10 站点） | 静态校验，未实机 |
| 11（1.27b 模式） | 1.27b | `7085` | 联合“全图视野”（1.27a 11+2 可选 / 1.27b 10+2 可选） | 官方 DLL 模式校验，未实机 |
| 兼容旧版 | 1.26a | `6401` | 迷雾 + 单位可见两组独立开关 | 静态校验 |
| 不支持 | 1.36 / Reforged | 无 `Game.dll` | 无 profile，显示不兼容 | — |

版本识别顺序：`fileBuildNumber()` 读取 PE `VS_FIXEDFILEINFO`（`dwFileVersionLS/dwProductVersionLS` 四个 16 位字段查 `6387/6401/7085/52240`）；未知版本依次尝试 `1.26a → 1.27a → 1.27b → 1.24e` 的全站点精确字节匹配。

进程发现顺序：`war3.exe` → `Warcraft III.exe` / `Warcraft3.exe` / `War3.exe` → 窗口标题 `Warcraft III` 回退；同一 PID 有多个顶层窗口时选客户区面积最大的可见窗口；图像叠加层前台判断按 PID 匹配。

---

## 1.1 KK 平台小地图不显示敌方英雄（v1.10 已修复）

现象：开图后小地图能看到小兵/建筑等普通单位圆点，但敌方英雄连圆点/图标都没有。原因是 1.27a `updateMiniMap`（Game.dll RVA `0x3BD740`）在插入 Hero marker 前有多处短路过滤（alt-icon 标记、+0x60 bit0、HideOnMinimap、HideHeroMinimap），雾外敌方英雄在这些分支被跳过。

v1.10 在 1.27a profile 增加 7 个补丁并纳入“全图视野”联合开关（10 个站点一起开关）：

| 站点 RVA | 原字节 | 补丁字节 | 作用 |
|---|---|---|---|
| `0x3BDBC3` | `74 2F` | `EB 2F` | 隐藏/隐身 +0x5F bit0 块改为无条件跳到普通插入路径 |
| `0x3BDB07` | `0F 85 B6 04 00 00` | `90 90 90 90 90 90` | 忽略对象 +0x20 非零跳过 |
| `0x3BDB11` | `0F 84 AC 04 00 00` | `90 90 90 90 90 90` | 忽略 +0x20 bit1 可见性跳过（视野外英雄关键项） |
| `0x3BDB3D` | `0F 85 7A 04 00 00` | `90 90 90 90 90 90` | 忽略 +0x280 的 `0x200` alt-icon 跳过 |
| `0x3BDB47` | `0F 85 70 04 00 00` | `90 90 90 90 90 90` | 忽略 +0x60 bit0 跳过 |
| `0x3BDB56` | `0F 85 61 04 00 00` | `90 90 90 90 90 90` | 忽略 HideOnMinimap 跳过 |
| `0x3BF12B` | `75 06` | `90 90` | 忽略 HideHeroMinimap，英雄进入图标/圆点插入路径 |

**可选英雄大圆点（默认关闭）**：连上游戏后勾选面板的“英雄大圆点（可选，独立开关，比普通单位大）”，或把 exe 同目录 `runtime.cfg` 的 `[runtime]` 加 `hero_dot=1`。它独立于“全图视野”开关，关闭/重新连接会恢复站点；不勾选时英雄保持普通大小圆点。

1.27b 对应站点：`0x3DB2D3`（`74 2F → EB 2F`）、`0x3DB217`（`0F 85 B6 04 00 00 → 90×6`）、`0x3DB221`（`0F 84 AC 04 00 00 → 90×6`）、`0x3DB24D`、`0x3DB257`、`0x3DB266`（同样 `0F 85 .. → 90×6`）、`0x3DC820`（`85 C9 74 → 33 C0 C3`）。

KK 官方 FAQ 的“游戏设置 → 新版 UI 效果”主要控制英雄**头像/名字**是否显示；v1.10 的补丁解决英雄单位本身（圆点或头像）完全不出现的问题，与新版 UI 开关无关。若希望显示英雄头像而不是普通圆点，可按官方 FAQ 打开新版 UI 效果：<https://www.kkdzpt.com/article/arA8nJDMfcnGMXKXFHHCEg>。

---

## 2. 快速开始

1. 进入平台（KK/11/16）的 DOTA 6.83d 对局，建议游戏窗口化/无边框。
2. 双击 [dist/DisplayHelper.exe](dist/DisplayHelper.exe)（x86 主版；Windows 11 ARM/64 位可试 x64 备用版），UAC 自动提权。
3. 控制台显示后顶部状态为“已连接 PID … · Game.dll 1.27.0.52240/… · 开图：未开启”，此时**尚未写补丁**。
4. 点击 **一键开启开图**（同时打开当前 profile 的全部可见性补丁）；全部开启后按钮变为 **关闭开图**。
5. 退出：点击 **退出并恢复补丁**，会写回所有仍为补丁字节的站点并关闭句柄。右上角 X 只是隐藏到后台。

### 热键

| 热键 | 作用 |
|---|---|
| `Insert`（默认主热键） | 显示/隐藏控制台；隐藏或最小化后按一次 `SW_RESTORE → 置顶 → BringWindowToTop → SetForegroundWindow` 恢复 |
| `Ctrl+Alt+Q`（备用，可关） | 与主热键等价的面板显隐备用组合 |
| `Ctrl+Alt+F9` / `Ctrl+Alt+F10` | 1.27a/1.27b：两者等价，统一切换联合“全图视野”；1.24e/1.26a：分别切换迷雾移除 / 单位可见 |
| `Ctrl+Alt+F11` | ESP 开关（仅 `espCalibrated()` 为真时有效；默认未标定关闭） |

- 热键为 `GetAsyncKeyState` 全局轮询（33 ms 周期 + 上升沿），不调用 `RegisterHotKey`、不装钩子。
- 视野热键仅在 `war3.exe` 进程或控制台为前台时响应；面板显隐热键全局响应。
- 面板热键可在可选 `runtime.cfg` 的 `[runtime]` 修改：`panel_hotkey_vk=0x2D`（Insert；`0`=停用主热键），`panel_alt_hotkey=1`（是否允许 Ctrl+Alt+Q 备用）。
- 无独立 Insert 的笔记本：用 `Fn` 映射的 Insert、关闭 NumLock 的小键盘 `0`、`Win+R → osk → Ins`，或在配置里把 `panel_hotkey_vk` 改成其它 VK 码（如 `0x2C` PrintScreen、`0x5A` F11 等；具体键需避开游戏热键）。

---

## 3. 图形控制台（v1.8）

- **顶部状态行**：`等待游戏启动` / `已连接 PID · Game.dll 1.24.4.6387/1.26.0.6401/1.27.0.52240/1.27.1.7085 · 开图：未开启/部分开启/已开启` / `不兼容` / `部分指令字节校验失败`。
- **大按钮**：`一键开启开图` / `关闭开图`。
- **复选框**：
  - 1.24e：`迷雾移除（主视野+小地图） Ctrl+Alt+F9`、`单位可见（含隐身/小地图） Ctrl+Alt+F10`（独立，可分别开关）
  - 1.26a：`战争迷雾移除 Ctrl+Alt+F9`、`全阵营单位可见 Ctrl+Alt+F10`（独立）
  - 1.27a/1.27b：`全图视野（主视野 + 小地图 + 隐身）`；第二复选框禁用并与它同步
  - ESP：偏移未标定时禁用
- **重新连接 / 重新应用**：`detachGame → attachGame → 成功且校验通过则同时开启当前 profile 的两组/联合特性`。游戏重启导致 PID 变化或状态为未开启时使用。
- **退出并恢复补丁**：写回原字节、关闭句柄、退出进程（单实例互斥量同时释放）。
- **底部热键提示**：根据 `runtime.cfg` 动态显示 `面板热键：Insert / Ctrl+Alt+Q` 等。
- **诊断区（v1.8）**：面板底部实时显示最近诊断/错误，绿色“正常”、红色“错误”、深蓝提示。示例：
  - `错误：OpenProcess(PID 1234) 失败 err=5（请以管理员运行；err=5 通常为平台拒绝句柄）`
  - `错误：VirtualProtectEx 失败 0x6F740930 err=5（代码页不可写/被平台拦截）`
  - `错误：1.27a profile 站点 127-mainmap 字节不符 RVA=0x1BFEE5`
  - `错误：检测到 build 12345，但字节不匹配已知 1.24e/1.26a/1.27a/1.27b profile`
  - `正常：PID 1234，build 52240，站点校验通过，等待开启`
- **复制诊断信息（v1.8）**：把状态行、诊断、PID、Game.dll base/size、detectedBuild/activeBuild/versionOk/buildOk/fogSafe/unitSafe、开关状态、热键配置复制到剪贴板，便于反馈。

---

## 4. 配置文件（可选）

程序内嵌全部默认值；正常使用**不需要** `runtime.cfg`，只有 `KKR_DEBUG=1` 时才写 `runtime.log`。模板见 [runtime.cfg.example](runtime.cfg.example)。

| 节 | 键 | 默认 | 说明 |
|---|---|---|---|
| target | process / window_title | war3.exe / Warcraft III | 进程名首选项与窗口标题回退 |
| patches | fog_aob / fog_orig / fog_patch / fog_preferred_rva / fog_fallback_rva | 1.26a 值 | 仅覆盖 1.26a profile |
| patches | unit_rva / unit_orig / unit_patch | 1.26a 值 | 仅覆盖 1.26a profile |
| esp | enabled / unit_list_rva / matrix_ptr_rva | 0 | ESP 未标定时保持 0 |
| runtime | panel_hotkey_vk | `0x2D` Insert | 面板主热键虚拟键码；0 停用 |
| runtime | panel_alt_hotkey | `1` | 是否允许 Ctrl+Alt+Q 作为备用面板显隐 |
| runtime | draw_status | 0 | 是否在叠加层画调试状态文字 |
| runtime | overlay_only_foreground | 1 | 仅游戏为前台时显示叠加层 |

调试：`set KKR_DEBUG=1` 后运行，同目录生成 `runtime.log`；日志含 `attached`, `profile: detectedBuild/activeBuild/versionOk/fogSitesSafe/unitSitesSafe/patchesAllowed`, `DIAG:` 等。

---

## 5. 版本 profile 与补丁表

### 5.1 1.27.0.52240（1.27a；KK 已实测）

1.27a 联合“全图视野”11 个必选站点全部生效才能开启（1.27b 当前 10 个必选）；另有 2 个可选英雄大圆点站点（默认关闭，独立开关）：

| 作用 | Game.dll RVA | 原字节 | 补丁字节 | 说明 |
|---|---|---|---|---|
| 主视野显示视野外单位/模型 | `0x1BFEE5` | `75` (`jne +34`) | `EB` (`jmp +34`) | 跳过玩家可见性分支 |
| 显示隐身单位 | `0x370AD3` | `74` (`je +26`) | `EB` (`jmp +26`) | 隐身/可见性分支绕过 |
| 小地图显示全部单位 | `0x3BD7E5` | `8B C6` (`mov eax,esi`) | `33 C0` (`xor eax,eax`) | 小地图单位层不过滤 |
| 小地图隐藏/隐身标志块 | `0x3BDBC3` | `74 2F` | `EB 2F` | 无条件跳过 +0x5F 块，进入普通插入路径 |
| 小地图英雄对象标志过滤 | `0x3BDB07` | `0F 85 B6 04 00 00` | `90×6` | 忽略对象 +0x20 非零跳过 |
| 小地图英雄可见性过滤 | `0x3BDB11` | `0F 84 AC 04 00 00` | `90×6` | 忽略 +0x20 bit1 可见性跳过 |
| 小地图英雄 alt-icon 过滤 | `0x3BDB3D` | `0F 85 7A 04 00 00` | `90×6` | 忽略 +0x280 的 0x200 跳过 |
| 小地图英雄 +0x60 过滤 | `0x3BDB47` | `0F 85 70 04 00 00` | `90×6` | 忽略 +0x60 bit0 跳过 |
| 小地图 HideOnMinimap 过滤 | `0x3BDB56` | `0F 85 61 04 00 00` | `90×6` | 忽略 HideOnMinimap 跳过 |
| 小地图 HideHeroMinimap 过滤 | `0x3BF110` | `85 C9 74` | `33 C0 C3` | 英雄判定恒返回 0，强制英雄走普通圆点路径 |
| `0x3BA9A2` | `0F 84 0E 01 00 00` | `E9 0F 01 00 00 90` | 小地图每帧强制整幅背景恢复（0x40000 字节），清除移动/死亡残影 |
| `0x3BDBB1`（可选） | `E8 AA 0E 2B 00` | `E8 FC 12 11 00` | 调用改到代码洞 0x4CEEB2（判断 uppercase rawcode → 大圆点，否则跳回原 0x66EA60） |
| `0x4CEEB2`（可选） | `CC×34` | 34 字节 stub | 英雄返回 1（大圆点），非英雄 tail-jump 0x66EA60 |

参考补丁表中的点击旁路 `0x6516A3`（`75 -> EB`）**故意不启用**：只做显示，不开放迷雾内点击。

### 5.2 1.27.1.7085（1.27b）

官方原版 Game.dll 1.27.1.7085 SHA-256：`d51e5680243fc90e19c9d6074f7fac433c466d3cf5f46e2364291725574d8236`。十二处为 1.27a 站点在该 DLL 中的字节模式等价点（均未实机验证）：

| 1.27a RVA | 1.27b RVA | 原字节 | 补丁字节 | 作用 |
|---|---|---|---|---|
| `0x1BFEE5` | `0x1DDAF5` | `75` | `EB` | 主视野单位/模型 |
| `0x370AD3` | `0x38E263` | `74` | `EB` | 隐身单位 |
| `0x3BD7E5` | `0x3DAEF5` | `8B C6` | `33 C0` | 小地图单位 |
| `0x3BDBC3` | `0x3DB2D3` | `74 2F` | `EB 2F` | 隐藏/隐身标志块跳过 |
| `0x3BDB07` | `0x3DB217` | `0F 85 B6 04 00 00` | `90×6` | 英雄对象 +0x20 非零过滤 |
| `0x3BDB11` | `0x3DB221` | `0F 84 AC 04 00 00` | `90×6` | 英雄 +0x20 可见性过滤 |
| `0x3BDB3D` | `0x3DB24D` | `0F 85 7A 04 00 00` | `90×6` | 英雄 alt-icon 过滤 |
| `0x3BDB47` | `0x3DB257` | `0F 85 70 04 00 00` | `90×6` | 英雄 +0x60 过滤 |
| `0x3BDB56` | `0x3DB266` | `0F 85 61 04 00 00` | `90×6` | 英雄 HideOnMinimap 过滤 |
| `0x3BF110` | `0x3DC820` | `85 C9 74` | `33 C0 C3` | 英雄判定恒返回 0，走普通圆点路径 |
| `0x3BDBB1`（可选） | `0x3DB2C1` | `E8 CA 0E 2B 00` | `E8 6C DC 42 00` | 调用改到 1.27b 代码洞 0x808F32（英雄大圆点） |
| `0x4CEEB2`（可选） | `0x808F32` | `CC×34` | 34 字节 stub（英雄返回 1，否则跳回 0x68C190） |

### 5.3 1.24.4.6387（1.24e，11 平台经典房）

来源：公开 `HackOn_124E` / `HackOff_124E` 原字节/补丁表；`fogSites` 2 个、`unitSites` 8 个（未实机验证）：

| 分组 | RVA | 原字节 | 补丁字节 | 作用 |
|---|---|---|---|---|
| 迷雾 | `0x74D1B9` | `8A 90 <base+0xAB7E6C>` | `B2 00 90 90 90 90` | 主地图迷雾（原字节含绝对指针，运行时重建） |
| 迷雾 | `0x357065` | `88 01` | `90 90` | 小地图迷雾 |
| 单位 | `0x39EBBC` | `74` | `75` | 主视野单位分支 |
| 单位 | `0x3A2030` | `EB 09` | `90 90` | NOP |
| 单位 | `0x3A20DB` | `23 CA` | `90 90` | NOP |
| 小地图 | `0x361F7C` | `01` | `00` | 小地图单位 |
| 隐身 | `0x362391` | `85` | `3B` | 隐身判断 |
| 隐身 | `0x362394` | `84` | `85` | 隐身判断 |
| 隐身 | `0x39A51B` | `8B 97 98 01 00 00` | `90×6` | NOP |
| 隐身 | `0x39A52E` | `0F B7 00 55 50 56 E8 F7 7B 00 00` | `90×8 33 C0 40` | 固定返回 1 |

### 5.4 1.26.0.6401（1.26a）

样本：`Game.dll` MD5 `ba5a2fe39f08a8272ddb1a45dfb62569`，ImageBase `0x6F000000`。

| 功能 | RVA | 原字节 | 补丁字节 | 说明 |
|---|---|---|---|---|
| 移除战争迷雾 | `0x740930` | `8B 81 70 09 00 00` | `33 C0 90 90 90 90` | `mov eax,[ecx+970h]` → `xor eax,eax; nop*4`，布尔 getter 恒返回 false |
| 全阵营单位可见 | `0x3A1563` | `66 8B 0C 41` | `66 B9 0F 00` | `mov cx,[ecx+eax*2]` → `mov cx,000Fh`，16 玩家掩码 |

1.26a 的 `fog` 站点优先 `fog_preferred_rva=0x740930` 并校验字节；失败时再试显式 `fog_fallback_rva`；未配置 fallback 时做 AOB 扫描，只有唯一命中才接受（该 DLL 中 `8B 81 70 09 00 00` 共有 5 处命中，多命中拒绝）。

---

## 6. 补丁模型与架构（维护摘要）

完整说明在 `src/main.cpp` 文件头注释。核心不变量：

- `SiteState{addr, orig, patch, safe}`：当前字节只允许等于 `orig` 或 `patch`（后者=上次强杀残留）；未知字节使该特性拒绝写入并锁定。
- 启动只附着/校验/清理残留，不自动开图（`attachGame → configureProfile → resolveXXXSites → restoreAllSites`）。
- 开图 `setFeatureState()`：先读全部站点预校验，再逐点写 patch/orig；中途失败回滚本次已写站点；`g_fogOn/g_unitOn` 只反映真实写入成功。
- 运行中 `verifyActivePatches()` 每 500 ms 校验已启用站点：被外部还原成 orig 则重打；未知字节则停用并锁定。**当前没有重试上限/退避**（已知待改进项，见第 8 节）。
- 退出 `detachGame()` 仅把当前仍等于 patch 的站点写回 orig，然后关闭句柄；强杀残留由下次启动清理。
- 1.27a/1.27b 为联合 profile：`isCombinedProfile()` 为真，F9/F10 互为别名，`g_fogOn` 与 `g_unitOn` 同步镜像；1.24e/1.26a 为独立 fogSites/unitSites。
- 单 UI 线程：33 ms `WM_TIMER` 中依次 `pollHotkeys → attach/detach/verify → renderOverlay → updatePanelUi`；没有工作线程、远程线程或驱动。

---

## 7. 编译 / 一键构建脚本

仓库提供三套一键脚本，任选其一（产物都写入 `dist/`）：

### 7.1 macOS / Linux 交叉编译（推荐，与发布版一致）

```bash
./build.sh
```

脚本做的事：

1. 若未安装 Zig 0.11，使用 Python `pip` 自动安装 `ziglang==0.11.0` 到项目本地 `.tools/`（默认清华镜像，可用 `PIP_INDEX_URL` 覆盖）；
2. 用 `x86-windows-gnu` 构建 `dist/DisplayHelper.exe`；
3. 用 `x86_64-windows-gnu` 构建 `dist/DisplayHelper_x64.exe`；
4. 复制 README/CHANGELOG，生成两份 `.sha256.txt`，打包 `dist/DisplayHelper-1.9.zip`。

环境变量：

```bash
# 用已有的 Zig 0.11.x，避免下载（必须是 0.11.x，才会链 msvcrt.dll）
ZIG_BIN=/path/to/zig-0.11/zig ./build.sh
```

依赖：`bash`、`python3`、`pip`（自动安装 Zig 时）、`xz` 等常规工具；不需要 Windows SDK，不需要 Wine。

手动等价命令：

```bash
python3 -m pip install --target .tools -i https://pypi.tuna.tsinghua.edu.cn/simple ziglang==0.11.0
export ZIG_GLOBAL_CACHE_DIR="$PWD/.cache/zig/global" ZIG_LOCAL_CACHE_DIR="$PWD/.cache/zig/local"
ZIG="$PWD/.tools/ziglang/zig"
"$ZIG" c++ -target x86-windows-gnu -std=c++17 -O2 -s \
  -DKKR_WINMAIN_WRAPPER -Wl,--subsystem,windows -Wl,--entry=WinMainCRTStartup \
  src/main.cpp -o dist/DisplayHelper.exe \
  -lpsapi -lversion -luser32 -lgdi32 -lshell32 -ladvapi32 -static
"$ZIG" c++ -target x86_64-windows-gnu -std=c++17 -O2 -s \
  -DKKR_WINMAIN_WRAPPER -Wl,--subsystem,windows -Wl,--entry=WinMainCRTStartup \
  src/main.cpp -o dist/DisplayHelper_x64.exe \
  -lpsapi -lversion -luser32 -lgdi32 -lshell32 -ladvapi32 -static
```

> **为什么固定 Zig 0.11**：Zig 0.11 的 `x86-windows-gnu` 默认链 `msvcrt.dll`，兼容性最好（Win7/精简 VM 不依赖 `api-ms-win-crt-*`）；Zig 0.13 默认改链 UCRT API set，会重现早期“VM 里无法启动”的问题。`-DKKR_WINMAIN_WRAPPER` 与源文件末尾的 `WinMain` 包装器是 0.11 的入口适配，不要删除。

### 7.2 Windows 原生 MSVC 一键编译

环境：Windows + CMake（PATH 中）+ Visual Studio 2019/2022 或 Build Tools（Desktop development with C++）。

```bat
build_windows.bat          :: 默认 Win32 (x86) -> dist\DisplayHelper.exe
build_windows.bat x64      :: x64 -> dist\DisplayHelper_x64.exe
```

脚本等价于：

```bat
cmake -S . -B build_Win32 -A Win32
cmake --build build_Win32 --config Release
copy build_Win32\Release\DisplayHelper.exe dist\DisplayHelper.exe
```

`CMakeLists.txt` 已配置：目标 `DisplayHelper`（WIN32 子系统）、C++17、`/W4 /permissive- /utf-8`、链接 `psapi version user32 gdi32 shell32 advapi32`、静态 MSVC 运行库（`/MT`）。注意：MSVC 使用静态运行库 `/MT`（UCRT 静态链接），在 Win10/11 正常；若目标 VM 是 Windows 7 或缺少 UCRT 的精简系统，请用 7.1 的 Zig 0.11 MSVCRT 构建或 7.3 的 MinGW 构建。

### 7.3 Windows 原生 MinGW-w64 一键编译（x86，MSVCRT 类工具链）

环境：MSYS2 / MinGW-w64，`i686-w64-mingw32-g++` 在 PATH 中：

```bat
build_mingw.bat
```

等价命令：

```bat
i686-w64-mingw32-g++ -std=c++17 -O2 -s -DKKR_WINMAIN_WRAPPER -static ^
  -Wl,--subsystem,windows -Wl,--entry=WinMainCRTStartup ^
  src\main.cpp -o dist\DisplayHelper.exe ^
  -lpsapi -lversion -luser32 -lgdi32 -lshell32 -ladvapi32
```

> MSYS2 的不同子系统（msvcrt / ucrt64）CRT 依赖不同；发布版用的是 Zig 0.11 的 `msvcrt.dll` 构建。只做 x86 即可覆盖 32 位 war3.exe；x64 备用版请用 `build.sh` 或 MSVC x64 构建。

### 7.4 构建产物与验证

```text
dist/DisplayHelper.exe            x86 主程序（PE32 GUI）
dist/DisplayHelper_x64.exe        x64 备用程序（PE32+ GUI）
dist/DisplayHelper-1.10.zip       发布包（exe + 说明 + README + CHANGELOG + SHA-256）
```

构建后建议验证：

```bash
file dist/DisplayHelper.exe dist/DisplayHelper_x64.exe       # Linux/macOS
objdump -p dist/DisplayHelper.exe | grep 'DLL Name'          # 应只有系统 DLL + msvcrt.dll
```

---

## 8. 验证状态与已知限制

**已实机验证**：Windows 虚拟机 + KK + War3 1.27.0.52240（x86 `DisplayHelper.exe`）v1.3：识别 profile、全图视野开启/关闭、退出恢复补丁通过。v1.7/v1.8 的 Insert 热键、窗口选择、诊断 UI、可配置热键改动未在新 VM 重测。

**静态验证**：四份完整 profile 的原字节表与样本核对（1.26a/1.27a/1.27b 有真实或官方 DLL 样本；1.24e 来自公开原字节表）；x86/x64 用 Zig 0.11 编译通过；导入表仅系统 DLL + `msvcrt.dll`，无 UCRT API set。

**未单独实机验证**：1.24e 分支（11 平台）、1.27b 分支、1.26a 分支、x64 版、ESP、全屏独占模式。v1.10 残影修复（0x3BA9A2）仅加入 1.27a，需在 KK 对局实机验证；1.27b 未同步。

**构建脚本验证**：`build.sh` 已在 macOS arm64 用 Zig 0.11.0 实际执行成功（产物与哈希见 dist）；`build_windows.bat` 与 `build_mingw.bat` 为 Windows 批处理，需在 Windows 环境验证。

**已知限制/待改进**（完整 Review 记录见源码与 `CHANGELOG.md`，重点）：
1. **1.24e/1.27b 未实机**：若平台 DLL 被改写会 `site failed`；先看诊断区/`runtime.log`，不要强行绕过字节校验。建议未来加实验性 profile 开关与按站点 AOB 唯一签名重定位。
2. **自愈无限重试**：`verifyActivePatches()` 每 500 ms 重打被还原的站点，未设重试上限/退避；若平台持续还原，应加 3 次后停用与 0.5s/2s/5s 退避。
3. **ESP 不可用**：`espCalibrated()` 默认 false；若要保留功能需标定 1.24e/1.26a/1.27 单位链表与矩阵偏移，否则应从 UI/热键/代码移除。
4. **反作弊检测**：外部进程长生命周期持有 `war3.exe` 的 VM_READ/VM_WRITE/VM_OPERATION 句柄；代码段补丁（1.27a 11 必选 + 2 可选；1.27b 10 必选 + 2 可选；1.24e 10 处；1.26a 2 处）可被句柄枚举/CRC 发现；无驱动隐藏。
5. **纯用户态限制**：若平台用内核驱动拒绝 `OpenProcess`/`VirtualProtectEx`，需要专门评估驱动/进程内方案，不能靠改名解决。
6. **多实例/改名**：现有进程名列表 + 标题回退；多开时取第一个带 Game.dll 且有窗口的 PID；没有 PID 选择 UI；建议加全进程扫描 Game.dll + 多实例选择。
7. **Insert 物理键**：部分笔记本无独立 Insert；可配置 `panel_hotkey_vk` 或使用 `Ctrl+Alt+Q` 备用。
8. **全屏独占**：外部叠加层/置顶控制台可能被游戏覆盖，恢复前台可能导致游戏最小化；建议窗口化/无边框。
9. **明文特征/签名**：中文 UI 文案以 UTF-16 明文留在 PE；未签名程序自提权+写内存容易被 Defender 启发式拦截；建议代码签名/提交误报处理。
10. **配置覆盖范围**：`runtime.cfg` 只覆盖 1.26a 站点字段；1.24e/1.27a/1.27b 站点为编译期常量。新增版本按 `src/main.cpp` 文件头“七步”维护流程操作。
11. **无自动化测试**：建议增加 Python 站点表断言（四份样本的 RVA/orig/patch 长度与字节匹配）及 Windows VM smoke 测试。

**导入说明**：如果平台 `Game.dll` 不在受支持列表，状态区显示“不兼容”并给 `detectedBuild`；此时不会写入任何补丁。若只差个别站点，诊断区会给出 `错误：<tag> 字节不符 RVA=0x…`，需要根据该平台实际 DLL 重定位并更新 profile，而不是关闭校验。

---

## 9. 文档索引与参考

- [CHANGELOG.md](CHANGELOG.md)：v1.0 → v1.10 变更历史。
- [runtime.cfg.example](runtime.cfg.example)：可选配置模板（含热键虚拟键码）。
- [dist/使用说明.txt](dist/使用说明.txt)：Windows 端简明使用/排查说明。
- `src/main.cpp`：完整实现与维护注释（约 1700 行）；`tools/locate_offsets.py`：外部模块/AOB/RVA 扫描工具；`CMakeLists.txt` / `build_windows.bat` / `build_mingw.bat` / `build.sh`：构建脚本。

参考来源：
- `JopkaMuravya/Maphack-for-Warcraft-III`：1.26a `Game.dll+0x740930` 迷雾补丁。
- `Ragnarow/Warcraft3MapHack`：1.26a `Game.dll+0x3A1563` 单位可见性补丁。
- `iseethedead`（Aileilaya）：1.27.0.52240 补丁表与 `memedit.cpp`。
- `m5home` 论坛公开 1.24e `HackOn_124E/HackOff_124E` 内存补丁表。
- 官方 Blizzard `War3TFT_127b_English.exe`：提取官方 `Game.dll 1.27.1.7085` 并校验 SHA-256。
- `Hr0ffT/W3ManaBars`、`Still4/War3Trainer`：1.26a/1.27a/1.27b build 与 ImageBase 参考。
- KK 官方 FAQ《DotA专区常见问题解答》第 4 条（小地图英雄图标需游戏设置打开新版 UI 效果）：<https://www.kkdzpt.com/article/arA8nJDMfcnGMXKXFHHCEg>
