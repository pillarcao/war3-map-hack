# DisplayHelper v1.11 检测面 Review 与升级方向

本文件记录 v1.11-detection 分支（基于 v1.10-deadfix）的检测面分析、已完成第 1–5 项优化，以及第 6 项未来升级方向。第 6 项**未实现**。

## 1. v1.10 原始检测面

| 风险 | v1.10 现状 | v1.11 处理 |
|---|---|---|
| 长期写句柄 | `OpenProcess(VM_READ\|VM_WRITE\|VM_OPERATION\|QUERY_INFORMATION)` 全程持有 | 长期只读（`VM_READ\|QUERY_INFORMATION`）；写入时临时打开写句柄、写完 `CloseHandle` |
| `.text` 修改面 | 1.27a 多站点 + 可选英雄大圆点代码洞/legacy 绕过 | 1.27a 固定 7 站点、1.27b 6 站点；移除 legacy 与英雄圆点/大圆点 |
| 空白 overlay | 无 ESP/状态文字也常驻 33ms 顶置分层窗口并创建 GDI 位图 | 默认仅 `HWND_MESSAGE` 消息窗；仅 `draw_status=1` 或 `[esp] enabled=1` 才创建可见 overlay |
| 自动提权/SeDebug | 固定自动 `ShellExecuteW("runas")`；`SeDebugPrivilege` | `auto_elevate` 可配置默认 1（保持 v1.10 体验）；`TokenElevation` 判定；保留启用自身 `SeDebugPrivilege` 兼容平台 DACL |
| 静态字符串/命名 | `DOTA1 开图控制台`、`一键开启开图`、`DisplayHelper`、`ESP`、固定互斥量等明文 | 中性化 UI/窗口/日志/互斥量；保留配置文件名兼容 |
| 数据写实验 | 无 | `[runtime] data_only=1`：1.27a 写 FogEnable/FogMaskEnable，不写 `.text`（默认关、未实机） |

## 2. 已完成第 1–5 项（对应代码）

1. **数据-only 原型**：`configureProfile()` 在 `g_cfg.dataOnly && build==52240` 时直接标记 profile；`dataOnlySetFog()` 读写 `[*0xBE4238]+0x34` 的 `+0x14/+0x10`；`writeData()` 使用临时句柄且不调用 `VirtualProtectEx`；配置项 `[runtime] data_only=0`。
2. **最小代码补丁集**：`resolve127Sites()`/`resolve127bSites()` 只保留 1.27a 7 个 / 1.27b 6 个站点；删除 6 个 legacy 过滤绕过、删除英雄圆点/大圆点路径；`0x3BAAD0`/`0x3D81E0` 强制整幅背景恢复；恢复 `0x3BDB11`/`0x3DB221` 视野外可见性过滤（不含 `0x3BDB07` 死亡对象绕过）。
3. **默认隐藏 overlay**：`renderOverlay()` 无状态/ESP 时隐藏并直接返回；`wWinMain()` 按 `needOverlayWindow = drawStatus || espEnabled` 决定创建可见分层窗口还是 `HWND_MESSAGE` 消息窗。
4. **句柄/提权收敛**：`writeProtected()` 临时 `OpenProcess(PROCESS_VM_READ|VM_WRITE|VM_OPERATION|QUERY)` 后立即关闭；`attachGame()` 长期只读，并保留 `enableDebugPrivilege()` 自身令牌启用；`auto_elevate` 配置默认 1，`isUserAdmin()` 用 `TokenElevation`。
5. **静态特征清理**：窗口标题 `Display Control`，按钮/复选框/状态行/互斥量/诊断字符串已中性化。

## 3. 第 6 项：未来升级方向（未实现）

触发条件：只有在 v1.11 实测仍被平台内核驱动/句柄审计/代码完整性检测拦截，且前 1–5 项无法满足时再评估。当前不默认实现。

### 方案 A：进程内 DLL / manual map / shellcode

- 目的：消除外部进程的长期 `VM_WRITE` 句柄和反复 `VirtualProtectEx`；
- 做法：DLL 注入或 manual map 到 `war3.exe`，在进程内应用同等补丁；隐藏模块可从 PEB 链表 unlink，必要时 shellcode/无模块；
- 新风险：模块枚举、线程创建、内存分配、PEB/PE 特征、回调/线程扫描；平台若重点查 in-process 注入，风险可能高于外部句柄；
- 复杂度：需处理 32/64 位、版本 profile 更新、崩溃恢复、卸载/恢复字节。

### 方案 B：内核驱动 / 驱动级句柄隐藏

- 目的：在平台驱动枚举句柄/进程/内存时隐藏本工具与对 `war3.exe` 的访问；
- 做法：驱动 `ObRegisterCallbacks` 过滤句柄、隐藏进程/模块、保护内存修改；
- 新风险：驱动签名、HVCI/驱动黑名单、平台驱动冲突、蓝屏、维护成本最高；
- 结论：仅作为最后手段，不建议在没有实测证据前投入。

### 方案 C：只读 + 外部 overlay（中间路线）

- 只保留 `PROCESS_VM_READ|QUERY_LIMITED_INFORMATION` 读取单位数据，由工具外部 overlay 绘制标记，完全不改 `Game.dll` 代码、不调用 `VirtualProtectEx`；
- 需要解决小地图屏幕矩形/坐标映射与 overlay 窗口特征；适合作为 code-integrity 严格但允许只读句柄的平台的替代方案。

## 4. 仍存在的检测面（v1.11）

- 外部进程仍必须 `OpenProcess` 读写 `war3.exe`；临时写句柄仍会被内核驱动的 `ObRegisterCallbacks`/句柄审计看到；
- 6/5 个 `.text` 站点仍可能被代码段 CRC/内存特征扫描发现；
- 原生图标 `0x3BF12B/0x3DC83B` 与背景恢复站点是固定 RVA 定位；DLL 更新会校验失败而非自动重定位；
- 自动提权（默认开）仍产生 UAC/管理员子进程事件；可设 `auto_elevate=0` 手动运行；
- 服务端视野校验/玩家行为检测属于结果层面，客户端隐藏无法消除。
