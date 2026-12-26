// kk_reveal / DisplayHelper — 外部 Warcraft III 可见性工具（源码维护说明）
// C++17, Win32。当前发布版用 Zig 0.11 x86/x64 交叉编译（msvcrt.dll 目标）；
// 不注入 DLL、不开远程线程、不加载驱动，只在独立进程里读写 war3.exe 内存。
//
// ============================================================================
// 1. 支持的平台与版本 profile
// ============================================================================
// 目标平台：KK 对战平台、11 对战平台、16 对战平台（经典 War3 / DOTA 6.83d）。
// 平台本身只决定“怎么启动 war3.exe”；本工具只按 Game.dll 版本与代码字节选 profile：
//
//   build 6387  = War3 1.24.4.6387（1.24e，11 平台经典 DOTA 房常用）
//                 两个独立开关：迷雾移除 / 全阵营单位可见（含隐身、小地图）
//                 代码站点见 resolve124eSites()。
//   build 6401  = War3 1.26.0.6401（1.26a）
//                 两个独立开关：迷雾 getter 0x740930 / 单位可见 0x3A1563
//                 代码站点见 resolve126Sites()。
//   build 52240 = War3 1.27.0.52240（1.27a，KK 实测通过；16 平台官方要求版本）
//                 主特性“显示增强”（v1.11 最小 5 个必选站点：主视野/隐身/小地图/英雄圆点/整幅背景恢复）
//                 + 2 个可选英雄大圆点站点；见 resolve127Sites()。
//   build 7085  = War3 1.27.1.7085（1.27b，11 平台可切换版本）
//                 主特性 4 个必选站点 + 2 个可选英雄大圆点站点；见 resolve127bSites()。
//
// 不在表内的版本/build、或版本资源读不到且代码字节不匹配的，一律拒绝写入。
// 1.27a 的点击旁路（1.27a RVA 0x6516A3, 75->EB）故意不使用：只显示，不开放迷雾点击。
//
// ============================================================================
// 2. 文件结构（单翻译单元，从上到下）
// ============================================================================
//   Config / SiteState                 运行配置与每个代码补丁站点的状态
//   globals (g_*)                      进程、模块、句柄、开关、UI、日志的全局状态
//   helpers                            格式化、日志、INI 读取、提权
//   memory access                      ReadProcessMemory / VirtualProtectEx / AOB 扫描
//   attach / detach                    发现进程、找 Game.dll、读 PE 版本、校验 profile
//   features                           setFeatureState / 开图开关 / 500ms 自愈
//   overlay math / drawEsp             可选叠加辅助（默认未标定、不创建可见 overlay）
//   hotkeys                            纯轮询热键（不用 RegisterHotKey）
//   overlay                            GDI 分层透明叠加窗口、WM_TIMER 渲染
//   control panel                      标准 Win32 控件图形控制台
//   wWinMain                           自提权、单实例、创建窗口、消息循环、清理
//
// ============================================================================
// 3. 代码补丁模型与不变量（维护时最重要）
// ============================================================================
// 每个要修改的 Game.dll 代码点由一个 SiteState 表示：
//   addr  = g_gameDll + RVA（运行时真实模块基址，不能写死 0x6F000000）
//   orig  = 该站点原始字节（已知常量；1.24e 主迷雾含基址指针，运行时重建）
//   patch = 要写入的字节，长度必须与 orig 相同
//   safe  = 当前站点字节是否等于 orig 或 patch（两者都接受，后者表示上次强杀的残留）
//
// 生命周期：
//   attachGame()
//     -> fileBuildNumber(path) 读取 PE VS_FIXEDFILEINFO，已知 build 取 6387/6401/7085/52240
//     -> configureProfile(build) 选择并解析对应 profile
//     -> resolveXXXSites() 只读校验每个站点（makeSite）
//     -> restoreAllSites() 把“等于 patch 的残留站点”写回原始字节（强杀恢复）
//     -> 启动后不自动开图，等待用户点击“一键开启开图”或热键
//   开图：setFog()/setUnitVisibility() -> setFeatureState()
//     -> 先对全部站点做预校验，再逐点写，写失败回滚本次已写点；绝不写半截
//   运行中：verifyActivePatches() 每 500 ms 检查已开启特性；被外部还原就重打，
//           遇到既非 orig 也非 patch 的未知字节则关闭并锁定该项
//   退出：detachGame() -> restoreAllSites()（仅当当前字节等于 patch）-> CloseHandle
//
// 版本 profile 的选择与兜底：
//   - build 精确为 6387/6401/52240/7085 时直接使用对应 profile；
//   - build 未知（如版本资源被剥离）：依次尝试 1.26a -> 1.27a -> 1.27b -> 1.24e
//     的全站点精确字节匹配；只有全部站点匹配才允许写；
//   - 版本资源不匹配但字节匹配时，UI 会显示“版本资源异常，字节匹配 X”。
//
// 组合特性约定：
//   isCombinedProfile() == true（1.27a/1.27b）时，只有一个 unitSites 列表同时承担
//   全部开图补丁；g_fogOn 与 g_unitOn 永远同步镜像，setFog/setUnitVisibility 互为别名。
//   1.24e 与 1.26a 则是 fogSites/unitSites 两组独立列表，分别对应两个复选框。
//
// 关于 1.24e 的主迷雾站点 0x74D1B9：
//   原指令是 mov dl, byte ptr [eax + imm32]（8A 90 <绝对地址>），其 imm32 的绝对值
//   等于 Game.dll 基址 + 0xAB7E6C，因此原字节会随模块重定位变化。resolve124eSites()
//   在运行时按实际 g_gameDll 重建 orig 六字节，不要把它改成固定常量。
//
// ============================================================================
// 4. 关键热键与 UI 行为
// ============================================================================
//   Insert         控制台显示/隐藏的默认主热键（v1.7 恢复；全局边沿触发，隐藏/最小化后
//                  SW_RESTORE + HWND_TOPMOST + SetForegroundWindow 恢复）。
//                  可由 runtime.cfg [runtime] panel_hotkey_vk 重新映射（0=停用主热键）。
//   Ctrl+Alt+Q     备用面板显隐组合（runtime.cfg panel_alt_hotkey=1 时启用；默认启用）。
//   诊断 UI        v1.8：控制台底部显示最近错误/状态，可用“复制诊断信息”一键复制。
//   Ctrl+Alt+F9   1.26a/1.24e：切换迷雾移除；1.27a/1.27b：与 F10 等价的联合开关
//   Ctrl+Alt+F10  1.26a/1.24e：切换单位可见；1.27a/1.27b：联合开关
//   Ctrl+Alt+F11  切换 ESP（仅在 espCalibrated() 为真时有效；默认关闭）
//   热键用 GetAsyncKeyState 在 33ms WM_TIMER 中轮询并做上升沿检测；
//   F9/F10/F11 仅在 war3.exe 或控制台为前台时响应，避免游戏聊天/桌面误触。
//   控制台启动时自动显示；启动只附着进程，不自动写补丁。
//
// ============================================================================
// 5. 维护：如何新增一个 War3 版本 profile
// ============================================================================
//   1) 拿到该版本原版 Game.dll，在注释中记录 build（dwFileVersionLS 低 16 位）与
//      SHA-256；用反汇编确认补丁点，不要猜地址。
//   2) 为每个代码点准备 orig 与 patch：二者必须等长；orig 必须与目标 DLL 文件字节
//      完全一致（含绝对地址/重定位的按运行时 base 重建）。优先选可回到原状态的
//      短指令补丁；新版本如只需单点，可放入 fogSites 或 unitSites 之一。
//   3) 在 fileBuildNumber() 的 known[] 数组加入该 build；如果版本资源布局特殊，
//      在四字段检查里确认能返回它。
//   4) 新增 resolveXXXSites(fogSites, unitSites)，用 makeSite() 校验并 push；
//      返回 allSitesSafe(...) 的结果，失败时 logw 指出具体 RVA/标签。
//   5) 在 configureProfile() 加 build 分支，并在未知版本 fallback 链中按需加入；
//      若该版本只有联合特性，把 build 加进 isCombinedProfile()。
//   6) 更新 updatePanelUi() 的版本标签、控件文字与失败提示；必要时更新
//      workspace 下的 README.md / 使用说明.txt / 版本表。
//   7) 在真实 Windows 虚拟机 + 对应平台测试；用 KKR_DEBUG=1 生成 runtime.log，
//      检查 profile: detectedBuild/activeBuild/fogSitesSafe/unitSitesSafe/patchesAllowed。
//
// 日志（仅 KKR_DEBUG=1 时写 runtime.log，正常使用零落盘）常见字段：
//   attached pid=... Game.dll base=0x... size=0x... build=... path=...
//   profile: detectedBuild=... activeBuild=... versionOk=... fogSitesSafe=... unitSitesSafe=... patchesAllowed=...
//   fog/unit: patch ON/OFF ...、xxx site failed ... RVA=0x...
//   OpenProcess(pid=...) failed err=5   → 需要以管理员运行或平台拒绝句柄
//   VirtualProtectEx failed at ...      → 代码页只读/平台 MDM 阻止
//
// 构建要点（详见 README.md）：
//   Zig 0.11.0:  zig c++ -target x86-windows-gnu -std=c++17 -O2 -s -DKKR_WINMAIN_WRAPPER
//                 -Wl,--subsystem,windows -Wl,--entry=WinMainCRTStartup src/main.cpp
//                 -o dist/DisplayHelper.exe -lpsapi -lversion -luser32 -lgdi32
//                 -lshell32 -ladvapi32 -static
//   x64 将 target 改为 x86_64-windows-gnu。定义 KKR_WINMAIN_WRAPPER 是为了绕开
//   Zig 0.11 自带 CRT 对 wWinMain 入口选择的差异；源文件尾部有 WinMain 包装器，
//   不要删除，否则旧工具链链接会找不到入口。
//
// 已知限制（维护时不要误以为是 bug）：
//   - ESP 代码路径完整但 1.24e/1.26a 的单位链表与矩阵偏移未标定，默认不可用；
//   - 工具以外部进程身份持有 VM_READ/VM_WRITE/VM_OPERATION 句柄并修改 .text，
//     可被内核级句柄枚举/代码段 CRC 发现；没有驱动级隐藏；
//   - 中文 GUI 文案以 UTF-16 明文存在于 PE；
//   - 1.27a（52240）在 KK 实机通过；1.24e/1.27b/1.26a 与 x64 版未单独实机验证；
//   - 全屏独占时外部置顶窗口可能被游戏覆盖，建议窗口化/无边框。
// ============================================================================
#define UNICODE
#define _UNICODE
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <shellapi.h>
#include <cstdio>
#include <cstdint>
#include <cstdarg>
#include <cstring>
#include <cwchar>
#include <string>
#include <vector>
#include <algorithm>

#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

// ----------------------------------------------------------------------------- config
// 运行期配置。默认值内嵌在二进制中；仅当 exe 同目录存在可选 runtime.cfg 时，
// loadConfig() 才用 INI 覆盖其中一部分字段（正常发布无需任何配置文件）。
struct Config {
    // --- 进程发现 ---
    std::wstring processName = L"war3.exe";       // attachGame 首先枚举的映像名
    std::wstring windowTitle = L"Warcraft III";   // 所有映像名失败时的窗口标题回退

    // --- 1.26a（build 6401）profile：两个独立代码补丁 ---
    // 迷雾 getter: mov eax,[ecx+970h] ... -> xor eax,eax; nop*4
    std::vector<uint8_t> fogAob = {0x8B,0x81,0x70,0x09,0x00,0x00};
    std::vector<uint8_t> fogOrigExpected = {0x8B,0x81,0x70,0x09,0x00,0x00};
    std::vector<uint8_t> fogPatch = {0x33,0xC0,0x90,0x90,0x90,0x90};
    uint32_t fogPreferredRva = 0x740930;          // 已验证的 1.26a 迷雾 getter RVA
    uint32_t fogFallbackRva = 0;                  // 仅当 preferred 失效且需要手动指定时使用
    // 单位可见性: mov cx,[ecx+eax*2] -> mov cx,0Fh（16 玩家掩码全开）
    uint32_t unitRva = 0x3A1563;
    std::vector<uint8_t> unitOrigExpected = {0x66,0x8B,0x0C,0x41};
    std::vector<uint8_t> unitPatch = {0x66,0xB9,0x0F,0x00};

    // --- 可选 ESP（默认关闭；需先用 CE 标定 1.26a 堆与矩阵偏移）---
    bool espEnabled = false;
    uint32_t unitListRva = 0;       // Game.dll+此 RVA 指向单位链表头
    uint32_t unitStride = 0x310;    // 节点内单位结构步长
    uint32_t unitFlagOff = 0xB8;    // 单位有效标记
    uint32_t unitPosOff = 0x288;    // Vec3 世界坐标
    uint32_t unitTeamOff = 0;       // 0=不读取，全部按红色画；非0=队伍编号
    uint32_t unitHpOff = 0;         // 与 unitMaxHpOff 同时非0才画血条
    uint32_t unitMaxHpOff = 0;
    int unitPerNode = 64;           // 单节点最多扫描单位数，防坏链表死循环
    int maxNodes = 64;              // 最多遍历节点数
    uint32_t matrixPtrRva = 0;      // Game.dll+此 RVA 指向相机矩阵对象
    uint32_t matrixOff = 0x850;     // 矩阵在相机对象内偏移
    bool matrixTranspose = true;    // 参考布局需要按列转置

    // --- 面板热键（v1.8 可配置；默认 Insert）---
    // panelHotkeyVk 是全局轮询的虚拟键码：默认 VK_INSERT(0x2D)，0 表示停用主热键。
    // altPanelHotkey 开启时额外允许 Ctrl+Alt+Q 作为备用面板显隐组合（两者任一触发）。
    uint32_t panelHotkeyVk = VK_INSERT;
    bool altPanelHotkey = true;
    bool autoElevate = true;       // v1.11 可配置：默认像 v1.10 一样自动请求 UAC；0=手动右键管理员
    bool heroDotDefault = false;   // v1.10 可选英雄大圆点：默认关；用户可在界面/配置开启
    bool nativeHeroIcon = true;    // v1.10-deadfix：默认原生英雄图标（保留兼容配置）
    bool dataOnly = false;         // v1.11 实验：1.27a 数据-only 迷雾原型（不写 .text，默认关）

    // --- 叠加层 ---
    bool drawStatus = false;        // 是否在叠加层顶部画调试状态文字，默认关
    bool overlayOnlyForeground = true; // 仅在 war3 窗口为前台时显示叠加层
};
static Config g_cfg;
static std::wstring g_iniPath;
static std::wstring g_logPath;
static std::wstring g_exeDir;
static std::wstring g_overlayClass, g_panelClass;

// 一个待校验/可开关的 Game.dll 代码补丁站点。
// addr 必须是运行时 g_gameDll + RVA；orig/patch 必须等长。
// safe 只在当前字节 == orig 或 == patch 时为 true；任何未知字节会让所属特性拒绝写。
struct SiteState {
    uintptr_t addr = 0;
    std::vector<uint8_t> orig;
    std::vector<uint8_t> patch;
    bool safe = false;
};

// ----------------------------------------------------------------------------- state
// 进程/模块状态：attachGame() 填充，detachGame() 清空。
// g_gameDll 是运行时通过 EnumProcessModulesEx/GetModuleInformation 得到的真实基址，
// 所有 RVA 都必须加在它上面，禁止使用写死的 0x6F000000。
static HANDLE g_proc = nullptr;
static DWORD g_pid = 0;
static uintptr_t g_gameDll = 0;
static size_t g_gameSize = 0;
static HWND g_gameHwnd = nullptr;
static HWND g_overlay = nullptr;
static HWND g_panel = nullptr;
static bool g_panelVisible = false;

static bool g_fogOn = false, g_unitOn = false, g_espOn = false;
static bool g_heroDotOn = false, g_heroDotSafe = false; // 可选英雄大圆点（独立于全图视野）
static bool g_dataOnlyActive = false; // v1.11 实验：当前会话使用数据-only 原型
static bool g_dataFogSaved = false;
static uint32_t g_dataFogOrig = 0, g_dataMaskOrig = 0;
static bool g_buildOk = true;       // 是否允许进入补丁流程：版本匹配 或 profile 全部字节通过校验
static bool g_versionOk = false;     // PE 版本资源是否精确等于当前 profile 的 build
static DWORD g_detectedBuild = 0;    // 从磁盘 Game.dll 版本资源读到的 build（0 表示读取失败）
static int g_unitCount = 0;
static bool g_fogSafe = false, g_unitSafe = false; // 两个特性各自的全部站点是否都 safe
static std::vector<struct SiteState> g_fogSites, g_unitSites; // 当前 profile 的补丁站点列表
static std::vector<struct SiteState> g_heroDotSites; // 1.27a/1.27b 可选：英雄大圆点两站点
static uint32_t g_activeBuild = 0;   // 当前 profile build：6387/6401/52240/7085
static HANDLE g_singleMutex = nullptr;
static DWORD g_lastHealthCheck = 0;  // verifyActivePatches() 上次执行时的 GetTickCount
static FILE* g_log = nullptr;        // 仅 KKR_DEBUG=1 时非空；logw 在空时直接返回
static std::wstring g_diagText = L"诊断：等待 war3.exe 启动"; // GUI 最近诊断/错误，CopyDiag 用
static std::wstring g_statusSnapshot = L""; // 最近一次 UI 状态文字，供复制诊断使用
static HFONT g_uiFont = nullptr;
static HFONT g_titleFont = nullptr;
static HFONT g_boldFont = nullptr;

#define TIMER_RENDER 1
#define ID_REATTACH 1004
#define ID_QUIT 1005
#define ID_MAIN 1006
#define ID_CHK_FOG 1007
#define ID_CHK_UNIT 1008
#define ID_CHK_ESP 1009
#define ID_CHK_HERODOT 1011
#define ID_CHK_NATIVEICON 1012
#define ID_STATUS 1100
#define ID_HINT 1101
#define ID_DIAG 1102
#define ID_COPY_DIAG 1010

// ----------------------------------------------------------------------------- helpers
// 宽字符格式化统一入口：不依赖 UCRT 的 _snwprintf_s 等安全 CRT 导出，
// 使用 msvcrt 老符号 _vsnwprintf 并手动保证以 NUL 结尾（Windows 7 msvcrt 兼容）。
static void fmtw(wchar_t* buf, size_t n, const wchar_t* fmt, ...) {
    if (!buf || n == 0) return;
    va_list ap; va_start(ap, fmt);
    int r = _vsnwprintf(buf, n - 1, fmt, ap);
    va_end(ap);
    if (r < 0 || (size_t)r >= n) buf[n - 1] = 0;
    else buf[(size_t)r] = 0;
}

// 调试日志：正常使用不写文件（g_log==nullptr 直接返回）；只有环境变量
// KKR_DEBUG=1 时 wWinMain 才用 _wfopen 打开同目录 runtime.log。
// 维护时在关键分支（attach/profile/patch ON/OFF/site failed）打日志，便于 VM 排查。
static void logw(const wchar_t* fmt, ...) {
    if (!g_log) return;
    wchar_t buf[1024];
    va_list ap; va_start(ap, fmt);
    int r = _vsnwprintf(buf, _countof(buf) - 1, fmt, ap);
    va_end(ap);
    buf[_countof(buf) - 1] = 0;
    SYSTEMTIME st; GetLocalTime(&st);
    fwprintf(g_log, L"[%02d:%02d:%02d.%03d] %s\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, buf);
    fflush(g_log);
}

// 去除字符串首尾空白（INI 值解析用）。
// 更新 GUI 可见的诊断文本：相同文本不重复写日志；NULL/空串恢复为“正常”类消息。
// 所有失败点都调用它（OpenProcess/VirtualProtectEx/site failed/未知字节/自愈失败），
// 这样用户不必打开 runtime.log 也能在控制台直接看到原因，并可一键复制。
static void setDiag(const wchar_t* fmt, ...) {
    wchar_t buf[512];
    va_list ap; va_start(ap, fmt);
    int r = _vsnwprintf(buf, _countof(buf) - 1, fmt, ap);
    va_end(ap);
    if (r < 0 || (size_t)r >= _countof(buf)) buf[_countof(buf) - 1] = 0;
    else buf[(size_t)r] = 0;
    if (g_diagText == buf) return;
    g_diagText = buf;
    logw(L"DIAG: %s", buf);
}

// 把虚拟键码转成 UI 可读名；只覆盖常用键，其余显示 VK 0xNN。
static void hotkeyName(uint32_t vk, wchar_t* out, size_t n) {
    switch (vk) {
    case VK_INSERT: fmtw(out, n, L"Insert"); break;
    case VK_DELETE: fmtw(out, n, L"Delete"); break;
    case VK_HOME:   fmtw(out, n, L"Home"); break;
    case VK_END:    fmtw(out, n, L"End"); break;
    case VK_PRIOR:  fmtw(out, n, L"PageUp"); break;
    case VK_NEXT:   fmtw(out, n, L"PageDown"); break;
    case VK_SCROLL: fmtw(out, n, L"ScrollLock"); break;
    default:
        if (vk >= 'A' && vk <= 'Z') fmtw(out, n, L"%c", (wchar_t)vk);
        else if (vk >= VK_F1 && vk <= VK_F24) fmtw(out, n, L"F%u", (unsigned)(vk - VK_F1 + 1));
        else fmtw(out, n, L"VK 0x%02X", (unsigned)vk);
        break;
    }
}

static std::wstring trimw(std::wstring s) {
    while (!s.empty() && iswspace(s.back())) s.pop_back();
    size_t i = 0; while (i < s.size() && iswspace(s[i])) i++;
    return s.substr(i);
}
// 解析十进制或 0x 十六进制配置值；失败返回 def。
static uint32_t parseNum(const std::wstring& raw, uint32_t def) {
    std::wstring s = trimw(raw);
    if (s.empty()) return def;
    wchar_t* end = nullptr;
    unsigned long v = wcstoul(s.c_str(), &end, 0);
    if (end == s.c_str()) return def;
    return (uint32_t)v;
}
// 把 "8B 81 70 09 00 00" 之类配置字符串解析成字节数组；
// 忽略空格、逗号、0x 等非十六进制字符，奇数个十六进制字符直接丢弃最后半字节。
static std::vector<uint8_t> parseHexBytes(const std::wstring& raw) {
    std::vector<uint8_t> out;
    int hi = -1;
    auto hex = [](wchar_t c)->int {
        if (c >= L'0' && c <= L'9') return c - L'0';
        if (c >= L'a' && c <= L'f') return c - L'a' + 10;
        if (c >= L'A' && c <= L'F') return c - L'A' + 10;
        return -1;
    };
    for (wchar_t c : raw) {
        int h = hex(c);
        if (h < 0) continue;
        if (hi < 0) hi = h;
        else { out.push_back((uint8_t)((hi << 4) | h)); hi = -1; }
    }
    return out;
}
// INI 读取封装：从可选 runtime.cfg 读字符串，缺省返回 def。
static std::wstring iniStr(const wchar_t* sec, const wchar_t* key, const wchar_t* def) {
    wchar_t buf[1024] = {0};
    GetPrivateProfileStringW(sec, key, def, buf, _countof(buf), g_iniPath.c_str());
    return buf;
}
// INI 读取数值，缺省/空串/非法值返回 def。
static uint32_t iniNum(const wchar_t* sec, const wchar_t* key, uint32_t def) {
    std::wstring s = iniStr(sec, key, L"");
    return parseNum(s, def);
}
// INI 读取布尔：1/true/yes/on 为真，其余非缺省一律按假处理。
static bool iniBool(const wchar_t* sec, const wchar_t* key, bool def) {
    std::wstring s = trimw(iniStr(sec, key, def ? L"1" : L"0"));
    return s == L"1" || s == L"true" || s == L"yes" || s == L"on";
}

// 加载可选 runtime.cfg 覆盖：只读取 exe 同目录已存在的文件（不存在时全部用
// Config 内嵌默认值）。1.24e/1.27a/1.27b 的站点表不在 INI 里，属于编译期 profile。
static void loadConfig() {
    g_cfg.processName = iniStr(L"target", L"process", L"war3.exe");
    g_cfg.windowTitle = iniStr(L"target", L"window_title", L"Warcraft III");

    std::wstring aob = iniStr(L"patches", L"fog_aob", L"");
    auto v = parseHexBytes(aob); if (!v.empty()) g_cfg.fogAob = v;
    std::wstring fo = iniStr(L"patches", L"fog_orig", L"");
    v = parseHexBytes(fo); if (!v.empty()) g_cfg.fogOrigExpected = v;
    std::wstring fp = iniStr(L"patches", L"fog_patch", L"");
    v = parseHexBytes(fp); if (!v.empty()) g_cfg.fogPatch = v;
    g_cfg.fogPreferredRva = iniNum(L"patches", L"fog_preferred_rva", 0x740930);
    g_cfg.fogFallbackRva = iniNum(L"patches", L"fog_fallback_rva", 0);
    g_cfg.unitRva = iniNum(L"patches", L"unit_rva", 0x3A1563);
    std::wstring uo = iniStr(L"patches", L"unit_orig", L"");
    v = parseHexBytes(uo); if (!v.empty()) g_cfg.unitOrigExpected = v;
    std::wstring up = iniStr(L"patches", L"unit_patch", L"");
    v = parseHexBytes(up); if (!v.empty()) g_cfg.unitPatch = v;

    g_cfg.espEnabled = iniBool(L"esp", L"enabled", false);
    g_cfg.unitListRva = iniNum(L"esp", L"unit_list_rva", 0);
    g_cfg.unitStride = iniNum(L"esp", L"unit_stride", 0x310);
    g_cfg.unitFlagOff = iniNum(L"esp", L"unit_flag_offset", 0xB8);
    g_cfg.unitPosOff = iniNum(L"esp", L"unit_pos_offset", 0x288);
    g_cfg.unitTeamOff = iniNum(L"esp", L"unit_team_offset", 0);
    g_cfg.unitHpOff = iniNum(L"esp", L"unit_hp_offset", 0);
    g_cfg.unitMaxHpOff = iniNum(L"esp", L"unit_max_hp_offset", 0);
    g_cfg.unitPerNode = std::max(1, (int)iniNum(L"esp", L"unit_per_node", 64));
    g_cfg.maxNodes = std::max(1, (int)iniNum(L"esp", L"max_nodes", 64));
    g_cfg.matrixPtrRva = iniNum(L"esp", L"matrix_ptr_rva", 0);
    g_cfg.matrixOff = iniNum(L"esp", L"matrix_offset", 0x850);
    g_cfg.matrixTranspose = iniBool(L"esp", L"matrix_transpose", true);

    g_cfg.drawStatus = iniBool(L"runtime", L"draw_status", false);
    g_cfg.overlayOnlyForeground = iniBool(L"runtime", L"overlay_only_foreground", true);
    // v1.8：面板热键可配置。parseNum 支持 0x2D 十六进制/45 十进制；
    // 0 表示禁用主热键（此时若 alt 也关则只能用 GUI 按钮恢复/隐藏）。
    g_cfg.panelHotkeyVk = iniNum(L"runtime", L"panel_hotkey_vk", VK_INSERT);
    g_cfg.altPanelHotkey = iniBool(L"runtime", L"panel_alt_hotkey", true);
    g_cfg.autoElevate = iniBool(L"runtime", L"auto_elevate", true);
    g_cfg.heroDotDefault = iniBool(L"runtime", L"hero_dot", false);
    g_cfg.nativeHeroIcon = iniBool(L"runtime", L"native_hero_icon", true);
    g_cfg.dataOnly = iniBool(L"runtime", L"data_only", false);
}

// 尝试为当前进程启用 SeDebugPrivilege：对以管理员身份运行但访问被拒的
// war3.exe 有帮助；失败不致命，后续 OpenProcess 失败会在日志里报 err=5。
static bool enableDebugPrivilege() {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &tok)) return false;
    LUID luid{};
    if (!LookupPrivilegeValueW(nullptr, SE_DEBUG_NAME, &luid)) { CloseHandle(tok); return false; }
    TOKEN_PRIVILEGES tp{};
    tp.PrivilegeCount = 1;
    tp.Privileges[0].Luid = luid;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    BOOL ok = AdjustTokenPrivileges(tok, FALSE, &tp, sizeof(tp), nullptr, nullptr);
    DWORD err = GetLastError();
    CloseHandle(tok);
    return ok && err == ERROR_SUCCESS;
}

// ----------------------------------------------------------------------------- memory access
// 外部内存读取封装：要求全部 n 字节读满才返回 true；读失败不抛异常。
static bool readMem(uintptr_t addr, void* out, size_t n) {
    if (!g_proc || !out || !addr || !n) return false;
    SIZE_T got = 0;
    return ReadProcessMemory(g_proc, (LPCVOID)addr, out, n, &got) && got == n;
}
static bool read32(uintptr_t addr, uint32_t& v) { return readMem(addr, &v, 4); }
static bool readFloat(uintptr_t addr, float& v) { return readMem(addr, &v, 4); }

// 受保护的外部写：
//   VirtualProtectEx(PAGE_EXECUTE_READWRITE) -> (可选)读原字节 -> WriteProcessMemory
//   -> FlushInstructionCache(保证 CPU 立即看到代码修改) -> 恢复原页保护。
// captureOriginal 目前调用点都传 false（原字节来自 profile 常量而非运行时盲读），
// 接口保留给数据站点/未来扩展。任何一步失败返回 false 并 logw。
static bool writeProtected(uintptr_t addr, const void* data, size_t n, bool captureOriginal, std::vector<uint8_t>& orig) {
    if (!g_pid || !addr || !data || !n) return false;
    // 检测面优化（v1.11）：不长期持有 VM_WRITE/VM_OPERATION 句柄；
    // 每次需要写代码页时临时 OpenProcess，写完立即关闭。日常只保留只读 g_proc。
    HANDLE h = OpenProcess(PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION | PROCESS_QUERY_INFORMATION, FALSE, g_pid);
    if (!h) {
        DWORD e = GetLastError();
        setDiag(L"错误：写入句柄 OpenProcess(PID %lu) 失败 err=%lu（v1.11 不再自动提权；请右键“以管理员身份运行”）", (unsigned long)g_pid, e);
        return false;
    }
    DWORD oldProt = 0;
    if (!VirtualProtectEx(h, (LPVOID)addr, n, PAGE_EXECUTE_READWRITE, &oldProt)) {
        setDiag(L"错误：VirtualProtectEx 失败 0x%08X err=%lu（代码页不可写/被平台拦截）", (unsigned)addr, GetLastError());
        CloseHandle(h);
        return false;
    }
    bool ok = true;
    if (captureOriginal) {
        orig.resize(n);
        SIZE_T got = 0;
        if (!ReadProcessMemory(h, (LPCVOID)addr, orig.data(), n, &got) || got != n) {
            ok = false;
            setDiag(L"错误：读取原字节失败 0x%08X err=%lu", (unsigned)addr, GetLastError());
        }
    }
    if (ok) {
        SIZE_T put = 0;
        if (!WriteProcessMemory(h, (LPVOID)addr, data, n, &put) || put != n) {
            ok = false;
            setDiag(L"错误：WriteProcessMemory 失败 0x%08X err=%lu", (unsigned)addr, GetLastError());
        } else {
            FlushInstructionCache(h, (LPCVOID)addr, n);
        }
    }
    DWORD dummy = 0;
    VirtualProtectEx(h, (LPVOID)addr, n, oldProt, &dummy);
    CloseHandle(h);
    return ok;
}

// v1.11 数据-only 原型：写数据页（不调用 VirtualProtectEx，不修改 .text）。
// 仅用于 runtime.cfg [runtime] data_only=1 的 1.27a 实验；句柄短生命周期。
static bool writeData(uintptr_t addr, const void* data, size_t n) {
    if (!g_pid || !addr || !data || !n) return false;
    HANDLE h = OpenProcess(PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION | PROCESS_QUERY_INFORMATION, FALSE, g_pid);
    if (!h) return false;
    SIZE_T put = 0;
    bool ok = WriteProcessMemory(h, (LPVOID)addr, data, n, &put) && put == n;
    if (ok) FlushInstructionCache(h, (LPCVOID)addr, n);
    CloseHandle(h);
    return ok;
}

// 1.27a 数据-only 实验：只把本地玩家 FogEnable(+0x14)/FogMaskEnable(+0x10) 写 0。
// 地址链：[*Game.dll+0xBE4238]+0x34 = playerData（见 updateMiniMap 0x3BD771）。
// 不改单位列表/标志；若游戏每帧重置或仍需单位可见掩码，后续再扩展。
static bool dataOnlySetFog(bool on) {
    if (!g_proc || g_activeBuild != 52240) { setDiag(L"提示：data_only 原型仅支持 1.27a"); return false; }
    uint32_t game = 0, player = 0;
    if (!read32(g_gameDll + 0xBE4238, game) || !game) { setDiag(L"错误：data_only 读取 game 指针失败"); return false; }
    if (!read32(game + 0x34, player) || !player) { setDiag(L"错误：data_only 读取 playerData 失败"); return false; }
    if (!g_dataFogSaved) {
        read32(player + 0x14, g_dataFogOrig);
        read32(player + 0x10, g_dataMaskOrig);
        g_dataFogSaved = true;
        logw(L"data_only saved fog=%08X mask=%08X player=%08X", g_dataFogOrig, g_dataMaskOrig, player);
    }
    uint32_t vFog = on ? 0 : g_dataFogOrig;
    uint32_t vMask = on ? 0 : g_dataMaskOrig;
    bool ok = writeData(player + 0x14, &vFog, 4) && writeData(player + 0x10, &vMask, 4);
    if (!ok) { setDiag(L"错误：data_only 写 FogEnable/FogMaskEnable 失败"); return false; }
    g_fogOn = on; g_unitOn = on;
    setDiag(on ? L"正常：data_only 原型已写入迷雾标志（未改 .text）" : L"正常：data_only 原型已恢复原始迷雾标志");
    return true;
}

// 只读 AOB 扫描：按 1MB 分块并保留 pat.size()-1 字节重叠，读取整个 Game.dll 映像。
// 仅用于 1.26a fog preferred RVA 失配时的回退；1.27a/1.27b/1.24e 用固定 RVA 站点表。
// 某分块不可读会被跳过（可能漏命中），所以不把它作为新版本的唯一定位手段。
static std::vector<uintptr_t> scanAob(uintptr_t base, size_t size, const std::vector<uint8_t>& pat) {
    std::vector<uintptr_t> hits;
    if (!g_proc || !base || !size || pat.empty()) return hits;
    const size_t CHUNK = 1 << 20;
    std::vector<uint8_t> buf(CHUNK + pat.size());
    for (size_t off = 0; off + pat.size() <= size; off += CHUNK) {
        size_t want = std::min(CHUNK + pat.size() - 1, size - off);
        SIZE_T got = 0;
        if (!ReadProcessMemory(g_proc, (LPCVOID)(base + off), buf.data(), want, &got) || got < pat.size()) continue;
        for (size_t i = 0; i + pat.size() <= got; ++i) {
            if (memcmp(buf.data() + i, pat.data(), pat.size()) == 0) hits.push_back(base + off + i);
        }
        if (off + CHUNK >= size) break;
    }
    return hits;
}

// ----------------------------------------------------------------------------- attach / detach
// 在目标进程模块表里找 basename 以 \game.dll 结尾的模块（不区分大小写），
// 返回其加载基址、SizeOfImage 与磁盘路径（PE 版本校验用）。
static bool findGameModule(HANDLE proc, uintptr_t& outBase, size_t& outSize, std::wstring& outPath) {
    HMODULE mods[2048];
    DWORD needed = 0;
    if (!EnumProcessModulesEx(proc, mods, sizeof(mods), &needed, LIST_MODULES_ALL)) {
        if (!EnumProcessModules(proc, mods, sizeof(mods), &needed)) return false;
    }
    DWORD count = std::min<DWORD>(needed / sizeof(HMODULE), 2048);
    for (DWORD i = 0; i < count; ++i) {
        wchar_t path[MAX_PATH] = {0};
        if (!GetModuleFileNameExW(proc, mods[i], path, MAX_PATH)) continue;
        std::wstring p = path;
        std::wstring lower = p;
        for (auto& c : lower) c = towlower(c);
        if (lower.size() >= 9 && lower.compare(lower.size() - 9, 9, L"\\game.dll") == 0) {
            MODULEINFO mi{};
            if (!GetModuleInformation(proc, mods[i], &mi, sizeof(mi))) return false;
            outBase = (uintptr_t)mi.lpBaseOfDll;
            outSize = mi.SizeOfImage;
            outPath = p;
            return true;
        }
    }
    return false;
}

// 读 Game.dll 的 PE VS_FIXEDFILEINFO 取 build 号。
// 1.24e/1.26a/1.27a/1.27b 的 build 可能出现在 dwFileVersionLS 或 ProductVersionLS
// 的高低 16 位；known[] 中任一命中就返回该已知 build，否则返回第一个非零字段。
// 读不到版本资源返回 0；configureProfile 仍可凭代码字节匹配兜底。
static DWORD fileBuildNumber(const std::wstring& path) {
    DWORD dummy = 0;
    DWORD sz = GetFileVersionInfoSizeW(path.c_str(), &dummy);
    if (!sz) return 0;
    std::vector<uint8_t> buf(sz);
    if (!GetFileVersionInfoW(path.c_str(), 0, sz, buf.data())) return 0;
    VS_FIXEDFILEINFO* vi = nullptr; UINT len = 0;
    if (!VerQueryValueW(buf.data(), L"\\", (LPVOID*)&vi, &len) || !vi) return 0;
    DWORD lo = vi->dwFileVersionLS & 0xFFFF;       // standard layout: 1.26.0.6401 -> revision word = 6401
    DWORD hi = (vi->dwFileVersionLS >> 16) & 0xFFFF;
    DWORD plo = vi->dwProductVersionLS & 0xFFFF;
    DWORD phi = (vi->dwProductVersionLS >> 16) & 0xFFFF;
    const DWORD known[] = { 6387, 6401, 7085, 52240 };   // 1.24.4.6387, 1.26.0.6401, 1.27.1.7085, 1.27.0.52240
    for (DWORD kb : known) {
        if (lo == kb || hi == kb || plo == kb || phi == kb) return kb;
    }
    return lo ? lo : (hi ? hi : (plo ? plo : phi));
}

static bool espCalibrated();

// 按 out.size() 读取一段字节到 vector，供 makeSite/verifyActivePatches 使用。
static bool readBytesVec(uintptr_t addr, std::vector<uint8_t>& out) {
    if (!addr || out.empty()) return false;
    return readMem(addr, out.data(), out.size());
}

// 1.27a(52240) 与 1.27b(7085) 使用联合“全图视野”单特性：
// 三个补丁统一保存在 g_unitSites，g_fogOn/g_unitOn 同步镜像，F9/F10 等价。
// 1.24e(6387) 与 1.26a(6401) 保持 fogSites/unitSites 两个独立特性。
static bool isCombinedProfile() { return g_activeBuild == 52240 || g_activeBuild == 7085; }

// 列表非空且每个站点的当前字节都是 orig 或 patch 才认为安全。
static bool allSitesSafe(const std::vector<SiteState>& sites) {
    if (sites.empty()) return false;
    for (const auto& s : sites) if (!s.safe) return false;
    return true;
}

// 根据站点列表重新计算 UI 用的 g_fogSafe/g_unitSafe。
// 联合 profile（1.27a/1.27b）的“fog”没有独立站点，故直接视为 true（由联合状态显示）。
static void refreshSafeFlags() {
    g_fogSafe = isCombinedProfile() ? true : allSitesSafe(g_fogSites);
    g_unitSafe = allSitesSafe(g_unitSites);
    g_heroDotSafe = allSitesSafe(g_heroDotSites);
}

// 遍历站点：只有当前字节仍等于 patch 时才写回 orig；未知字节不动并记录日志。
// 用于 attach 后清理上次强杀残留，以及 detachGame 正常恢复。
static void restoreAllSites(std::vector<SiteState>& sites, const wchar_t* tag) {
    if (!g_proc) return;
    for (size_t i = 0; i < sites.size(); ++i) {
        SiteState& s = sites[i];
        if (!s.addr || s.orig.empty() || s.orig.size() != s.patch.size()) continue;
        std::vector<uint8_t> cur(s.orig.size());
        if (!readBytesVec(s.addr, cur)) { logw(L"%s[%u]: read failed at 0x%08X", tag, (unsigned)i, (unsigned)s.addr); continue; }
        if (cur == s.patch) {
            std::vector<uint8_t> dummy;
            if (writeProtected(s.addr, s.orig.data(), s.orig.size(), false, dummy)) {
                logw(L"%s[%u]: restored original at 0x%08X", tag, (unsigned)i, (unsigned)s.addr);
            }
        }
    }
}

// 关闭游戏进程关联：先恢复全部仍为补丁字节的站点，再 CloseHandle；
// 清空站点/开关/版本状态，使下一次 attach 重新走完整校验。
// 注意：工具被强杀时不会执行这里；残留字节由下次启动的 attach 阶段清理。
static void detachGame() {
    if (g_proc) {
        restoreAllSites(g_fogSites, L"fog");
        restoreAllSites(g_unitSites, L"unit");
        restoreAllSites(g_heroDotSites, L"herodot");
        if (g_dataOnlyActive && g_dataFogSaved) dataOnlySetFog(false);
        CloseHandle(g_proc);
    }
    g_proc = nullptr; g_pid = 0; g_gameDll = 0; g_gameSize = 0; g_gameHwnd = nullptr;
    g_dataOnlyActive = false; g_dataFogSaved = false;
    g_fogSites.clear(); g_unitSites.clear(); g_heroDotSites.clear();
    g_fogOn = false; g_fogSafe = false; g_unitOn = false; g_unitSafe = false;
    g_heroDotOn = false; g_heroDotSafe = false;
    g_espOn = false; g_unitCount = 0; g_lastHealthCheck = 0;
    g_versionOk = false; g_detectedBuild = 0; g_activeBuild = 0;
    setDiag(L"诊断：等待 war3.exe 启动");
}

struct PidWindowCtx { DWORD pid; HWND found; HWND hiddenFallback; long bestArea; };
// EnumWindows 回调：按 PID 找该游戏的顶层窗口，优先“可见且客户区最大”的窗口
// （多窗口平台可能同时有启动画面/隐藏辅助窗/主游戏窗，取最大可见窗口更可靠）；
// 没有任何可见窗口时退回第一个有标题窗口，再退回任意窗口。
static BOOL CALLBACK enumPidWindowProc(HWND h, LPARAM lp) {
    PidWindowCtx* c = (PidWindowCtx*)lp;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != c->pid) return TRUE;
    wchar_t title[256] = {0};
    GetWindowTextW(h, title, 255);
    if (IsWindowVisible(h)) {
        RECT rc{};
        if (GetClientRect(h, &rc)) {
            long area = (rc.right - rc.left) * (rc.bottom - rc.top);
            if (area > c->bestArea) { c->bestArea = area; c->found = h; }
        }
        if (!c->found) c->found = h;
    } else if (title[0] && !c->hiddenFallback) {
        c->hiddenFallback = h;
    }
    return TRUE;
}

// 用 EnumWindows 找 pid 对应的窗口句柄；叠加层跟随该窗口客户区。
static HWND findWindowForPid(DWORD pid) {
    PidWindowCtx ctx{ pid, nullptr, nullptr, -1 };
    EnumWindows(enumPidWindowProc, (LPARAM)&ctx);
    return ctx.found ? ctx.found : ctx.hiddenFallback;
}

// 用 Toolhelp32 快照枚举所有进程名等于 exeName 的 PID（_wcsicmp 不区分大小写）。
// 三平台通常都是 war3.exe；attachGame 还会尝试常见别名并回退窗口标题。
static std::vector<DWORD> findProcessIds(const std::wstring& exeName) {
    std::vector<DWORD> pids;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return pids;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, exeName.c_str()) == 0) pids.push_back(pe.th32ProcessID);
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return pids;
}

// 只读校验单个补丁站点：读取当前字节，接受 orig（未打）或 patch（残留），
// 其他值返回 false 并记录标签+地址；不在这里写内存。
static bool makeSite(uintptr_t addr, const std::vector<uint8_t>& orig, const std::vector<uint8_t>& patch, SiteState& out, const wchar_t* tag) {
    out = SiteState{};
    if (!addr || orig.empty() || orig.size() != patch.size()) return false;
    out.addr = addr; out.orig = orig; out.patch = patch;
    std::vector<uint8_t> cur(orig.size());
    if (!readBytesVec(addr, cur)) { logw(L"%s: unreadable at 0x%08X", tag, (unsigned)addr); return false; }
    if (cur == orig) { out.safe = true; return true; }
    if (cur == patch) { out.safe = true; logw(L"%s: stale-patched detected at 0x%08X", tag, (unsigned)addr); return true; }
    setDiag(L"错误：%s 字节不匹配 0x%08X（RVA 0x%X）", tag, (unsigned)addr, (unsigned)(addr - g_gameDll));
    return false;
}

// 1.26.0.6401 profile（两处独立站点）：
//   fog: Game.dll+0x740930，原 8B 81 70 09 00 00 -> 33 C0 90 90 90 90（函数恒返回 false）
//   unit: Game.dll+0x3A1563，原 66 8B 0C 41 -> 66 B9 0F 00（mov cx,0Fh 全玩家掩码）
// fog 先试 preferred RVA；再试显式 fallback；都不可用时才 AOB 扫描，且只有唯一命中
// 才接受（该 DLL 的签名有 5 处命中，多命中必须显式 fallback）。
static bool resolve126Sites(std::vector<SiteState>& fogSites, std::vector<SiteState>& unitSites) {
    fogSites.clear(); unitSites.clear();
    if (!g_gameDll) return false;
    // --- fog getter
    const auto& fo = g_cfg.fogOrigExpected;
    const auto& fp = g_cfg.fogPatch;
    if (!fo.empty() && fo.size() == fp.size()) {
        uintptr_t addr = 0;
        auto matchAt = [&](uintptr_t a) -> bool {
            std::vector<uint8_t> cur(fo.size());
            if (!readBytesVec(a, cur)) return false;
            return cur == fo || cur == fp;
        };
        if (g_cfg.fogPreferredRva && matchAt(g_gameDll + g_cfg.fogPreferredRva)) addr = g_gameDll + g_cfg.fogPreferredRva;
        else if (g_cfg.fogFallbackRva && matchAt(g_gameDll + g_cfg.fogFallbackRva)) addr = g_gameDll + g_cfg.fogFallbackRva;
        else if (!g_cfg.fogFallbackRva) {
            std::vector<uintptr_t> hits = scanAob(g_gameDll, g_gameSize, g_cfg.fogAob);
            for (size_t i = 0; i < hits.size(); ++i) logw(L"fog AOB candidate[%u] RVA=0x%X", (unsigned)i, (unsigned)(hits[i] - g_gameDll));
            if (hits.size() == 1) addr = hits[0];
            else if (hits.size() > 1) logw(L"fog AOB ambiguous (%u hits): set fog_fallback_rva explicitly", (unsigned)hits.size());
        }
        if (addr) {
            SiteState st;
            if (makeSite(addr, fo, fp, st, L"fog")) fogSites.push_back(st);
        } else {
            logw(L"1.26 profile: fog site not validated");
        }
    }
    // --- unit visibility
    if (g_cfg.unitRva) {
        SiteState st;
        if (makeSite(g_gameDll + g_cfg.unitRva, g_cfg.unitOrigExpected, g_cfg.unitPatch, st, L"unit")) unitSites.push_back(st);
        else logw(L"1.26 profile: unit site not validated RVA=0x%X", g_cfg.unitRva);
    }
    return allSitesSafe(fogSites) && allSitesSafe(unitSites);
}

// 1.27.0.52240 profile. Code sites verified against Game.dll 1.27.0.52240 bytes and the
// public iseethedead 1.27 maphack patch table (all four sites documented there; the
// click-bypass site 0x6516A3 is intentionally NOT applied here - view only, no fog clicks).
// 1.27.0.52240（1.27a）profile：1.27a 联合主特性十一站点 + 可选两站点（v1.10 起），全部放入 unitSites，fogSites 留空。
// 源字节已对照 1.27.0.52240 Game.dll 样本与公开 iseethedead 1.27 patch 表：
//   0x1BFEE5 75 34  jne -> EB 34  main map: always draw offscreen unit/model
//   0x370AD3 74 26  je  -> EB 26  invisible-unit visibility bypass
//   0x3BD7E5 8B C6  mov eax,esi -> 33 C0 xor eax,eax  minimap all units
// 0x6516A3 点击旁路故意不打，保留迷雾内不可点击语义。
static bool resolve127Sites(std::vector<SiteState>& fogSites, std::vector<SiteState>& unitSites, std::vector<SiteState>& heroSites) {
    fogSites.clear(); unitSites.clear(); heroSites.clear();
    if (!g_gameDll) return false;
    struct Def { uint32_t rva; const uint8_t* orig; const uint8_t* patch; size_t n; const wchar_t* tag; };
    static const uint8_t o_main[1]={0x75}, p_main[1]={0xEB};
    static const uint8_t o_inv[1]={0x74}, p_inv[1]={0xEB};
    static const uint8_t o_mini[2]={0x8B,0xC6}, p_mini[2]={0x33,0xC0};
    static const uint8_t nop6[6] = {0x90,0x90,0x90,0x90,0x90,0x90};
    static const uint8_t jne6_a[6] = {0x0F,0x85,0x7A,0x04,0x00,0x00}; // +0x280 alt-icon skip
    static const uint8_t jne6_b[6] = {0x0F,0x85,0x70,0x04,0x00,0x00}; // +0x60 bit0 skip
    static const uint8_t jne6_c[6] = {0x0F,0x85,0x61,0x04,0x00,0x00}; // HideOnMinimap skip
    static const uint8_t fullclear_o[6] = {0x0F,0x84,0x0E,0x01,0x00,0x00}; // je 0x3BAAB6
    static const uint8_t fullclear_p[6] = {0xE9,0x0F,0x01,0x00,0x00,0x90}; // jmp 0x3BAAB6 unconditionally
    static const uint8_t fullspan_o[2] = {0x74,0x18}; // je 0x3BAAB6 skip offset calc
    static const uint8_t fullspan_p[2] = {0xEB,0x18}; // jmp always: force eax=0x40000, edx/edi unchanged (full 256x256 copy)
    static const uint8_t je6_d[6]  = {0x0F,0x84,0xAC,0x04,0x00,0x00}; // +0x20 bit1 visibility skip
    static const uint8_t je2[2]    = {0x74,0x2F}; // invisible/hidden +0x5F block
    static const uint8_t jmp2[2]   = {0xEB,0x2F};
    static const uint8_t jne6_e[6] = {0x0F,0x85,0xB6,0x04,0x00,0x00}; // object +0x20 nonzero skip
    static const uint8_t herodot_o[3] = {0x85,0xC9,0x74};
    static const uint8_t herodot_p[3] = {0x33,0xC0,0xC3}; // xor eax,eax; ret -> IsHeroIcon=0 -> ordinary dot path
    static const uint8_t nativeforce_o[2] = {0x75,0x06}; // jne 0x3BF133
    static const uint8_t nativeforce_p[2] = {0x90,0x90}; // NOP -> 0x3BF110 返回 1，强制原生英雄图标路径
    static const uint8_t herobig_call_o[5] = {0xE8,0xAA,0x0E,0x2B,0x00};
    static const uint8_t herobig_call_p[5] = {0xE8,0xFC,0x12,0x11,0x00};
    static const uint8_t herobig_stub_o[34] = {0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC};
    static const uint8_t herobig_stub_p[34] = {0x8B,0x41,0x30,0xC1,0xE8,0x18,0x2D,0x41,0x00,0x00,0x00,0x3D,0x19,0x00,0x00,0x00,0x0F,0x96,0xC0,0x0F,0xB6,0xC0,0x85,0xC0,0x74,0x03,0xC2,0x04,0x00,0xE9,0x8C,0xFB,0x19,0x00};
    const Def defs[] = {
        { 0x1BFEE5, o_main, p_main, 1, L"127-mainmap" },
        { 0x370AD3, o_inv, p_inv, 1, L"127-invisible" },
        { 0x3BD7E5, o_mini, p_mini, 2, L"127-minimap" },
        // v1.10 补全小地图敌方英雄（1.27a），v1.10-deadfix：移除 0x3BDB07（对象 +0x20 非零跳过）
        // 否则已死亡/移除对象仍会被绘制成圆点，死亡后圆点不会消失。
        // 绕过 updateMiniMap 前置过滤；并将 0x3BF110（英雄图标判定）改为恒返回 0，
        // 让英雄直接走普通圆点路径（与已验证可在视野外显示的其他单位同路径）。
        // 0x3BF110: 85 C9 74 .. (test ecx,ecx; je) -> 33 C0 C3 (xor eax,eax; ret)。
        // 视野外单位/英雄的 +0x20 bit1 可见性跳过：移除会导致原生英雄图标在雾外被过滤。
        // 只恢复这一项；0x3BDB07（对象 +0x20 非零跳过）仍保持原逻辑以跳过死亡/已移除对象。
        // v1.10 trail fix: always take full 256x256 background restore path before updateMiniMap
        // (prevents unit dots in fog from persisting after move/death).
        { 0x3BA9A2, fullclear_o, fullclear_p, 6, L"127-minimap-fullclear" },
        { 0x3BAAD0, fullspan_o, fullspan_p, 2, L"127-minimap-fullspan" },
    };
    for (const Def& d : defs) {
        std::vector<uint8_t> orig(d.orig, d.orig + d.n), pat(d.patch, d.patch + d.n);
        SiteState st;
        if (makeSite(g_gameDll + d.rva, orig, pat, st, d.tag)) unitSites.push_back(st);
        else setDiag(L"错误：1.27a profile 站点 %s 字节不符 RVA=0x%X", d.tag, d.rva);
    }
    // v1.10-deadfix：仅保留原生英雄图标路径，不再提供圆点英雄模式。
    // 不写 0x3BF110；NOP 0x3BF12B 的 jne，使 0x3BF110 对 rawcode A-Z 的英雄返回 1，走原生图标队列分支。
    // 同时已移除全部 legacy 过滤绕过站点（0x3BDB07/0x3BDB47 等），恢复死亡/不可见对象的原跳过逻辑。
    {
        SiteState st;
        if (makeSite(g_gameDll + 0x3BF12B, std::vector<uint8_t>(nativeforce_o, nativeforce_o + 2), std::vector<uint8_t>(nativeforce_p, nativeforce_p + 2), st, L"127-hero-native-icon")) unitSites.push_back(st);
        else setDiag(L"错误：1.27a 原生英雄图标站点字节不符 RVA=0x3BF12B");
    }
    // 可选站点：英雄大圆点（默认关闭，用户可在 GUI 勾选或用 runtime.cfg [runtime] hero_dot=1）
    // 将 0x3BDBB1 的 call(0x66EA60) 重定向到 0x4CEEB2 的 34 字节代码洞 stub：
    // rawcode 高字节 A-Z 的英雄返回 1（大圆点分支），其余跳回原函数（小圆点）。
    const Def heroDefs[] = {
        { 0x3BF110, herodot_o, herodot_p, 3, L"127-herobig-predicate" },
        { 0x3BDBB1, herobig_call_o, herobig_call_p, 5, L"127-herobig-call" },
        { 0x4CEEB2, herobig_stub_o, herobig_stub_p, 34, L"127-herobig-stub" },
    };
    for (const Def& d : heroDefs) {
        SiteState st;
        if (makeSite(g_gameDll + d.rva, std::vector<uint8_t>(d.orig, d.orig + d.n), std::vector<uint8_t>(d.patch, d.patch + d.n), st, d.tag)) heroSites.push_back(st);
        else setDiag(L"错误：1.27a 可选项 %s 字节不符 RVA=0x%X", d.tag, d.rva);
    }
    // 1.27 profile uses one combined map-reveal feature (10 mandatory patches). F9 and F10 are
    // aliases on this profile and both mirror g_unitOn/g_fogOn; herobig sites are optional.
    return allSitesSafe(unitSites);
}

// 1.27.1.7085 (1.27b) profile. Sites are the byte-pattern equivalents of the
// verified 1.27.0.52240 sites in official Game.dll 1.27.1.7085 (SHA-256
// d51e5680243fc90e19c9d6074f7fac433c466d3cf5f46e2364291725574d8236):
//   0x1DDAF5 75 34   (1.27a 0x1BFEE5) main map model/unit reveal
//   0x38E263 74 26   (1.27a 0x370AD3) invisible-unit visibility bypass
//   0x3DAEF5 8B C6   (1.27a 0x3BD7E5) minimap all units
//   0x3DB24D/0x3DB257/0x3DB266/0x3DC83B = 1.27a 0x3BDB3D/0x3BDB47/0x3BDB56/0x3BF12B
// 1.27.1.7085（1.27b）profile：1.27a 站点在官方 1.27b Game.dll 中的字节模式等价点：
//   0x1DDAF5 75->EB / 0x38E263 74->EB / 0x3DAEF5 8BC6->33C0 (minimap)
//   0x3DB24D/0x3DB257/0x3DB266 0F85..->90x6 / 0x3DC820 恒返回0 (minimap hero filters)
// 验证样本官方原版 Game.dll 1.27.1.7085 SHA-256:
// d51e5680243fc90e19c9d6074f7fac433c466d3cf5f46e2364291725574d8236。
static bool resolve127bSites(std::vector<SiteState>& fogSites, std::vector<SiteState>& unitSites, std::vector<SiteState>& heroSites) {
    fogSites.clear(); unitSites.clear(); heroSites.clear();
    if (!g_gameDll) return false;
    struct Def { uint32_t rva; const uint8_t* orig; const uint8_t* patch; size_t n; const wchar_t* tag; };
    static const uint8_t o_main[1]={0x75}, p_main[1]={0xEB};
    static const uint8_t o_inv[1]={0x74}, p_inv[1]={0xEB};
    static const uint8_t o_mini[2]={0x8B,0xC6}, p_mini[2]={0x33,0xC0};
    static const uint8_t nop6[6] = {0x90,0x90,0x90,0x90,0x90,0x90};
    static const uint8_t jne6_a[6] = {0x0F,0x85,0x7A,0x04,0x00,0x00};
    static const uint8_t jne6_b[6] = {0x0F,0x85,0x70,0x04,0x00,0x00};
    static const uint8_t jne6_c[6] = {0x0F,0x85,0x61,0x04,0x00,0x00};
    static const uint8_t je6_d[6]  = {0x0F,0x84,0xAC,0x04,0x00,0x00};
    static const uint8_t je2[2]    = {0x74,0x2F};
    static const uint8_t jmp2[2]   = {0xEB,0x2F};
    static const uint8_t jne6_e[6] = {0x0F,0x85,0xB6,0x04,0x00,0x00};
    static const uint8_t fullspan_o[2] = {0x74,0x18}; // je skip offset calc
    static const uint8_t fullspan_p[2] = {0xEB,0x18}; // always full 256x256 copy
    static const uint8_t herodot_o[3] = {0x85,0xC9,0x74};
    static const uint8_t herodot_p[3] = {0x33,0xC0,0xC3}; // xor eax,eax; ret -> IsHeroIcon=0 -> ordinary dot path
    static const uint8_t nativeforce_o[2] = {0x75,0x06}; // jne 0x3DC843
    static const uint8_t nativeforce_p[2] = {0x90,0x90}; // NOP -> 0x3DC820 返回 1，强制原生英雄图标路径

    static const uint8_t herobig_call_o[5] = {0xE8,0xCA,0x0E,0x2B,0x00};
    static const uint8_t herobig_call_p[5] = {0xE8,0x6C,0xDC,0x42,0x00};
    static const uint8_t herobig_stub_o[34] = {0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC};
    static const uint8_t herobig_stub_p[34] = {0x8B,0x41,0x30,0xC1,0xE8,0x18,0x2D,0x41,0x00,0x00,0x00,0x3D,0x19,0x00,0x00,0x00,0x0F,0x96,0xC0,0x0F,0xB6,0xC0,0x85,0xC0,0x74,0x03,0xC2,0x04,0x00,0xE9,0x3C,0x32,0xE8,0xFF};
    const Def defs[] = {
        { 0x1DDAF5, o_main, p_main, 1, L"127b-mainmap" },
        { 0x38E263, o_inv, p_inv, 1, L"127b-invisible" },
        { 0x3DAEF5, o_mini, p_mini, 2, L"127b-minimap" },
        // v1.10 补全小地图敌方英雄（1.27b），v1.10-deadfix：移除对应的 0x3DB217；并将 0x3DC820 改为恒返回 0。
        { 0x3D81E0, fullspan_o, fullspan_p, 2, L"127b-minimap-fullspan" },
    };
    for (const Def& d : defs) {
        SiteState st;
        if (makeSite(g_gameDll + d.rva, std::vector<uint8_t>(d.orig, d.orig + d.n), std::vector<uint8_t>(d.patch, d.patch + d.n), st, d.tag)) unitSites.push_back(st);
        else setDiag(L"错误：1.27b profile 站点 %s 字节不符 RVA=0x%X", d.tag, d.rva);
    }
    // 1.27b：仅原生英雄图标（NOP 0x3DC83B），不写 0x3DC820 圆点判定。
    {
        SiteState st;
        if (makeSite(g_gameDll + 0x3DC83B, std::vector<uint8_t>(nativeforce_o, nativeforce_o + 2), std::vector<uint8_t>(nativeforce_p, nativeforce_p + 2), st, L"127b-hero-native-icon")) unitSites.push_back(st);
        else setDiag(L"错误：1.27b 原生英雄图标站点字节不符 RVA=0x3DC83B");
    }
    const Def heroDefs[] = {
        { 0x3DC820, herodot_o, herodot_p, 3, L"127b-herobig-predicate" },
        { 0x3DB2C1, herobig_call_o, herobig_call_p, 5, L"127b-herobig-call" },
        { 0x808F32, herobig_stub_o, herobig_stub_p, 34, L"127b-herobig-stub" },
    };
    for (const Def& d : heroDefs) {
        SiteState st;
        if (makeSite(g_gameDll + d.rva, std::vector<uint8_t>(d.orig, d.orig + d.n), std::vector<uint8_t>(d.patch, d.patch + d.n), st, d.tag)) heroSites.push_back(st);
        else setDiag(L"错误：1.27b 可选项 %s 字节不符 RVA=0x%X", d.tag, d.rva);
    }
    return allSitesSafe(unitSites);
}

// 1.24.4.6387 profile (used by 11 platform classic DOTA rooms / 1.24e).
// Patch bytes and original bytes come from the public HackOn_124E/HackOff_124E
// memory table for 1.24e; fog site stores an absolute pointer at +0x74D1BB so
// its original 4 bytes are rebuilt from the actual Game.dll base at runtime.
// 1.24.4.6387（1.24e，11 平台经典 DOTA 房）profile：fogSites 2 个 + unitSites 8 个。
// fog: 0x74D1B9 主迷雾（原 8A 90 <base+0xAB7E6C> -> B2 00 90 90 90 90），
//      0x357065 小地图迷雾（88 01 -> 90 90）。
// unit: 0x39EBBC/0x3A2030/0x3A20DB 主视野显示；0x361F7C 小地图单位；
//       0x362391/0x362394/0x39A51B/0x39A52E 隐身单位显示。
// 补丁与原字节来自公开 HackOn_124E/HackOff_124E 表；0x74D1B9 的 orig 含绝对指针，
// 因此按运行时 g_gameDll + 0xAB7E6C 动态构造（见上方头部说明）。
static bool resolve124eSites(std::vector<SiteState>& fogSites, std::vector<SiteState>& unitSites) {
    fogSites.clear(); unitSites.clear();
    if (!g_gameDll) return false;
    // 注意：Def 内嵌定长数组（按值复制），不能用临时复合字面量指针（C++ 全表达式结束即悬空）。
    struct Def { uint32_t rva; uint8_t orig[11]; uint8_t patch[11]; size_t n; const wchar_t* tag; };
    // fog: main map fog write + minimap fog
    const uint8_t f1p[6] = {0xB2,0x00,0x90,0x90,0x90,0x90};
    uint32_t fogPtr = (uint32_t)(g_gameDll + 0xAB7E6C);
    uint8_t f1o[6] = {0x8A,0x90,(uint8_t)(fogPtr),(uint8_t)(fogPtr>>8),(uint8_t)(fogPtr>>16),(uint8_t)(fogPtr>>24)};
    const uint8_t f2o[2] = {0x88,0x01}, f2p[2] = {0x90,0x90};
    { SiteState st; if (makeSite(g_gameDll+0x74D1B9, std::vector<uint8_t>(f1o,f1o+6), std::vector<uint8_t>(f1p,f1p+6), st, L"124e-mainfog")) fogSites.push_back(st); else setDiag(L"错误：1.24e profile 主迷雾站点字节不符 RVA=0x74D1B9"); }
    { SiteState st; if (makeSite(g_gameDll+0x357065, std::vector<uint8_t>(f2o,f2o+2), std::vector<uint8_t>(f2p,f2p+2), st, L"124e-minimapfog")) fogSites.push_back(st); else setDiag(L"错误：1.24e profile 小地图迷雾站点字节不符 RVA=0x357065"); }
    // unit reveal on main map
    const Def defs[] = {
        { 0x39EBBC, {0x74}, {0x75}, 1, L"124e-reveal-1" },
        { 0x3A2030, {0xEB,0x09}, {0x90,0x90}, 2, L"124e-reveal-2" },
        { 0x3A20DB, {0x23,0xCA}, {0x90,0x90}, 2, L"124e-reveal-3" },
        // minimap units
        { 0x361F7C, {0x01}, {0x00}, 1, L"124e-minimap-units" },
        // show invisible units (0x362391/0x362394 + 0x39A51B.. + 0x39A52E..)
        { 0x362391, {0x85}, {0x3B}, 1, L"124e-invis-1" },
        { 0x362394, {0x84}, {0x85}, 1, L"124e-invis-2" },
        { 0x39A51B, {0x8B,0x97,0x98,0x01,0x00,0x00}, {0x90,0x90,0x90,0x90,0x90,0x90}, 6, L"124e-invis-3" },
        { 0x39A52E, {0x0F,0xB7,0x00,0x55,0x50,0x56,0xE8,0xF7,0x7B,0x00,0x00}, {0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x33,0xC0,0x40}, 11, L"124e-invis-4" },
    };
    for (const Def& d : defs) {
        SiteState st;
        if (makeSite(g_gameDll + d.rva, std::vector<uint8_t>(d.orig, d.orig + d.n), std::vector<uint8_t>(d.patch, d.patch + d.n), st, d.tag)) unitSites.push_back(st);
        else setDiag(L"错误：1.24e profile 站点 %s 字节不符 RVA=0x%X", d.tag, d.rva);
    }
    return allSitesSafe(fogSites) && allSitesSafe(unitSites);
}

// 按检测到的 build 选 profile 并解析站点；版本分发中心：
//   52240 -> 1.27a；7085 -> 1.27b；6401 -> 1.26a；6387 -> 1.24e。
// 未知 build 时依次尝试 1.26a -> 1.27a -> 1.27b -> 1.24e 的全站点字节匹配。
// g_buildOk 语义是“该版本允许进入补丁流程”（版本命中或字节兜底命中）；
// 单个特性是否可写还取决于 g_fogSafe/g_unitSafe 以及 setFeatureState 的预校验。
static void configureProfile(DWORD build) {
    g_fogSites.clear(); g_unitSites.clear(); g_heroDotSites.clear();
    g_fogSafe = false; g_unitSafe = false; g_heroDotSafe = false; g_heroDotOn = false;
    g_activeBuild = 0; g_versionOk = false; g_buildOk = false;
    g_dataOnlyActive = false; g_dataFogSaved = false;
    if (g_cfg.dataOnly && build == 52240) {
        // 实验原型：不解析/不写任何 .text 站点，只保留数据地址写入通路。
        g_activeBuild = 52240; g_versionOk = true; g_buildOk = true;
        g_dataOnlyActive = true; g_fogSafe = true; g_unitSafe = true; g_heroDotSafe = false;
        logw(L"profile: DATA-ONLY experiment active build=52240 (no .text patches)");
        return;
    }
    if (build == 52240) {
        g_activeBuild = 52240;
        resolve127Sites(g_fogSites, g_unitSites, g_heroDotSites);
        g_versionOk = true; g_buildOk = true;
    } else if (build == 7085) {
        g_activeBuild = 7085;
        resolve127bSites(g_fogSites, g_unitSites, g_heroDotSites);
        g_versionOk = true; g_buildOk = true;
    } else if (build == 6401) {
        resolve126Sites(g_fogSites, g_unitSites);
        g_activeBuild = 6401; g_versionOk = true; g_buildOk = true;
    } else if (build == 6387) {
        g_activeBuild = 6387;
        resolve124eSites(g_fogSites, g_unitSites);
        g_versionOk = true; g_buildOk = true;
    } else {
        // unknown version resource: fall back to exact code-byte matching
        if (resolve126Sites(g_fogSites, g_unitSites)) { g_activeBuild = 6401; g_buildOk = true; }
        else {
            g_fogSites.clear(); g_unitSites.clear(); g_heroDotSites.clear();
            if (resolve127Sites(g_fogSites, g_unitSites, g_heroDotSites)) { g_activeBuild = 52240; g_buildOk = true; }
            else {
                g_fogSites.clear(); g_unitSites.clear(); g_heroDotSites.clear();
                if (resolve127bSites(g_fogSites, g_unitSites, g_heroDotSites)) { g_activeBuild = 7085; g_buildOk = true; }
                else {
                    g_fogSites.clear(); g_unitSites.clear(); g_heroDotSites.clear();
                    if (resolve124eSites(g_fogSites, g_unitSites)) { g_activeBuild = 6387; g_buildOk = true; }
                }
            }
        }
    }
    refreshSafeFlags();
    logw(L"profile: detectedBuild=%lu activeBuild=%lu versionOk=%d fogSitesSafe=%d unitSitesSafe=%d patchesAllowed=%d",
         build, g_activeBuild, g_versionOk ? 1 : 0, g_fogSafe ? 1 : 0, g_unitSafe ? 1 : 0, g_buildOk ? 1 : 0);
    if (!g_buildOk) logw(L"validation failed: no known profile matches detected build %lu", build);
}

static void setHeroDot(bool on);
static bool isUserAdmin();

// 附着到 war3.exe：
// 1) 枚举进程名（war3.exe 优先，再尝试常见别名 Warcraft III.exe/Warcraft3.exe），
//    都找不到才用窗口标题 "Warcraft III" 取 PID；
// 2) OpenProcess 只需要 VM_READ|VM_WRITE|VM_OPERATION|QUERY_INFORMATION（不要 ALL_ACCESS）；
// 3) findGameModule 找真实 Game.dll 基址/大小/路径；findWindowForPid 找目标窗口；
// 4) configureProfile(build) 做站点只读校验，并清理上次强杀残留（restoreAllSites）。
// 注意：此函数只附着与校验，绝不自动写补丁；用户点按钮/按热键才进 setFeatureState。
// 若版本或字节校验失败，返回 true 但 g_buildOk=false，由 UI 显示不兼容并禁止写入。
static bool attachGame() {
    if (g_proc) return true;
    // 平台/游戏进程常带受保护 DACL：即使管理员也需启用 SeDebugPrivilege 才能打开句柄（v1.10 行为）。
    enableDebugPrivilege();
    std::vector<DWORD> pids = findProcessIds(g_cfg.processName);
    if (pids.empty()) {
        // platform-agnostic fallbacks: KK / 11 / 16 all launch the game as war3.exe,
        // but allow common alternate executable names as well.
        const wchar_t* names[] = { L"war3.exe", L"Warcraft III.exe", L"Warcraft3.exe", L"War3.exe" };
        for (const wchar_t* n : names) {
            if (_wcsicmp(n, g_cfg.processName.c_str()) == 0) continue;
            std::vector<DWORD> more = findProcessIds(n);
            pids.insert(pids.end(), more.begin(), more.end());
        }
    }
    if (pids.empty()) {
        HWND game = FindWindowW(g_cfg.windowTitle.c_str(), nullptr);
        if (game) { DWORD pid = 0; GetWindowThreadProcessId(game, &pid); if (pid) pids.push_back(pid); }
    }
    if (pids.empty()) { setDiag(L"诊断：等待 war3.exe 启动（请先进入平台的对局）"); return false; }

    for (DWORD pid : pids) {
        HANDLE h = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
        if (!h) {
            DWORD err = GetLastError();
            setDiag(L"错误：OpenProcess(PID %lu) 失败 err=%lu（请以管理员运行；err=5 通常为平台拒绝句柄）", pid, err);
            continue;
        }
        uintptr_t base = 0; size_t size = 0; std::wstring path;
        if (!findGameModule(h, base, size, path)) {
            setDiag(L"错误：PID %lu 中未找到 Game.dll（游戏可能尚未进入地图）", pid);
            CloseHandle(h);
            continue;
        }
        HWND game = findWindowForPid(pid);
        if (!game) {
            setDiag(L"错误：PID %lu 没有可用顶层窗口", pid);
            CloseHandle(h);
            continue;
        }
        DWORD build = fileBuildNumber(path);
        logw(L"attached pid=%lu Game.dll base=0x%08X size=0x%X build=%lu path=%s", pid, (unsigned)base, (unsigned)size, build, path.c_str());

        g_proc = h; g_pid = pid; g_gameDll = base; g_gameSize = size; g_gameHwnd = game;
        g_detectedBuild = build;
        g_fogOn = false; g_unitOn = false; g_espOn = false;
        g_dataFogSaved = false;
        configureProfile(build);
        if (!g_buildOk) {
            setDiag(L"错误：检测到 build %lu，但字节不匹配已知 1.24e/1.26a/1.27a/1.27b profile", build);
            return true;
        }
        // A previous instance may have been force-killed while the game stayed alive:
        // restore any known patched site back to its original bytes now.
        restoreAllSites(g_fogSites, L"fog-cleanup");
        restoreAllSites(g_unitSites, L"unit-cleanup");
        restoreAllSites(g_heroDotSites, L"herodot-cleanup");
        g_heroDotOn = false;
        
        g_espOn = espCalibrated();
        g_lastHealthCheck = GetTickCount();
        if (g_fogSafe && g_unitSafe) {
            if (!isUserAdmin()) setDiag(L"提示：非管理员运行；若点击开启显示提示 OpenProcess 写入句柄失败 err=5，请右键“以管理员身份运行”");
            else setDiag(L"正常：PID %lu，build %lu，站点校验通过，等待开启", pid, g_activeBuild);
        } else if (g_diagText.find(L"错误") == std::wstring::npos) setDiag(L"错误：PID %lu build %lu 的站点校验失败，禁止写入", pid, g_activeBuild);
        return true;
    }
    return false;
}

// ----------------------------------------------------------------------------- features
// 一个特性的统一开关。流程：
//   1) 进程/版本/站点列表非空/全部 safe 的前置检查（否则拒绝并置 safeFlag=false）；
//   2) 若目标状态等于当前状态直接返回（幂等）；
//   3) 读取全部站点当前字节做预校验：只允许 orig 或 patch，任何未知字节立刻放弃本次写；
//   4) 逐点写 patch(wantOn) 或 orig(wantOff)，若中途写失败把本次已改站点回滚为 orig；
//   5) 全部成功后更新 currentState。g_fogOn/g_unitOn 只反映“真正写入成功”的状态。
static bool setFeatureState(std::vector<SiteState>& sites, bool wantOn, bool& currentState, bool& safeFlag, const wchar_t* tag) {
    if (!g_proc) { setDiag(L"错误：%s 未连接 war3.exe", tag); return false; }
    if (!g_buildOk) { setDiag(L"错误：%s 版本/字节校验未通过，禁止写入", tag); return false; }
    if (sites.empty()) { setDiag(L"错误：%s 当前 profile 没有可用站点", tag); return false; }
    if (!allSitesSafe(sites)) { safeFlag = false; setDiag(L"错误：%s 站点字节校验失败，禁止写入", tag); return false; }
    if (wantOn == currentState) return true;

    const size_t k = sites.size();
    std::vector<std::vector<uint8_t>> cur(k);
    // pre-validate every site before touching any byte
    for (size_t i = 0; i < k; ++i) {
        SiteState& s = sites[i];
        const size_t n = s.orig.size();
        if (n == 0 || s.patch.size() != n) { s.safe = false; refreshSafeFlags(); return false; }
        cur[i].resize(n);
        if (!readBytesVec(s.addr, cur[i])) { setDiag(L"错误：%s[%u] 读取失败 0x%08X", tag, (unsigned)i, (unsigned)s.addr); s.safe = false; refreshSafeFlags(); return false; }
        if (cur[i] != s.orig && cur[i] != s.patch) {
            setDiag(L"错误：%s[%u] 出现未知字节 0x%08X，已拒绝写入", tag, (unsigned)i, (unsigned)s.addr);
            s.safe = false; currentState = false; refreshSafeFlags(); return false;
        }
    }
    // write sites that need changing; rollback already-changed sites on failure
    std::vector<size_t> changed;
    for (size_t i = 0; i < k; ++i) {
        SiteState& s = sites[i];
        const std::vector<uint8_t>& target = wantOn ? s.patch : s.orig;
        if (cur[i] == target) continue;
        std::vector<uint8_t> dummy;
        if (!writeProtected(s.addr, target.data(), target.size(), false, dummy)) {
            // writeProtected 已给出精确原因（OpenProcess/VirtualProtectEx/WPM）；这里只写日志，不覆盖诊断区文本。
            logw(L"%s[%u]: write failed at 0x%08X - rolling back", tag, (unsigned)i, (unsigned)s.addr);
            for (size_t j : changed) {
                std::vector<uint8_t> d2;
                writeProtected(sites[j].addr, sites[j].orig.data(), sites[j].orig.size(), false, d2);
            }
            return false;
        }
        changed.push_back(i);
    }
    currentState = wantOn;
    logw(L"%s: %s (%u sites)", tag, wantOn ? L"ON" : L"OFF", (unsigned)k);
    setDiag(L"正常：%s %s（%u 个站点）", tag, wantOn ? L"已开启" : L"已关闭", (unsigned)k);
    return true;
}

// 迷雾移除开关。
// - 1.24e/1.26a：操作独立的 g_fogSites（1.24e 主地图+小地图迷雾；1.26a 迷雾 getter）。
// - 1.27a/1.27b：没有独立迷雾站点，此函数作为联合“全图视野”的别名，
//   操作 g_unitSites 并同步 g_fogOn/g_unitOn（F9 与 F10 等价）。
static void setFog(bool on) {
    if (g_dataOnlyActive) { dataOnlySetFog(on); return; }
    if (isCombinedProfile()) {
        // Combined 1.27a/1.27b map-reveal feature: both checkboxes mirror one patch set.
        setFeatureState(g_unitSites, on, g_unitOn, g_unitSafe, L"127-map");
        if (g_unitOn == on) g_fogOn = on;
        return;
    }
    setFeatureState(g_fogSites, on, g_fogOn, g_fogSafe, L"fog");
}

// 全阵营单位可见开关。
// - 1.24e/1.26a：操作独立的 g_unitSites。
// - 1.27a/1.27b：联合主显示增强的主入口（1.27a 5 必选 / 1.27b 4 必选同开同关），并镜像 g_fogOn。
// 注意：部分单位/隐身站点只在本地渲染/可见性计算生效，不向服务器发送任何数据。
static void setUnitVisibility(bool on) {
    if (g_dataOnlyActive) { if (on != g_unitOn) dataOnlySetFog(on); return; }
    if (isCombinedProfile()) {
        setFeatureState(g_unitSites, on, g_unitOn, g_unitSafe, L"127-map");
        g_fogOn = g_unitOn;
        return;
    }
    setFeatureState(g_unitSites, on, g_unitOn, g_unitSafe, L"unit");
}

// 可选“英雄大圆点”开关（仅 1.27a/1.27b 有可选站点）：
// 独立于 g_fogOn/g_unitOn，由 GUI 复选框或 runtime.cfg hero_dot 控制。
// setFeatureState 写两个站点（0x3BDBB1 调用重定向 + 代码洞 stub）；关闭时写回 CC/原 call。
static void setHeroDot(bool on) {
    if (!isCombinedProfile()) { setDiag(L"提示：英雄大圆点仅支持 1.27a/1.27b profile"); return; }
    if (g_heroDotSites.empty()) { setDiag(L"错误：当前 profile 没有英雄大圆点站点"); return; }
    if (!allSitesSafe(g_heroDotSites)) { g_heroDotSafe = false; setDiag(L"错误：英雄大圆点站点字节校验失败，禁止写入"); return; }
    if (on == g_heroDotOn) return;
    setFeatureState(g_heroDotSites, on, g_heroDotOn, g_heroDotSafe, L"hero-big-dot");
}

// 运行期自愈：仅当 currentState==true 时逐点检查。
// 发现补丁被外部还原成 orig -> 自动重写 patch；写失败/发现未知字节 -> 站点 safe=false、
// 整项 currentState=false 并返回 false，防止在平台重置代码后还显示“已开启”假象。
static bool verifyFeatureSites(std::vector<SiteState>& sites, bool& currentState, bool& safeFlag, const wchar_t* tag) {
    if (!currentState || sites.empty()) return true;
    for (size_t i = 0; i < sites.size(); ++i) {
        SiteState& s = sites[i];
        if (!s.safe) { safeFlag = false; currentState = false; return false; }
        std::vector<uint8_t> cur(s.orig.size());
        if (!readBytesVec(s.addr, cur)) continue;
        if (cur == s.orig) {
            std::vector<uint8_t> dummy;
            if (writeProtected(s.addr, s.patch.data(), s.patch.size(), false, dummy)) {
                logw(L"%s[%u]: reverted externally - re-applied at 0x%08X", tag, (unsigned)i, (unsigned)s.addr);
            } else {
                setDiag(L"错误：%s[%u] 自愈重写失败 0x%08X", tag, (unsigned)i, (unsigned)s.addr);
                s.safe = false; safeFlag = false; currentState = false; return false;
            }
        } else if (cur != s.patch) {
            setDiag(L"错误：%s[%u] 出现未知字节 0x%08X，已停用并锁定", tag, (unsigned)i, (unsigned)s.addr);
            s.safe = false; safeFlag = false; currentState = false; return false;
        }
    }
    return true;
}

// 每 500ms 调用一次的自愈入口（g_lastHealthCheck 节流，避免每帧读内存）。
// 1.27a/1.27b 联合 profile 只校验 g_unitSites，并把 g_fogOn 镜像到 g_unitOn；
// 1.24e/1.26a 分别校验 fogSites 与 unitSites。
static void verifyActivePatches() {
    if (!g_proc || !g_buildOk) return;
    DWORD now = GetTickCount();
    if (now - g_lastHealthCheck < 500) return;
    g_lastHealthCheck = now;
    if (g_dataOnlyActive) {
        if (g_fogOn || g_unitOn) dataOnlySetFog(true);
        return;
    }
    if (isCombinedProfile()) {
        verifyFeatureSites(g_unitSites, g_unitOn, g_unitSafe, L"127-map");
        g_fogOn = g_unitOn;
        if (g_heroDotOn) verifyFeatureSites(g_heroDotSites, g_heroDotOn, g_heroDotSafe, L"hero-big-dot");
    } else {
        verifyFeatureSites(g_fogSites, g_fogOn, g_fogSafe, L"fog");
        verifyFeatureSites(g_unitSites, g_unitOn, g_unitSafe, L"unit");
    }
}

// ESP 是否已标定：要求 [esp] enabled=1 且 unit_list_rva、matrix_ptr_rva 都非0。
// 默认 false，所有 ESP UI 与热键都以这个门控判断；未标定时不读取任何堆地址。
static bool espCalibrated() {
    return g_cfg.espEnabled && g_cfg.unitListRva != 0 && g_cfg.matrixPtrRva != 0;
}

// 控件状态同步（33ms 定时器调用；按钮/热键处理里用 force=true 立即刷新）。
// 用 prev* 缓存避免每帧 SetWindowText/BM_SETCHECK 造成闪烁；变化项：
// 连接/版本/安全标志/三个开关/ESP 标定状态/PID。
// 版本相关文案：
//   6387  -> “迷雾移除（主视野+小地图）”“全阵营单位可见（含隐身+小地图）”
//   6401  -> “战争迷雾移除”“全阵营单位可见”
//   52240 -> “全图视野（主视野+小地图+隐身）”，第二复选框禁用并同步
//   7085  -> 同上，文案标注 1.27.1.7085
// 未连接/版本不兼容/部分站点字节校验失败时显示对应红色/橙色状态。
static void updatePanelUi(bool force = false) {
    if (!g_panel || !IsWindow(g_panel) || !IsWindowVisible(g_panel)) return;
    static int prevAttached = -1, prevBuildOk = -1, prevFog = -1, prevUnit = -1, prevEsp = -1, prevCal = -1, prevSafe = -1, prevVersionOk = -1, prevHeroDot = -1, prevNativeIcon = -1;
    static DWORD prevPid = 0, prevBuild = 0, prevActive = 0;
    static std::wstring prevDiag;
    const int cal = espCalibrated() ? 1 : 0;
    const int attached = g_proc ? 1 : 0;
    const int buildOk = g_buildOk ? 1 : 0;
    const int safeState = (g_fogSafe ? 1 : 0) | (g_unitSafe ? 2 : 0);
    static int prevSafeHeroState = -1;
    if (!force && attached == prevAttached && buildOk == prevBuildOk && (int)g_fogOn == prevFog &&
        (int)g_unitOn == prevUnit && (int)g_espOn == prevEsp && cal == prevCal && g_pid == prevPid && safeState == prevSafe &&
        (int)g_heroDotOn == prevHeroDot && (g_heroDotSafe ? 1 : 0) == prevSafeHeroState &&
        (int)g_cfg.nativeHeroIcon == prevNativeIcon &&
        (int)g_versionOk == prevVersionOk && g_detectedBuild == prevBuild && g_activeBuild == prevActive &&
        g_diagText == prevDiag) {
        return;
    }
    prevAttached = attached; prevBuildOk = buildOk; prevPid = g_pid; prevSafe = safeState;
    prevVersionOk = g_versionOk ? 1 : 0; prevBuild = g_detectedBuild; prevActive = g_activeBuild;
    prevFog = g_fogOn; prevUnit = g_unitOn; prevEsp = g_espOn; prevCal = cal;
    prevHeroDot = g_heroDotOn; prevSafeHeroState = g_heroDotSafe ? 1 : 0;
    prevNativeIcon = g_cfg.nativeHeroIcon ? 1 : 0;
    prevDiag = g_diagText;

    HWND mainBtn = GetDlgItem(g_panel, ID_MAIN);
    HWND fogChk = GetDlgItem(g_panel, ID_CHK_FOG);
    HWND unitChk = GetDlgItem(g_panel, ID_CHK_UNIT);
    HWND heroChk = GetDlgItem(g_panel, ID_CHK_HERODOT);
    HWND nativeChk = GetDlgItem(g_panel, ID_CHK_NATIVEICON);
    HWND espChk = GetDlgItem(g_panel, ID_CHK_ESP);
    HWND status = GetDlgItem(g_panel, ID_STATUS);
    HWND hintD = GetDlgItem(g_panel, ID_HINT);
    HWND diagD = GetDlgItem(g_panel, ID_DIAG);

    if (mainBtn) {
        SetWindowTextW(mainBtn, (g_fogOn && g_unitOn) ? L"关闭显示" : L"开启显示");
    }
    if (fogChk) {
        SendMessageW(fogChk, BM_SETCHECK, g_fogOn ? BST_CHECKED : BST_UNCHECKED, 0);
        if (isCombinedProfile()) SetWindowTextW(fogChk, L"综合显示增强（视野/小地图）");
        else if (g_activeBuild == 6387) SetWindowTextW(fogChk, L"视野增强（主视野 + 小地图）  (Ctrl+Alt+F9)");
        else SetWindowTextW(fogChk, L"视野增强  (Ctrl+Alt+F9)");
    }
    if (unitChk) {
        SendMessageW(unitChk, BM_SETCHECK, g_unitOn ? BST_CHECKED : BST_UNCHECKED, 0);
        if (isCombinedProfile()) {
            SetWindowTextW(unitChk, (g_activeBuild == 7085) ? L"（1.27.1.7085：与上方显示增强同步）" : L"（1.27.0.52240：与上方显示增强同步）");
            EnableWindow(unitChk, FALSE);
        } else if (g_activeBuild == 6387) {
            SetWindowTextW(unitChk, L"单位显示增强（含隐身/小地图）  Ctrl+Alt+F10");
            EnableWindow(unitChk, TRUE);
        } else {
            SetWindowTextW(unitChk, L"单位显示增强  (Ctrl+Alt+F10)");
            EnableWindow(unitChk, TRUE);
        }
    }
    if (nativeChk) {
        SendMessageW(nativeChk, BM_SETCHECK, g_cfg.nativeHeroIcon ? BST_CHECKED : BST_UNCHECKED, 0);
        bool nativeAvailable = isCombinedProfile();
        EnableWindow(nativeChk, nativeAvailable ? TRUE : FALSE);
        SetWindowTextW(nativeChk, nativeAvailable ? L"原生英雄图标（默认；取消=普通圆点）" : L"原生英雄图标（仅 1.27a/1.27b）");
    }
    if (heroChk) {
        SendMessageW(heroChk, BM_SETCHECK, g_heroDotOn ? BST_CHECKED : BST_UNCHECKED, 0);
        bool heroAvailable = isCombinedProfile() && !g_heroDotSites.empty() && g_heroDotSafe;
        EnableWindow(heroChk, heroAvailable ? TRUE : FALSE);
        if (heroAvailable) SetWindowTextW(heroChk, L"英雄大圆点（可选，独立开关，比普通单位大）");
        else if (isCombinedProfile()) SetWindowTextW(heroChk, L"英雄大圆点（可选，站点校验失败）");
        else SetWindowTextW(heroChk, L"英雄大圆点（仅 1.27a/1.27b 可选）");
    }
    if (espChk) {
        SendMessageW(espChk, BM_SETCHECK, g_espOn ? BST_CHECKED : BST_UNCHECKED, 0);
        EnableWindow(espChk, cal ? TRUE : FALSE);
        SetWindowTextW(espChk, cal ? L"叠加辅助  (Ctrl+Alt+F11)" : L"叠加辅助（偏移未标定，暂不可用）");
    }
    if (hintD) {
        wchar_t k1[32] = L"无", k2[32] = L"Ctrl+Alt+Q";
        if (g_cfg.panelHotkeyVk) hotkeyName(g_cfg.panelHotkeyVk, k1, _countof(k1));
        wchar_t hint[256];
        if (g_cfg.panelHotkeyVk && g_cfg.altPanelHotkey)
            fmtw(hint, _countof(hint), L"面板热键：%s / %s\r\n视野热键：Ctrl+Alt+F9/F10  ·  诊断可复制", k1, k2);
        else if (g_cfg.panelHotkeyVk)
            fmtw(hint, _countof(hint), L"面板热键：%s\r\n视野热键：Ctrl+Alt+F9/F10  ·  诊断可复制", k1);
        else if (g_cfg.altPanelHotkey)
            fmtw(hint, _countof(hint), L"面板热键：%s\r\n视野热键：Ctrl+Alt+F9/F10  ·  诊断可复制", k2);
        else
            fmtw(hint, _countof(hint), L"面板热键：已禁用（仅按钮）\r\n视野热键：Ctrl+Alt+F9/F10");
        SetWindowTextW(hintD, hint);
    }
    if (diagD) SetWindowTextW(diagD, g_diagText.c_str());
    if (status) {
        wchar_t text[320];
        if (!g_proc) {
            fmtw(text, _countof(text), L"● 等待游戏启动：请先进入 KK 的 DOTA 对局");
        } else if (!g_buildOk) {
            if (g_detectedBuild == 0)
                fmtw(text, _countof(text), L"● 不兼容：无法读取版本资源，字节不匹配已知 1.24e/1.26a/1.27a/1.27b profile");
            else
                fmtw(text, _countof(text), L"● 不兼容：检测到 build %lu，字节不匹配已知 1.24e/1.26a/1.27a/1.27b profile", (unsigned long)g_detectedBuild);
        } else if (!g_fogSafe || !g_unitSafe) {
            fmtw(text, _countof(text), L"● 已连接 PID %lu · 部分指令字节校验失败，已禁止该项写入", (unsigned long)g_pid);
        } else {
            const wchar_t* state = (g_fogOn && g_unitOn) ? L"已开启" : ((g_fogOn || g_unitOn) ? L"部分开启" : L"未开启");
            const wchar_t* ver = (g_activeBuild == 52240) ? L"1.27.0.52240" : ((g_activeBuild == 7085) ? L"1.27.1.7085" : ((g_activeBuild == 6387) ? L"1.24.4.6387" : L"1.26.0.6401"));
            if (!g_versionOk)
                fmtw(text, _countof(text), L"● 已连接 PID %lu · 版本资源异常，字节匹配 %s · 显示：%s", (unsigned long)g_pid, ver, state);
            else
                fmtw(text, _countof(text), L"● 已连接 PID %lu · Game.dll %s · 显示：%s", (unsigned long)g_pid, ver, state);
        }
        SetWindowTextW(status, text);
        g_statusSnapshot = text;
    }
}

// ----------------------------------------------------------------------------- ESP math
// 世界坐标 Vec3（x/y/z 三个 32 位 float），从单位对象 +unitPosOff 读取。
struct Vec3 { float x, y, z; };

// 世界坐标 -> 屏幕像素：使用 Warcraft III 相机视图矩阵的参考公式（1.27 系列外部工具用法）。
// m 已按 matrixTranspose 转置；w = m[12..15]·p，w<0.01 视为在相机后方返回 false。
// width/height 为叠加窗口客户区尺寸；sx/sy 参数保留未用（函数签名兼容旧调用）。
static bool worldToScreen(const float m[16], float sx, float sy, int width, int height, Vec3 pos, float& outX, float& outY) {
    float _x = m[0] * pos.x + m[1] * pos.y + m[2] * pos.z + m[3] - 34.5f;
    float _y = m[4] * pos.x + m[5] * pos.y + m[6] * pos.z + m[7] + 80.0f;
    float w = m[12] * pos.x + m[13] * pos.y + m[14] * pos.z + m[15];
    if (w < 0.01f) return false;
    float x = _x / w;
    float y = _y / w / 1.35f;
    outX = (width / 2.0f * x) + (x + width / 2.0f);
    outY = -(height / 2.0f * y) + (y + height / 2.0f) - 50.0f;
    return true;
}

// 可选队伍配色表：仅当 [esp] unit_team_offset 非0时使用，team 取模索引。
static COLORREF teamColor(uint32_t team) {
    static const COLORREF colors[] = {
        RGB(255, 80, 80), RGB(80, 140, 255), RGB(80, 220, 170), RGB(210, 120, 255),
        RGB(255, 200, 60), RGB(255, 130, 60), RGB(80, 200, 80), RGB(240, 120, 190),
        RGB(120, 200, 255), RGB(200, 200, 200), RGB(170, 100, 255), RGB(100, 255, 210)
    };
    return colors[team % (sizeof(colors) / sizeof(colors[0]))];
}

// 可选 ESP 绘制：读矩阵对象->转置16 float->遍历单位链表->W2S->GDI 画框/血条/队伍色。
// 链表布局（来自 1.27 系列公共工具，1.26a 未标定）：
//   Game.dll+unitListRva 保存 head 节点；每个节点 host 在 +0 处存 next；
//   节点内从首地址起按 unitStride 步进 unitPerNode 个单位，flag(+flagOff)非0为有效；
//   总遍历受 maxNodes*unitPerNode 与硬上限 512 保护。
// 注意：这是可选功能，当前发布默认 enabled=0、unitListRva=0、matrixPtrRva=0。
static void drawEsp(HDC dc, int w, int h) {
    if (!g_espOn) return;
    if (!g_cfg.unitListRva || !g_cfg.matrixPtrRva) { g_unitCount = 0; return; }
    uint32_t matrixObj = 0;
    if (!read32(g_gameDll + g_cfg.matrixPtrRva, matrixObj) || !matrixObj) { g_unitCount = 0; return; }
    float rawMat[16];
    if (!readMem((uintptr_t)matrixObj + g_cfg.matrixOff, rawMat, sizeof(rawMat))) { g_unitCount = 0; return; }
    float m[16];
    if (g_cfg.matrixTranspose) {
        // reference layout: columns are read from the row-major game matrix
        m[0] = rawMat[0];  m[1] = rawMat[4];  m[2] = rawMat[8];  m[3] = rawMat[12];
        m[4] = rawMat[1];  m[5] = rawMat[5];  m[6] = rawMat[9];  m[7] = rawMat[13];
        m[8] = rawMat[2];  m[9] = rawMat[6];  m[10] = rawMat[10]; m[11] = rawMat[14];
        m[12] = rawMat[3]; m[13] = rawMat[7]; m[14] = rawMat[11]; m[15] = rawMat[15];
    } else {
        memcpy(m, rawMat, sizeof(m));
    }

    uint32_t node = 0;
    if (!read32(g_gameDll + g_cfg.unitListRva, node)) { g_unitCount = 0; return; }
    int nodes = 0, total = 0;
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(255, 64, 64));
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldFont = SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    SetBkMode(dc, TRANSPARENT);

    while (node && nodes < g_cfg.maxNodes && total < 512) {
        uintptr_t block = (uintptr_t)node;
        for (int i = 0; i < g_cfg.unitPerNode; ++i) {
            uintptr_t unitAddr = block + (size_t)i * g_cfg.unitStride;
            uint32_t flag = 0;
            if (!read32(unitAddr + g_cfg.unitFlagOff, flag)) break;
            if (!flag) break;
            Vec3 pos{};
            if (!readMem(unitAddr + g_cfg.unitPosOff, &pos, sizeof(pos))) break;
            // reject obvious garbage values
            if (!(pos.x == pos.x && pos.y == pos.y && pos.z == pos.z)) continue;
            if (fabsf(pos.x) > 100000.0f || fabsf(pos.y) > 100000.0f || fabsf(pos.z) > 100000.0f) continue;

            float px = 0, py = 0;
            if (!worldToScreen(m, 0, 0, w, h, pos, px, py)) continue;
            if (px < -50 || py < -50 || px > w + 50 || py > h + 50) continue;

            COLORREF col = RGB(255, 64, 64);
            uint32_t team = 0;
            if (g_cfg.unitTeamOff && read32(unitAddr + g_cfg.unitTeamOff, team)) col = teamColor(team);
            HPEN thisPen = CreatePen(PS_SOLID, 1, col);
            HGDIOBJ prevPen = SelectObject(dc, thisPen);
            const int bw = 12, bh = 24;
            Rectangle(dc, (int)px - bw, (int)py - bh, (int)px + bw, (int)py);
            MoveToEx(dc, (int)px, (int)py, nullptr); LineTo(dc, (int)px, (int)py + bh / 2);
            SelectObject(dc, prevPen);
            DeleteObject(thisPen);

            if (g_cfg.unitHpOff && g_cfg.unitMaxHpOff) {
                float hp = 0, maxhp = 0;
                if (readFloat(unitAddr + g_cfg.unitHpOff, hp) && readFloat(unitAddr + g_cfg.unitMaxHpOff, maxhp) && maxhp > 0.0f) {
                    float pct = std::max(0.0f, std::min(1.0f, hp / maxhp));
                    RECT bar{ (LONG)px - bw, (LONG)py - bh - 5, (LONG)px + bw, (LONG)py - bh - 2 };
                    HBRUSH back = CreateSolidBrush(RGB(30, 30, 30));
                    FillRect(dc, &bar, back); DeleteObject(back);
                    RECT fill = bar; fill.right = bar.left + (LONG)((bar.right - bar.left) * pct);
                    HBRUSH green = CreateSolidBrush(pct > 0.5f ? RGB(60, 220, 80) : (pct > 0.25f ? RGB(240, 200, 50) : RGB(240, 60, 60)));
                    FillRect(dc, &fill, green); DeleteObject(green);
                }
            }
            ++total;
        }
        uint32_t next = 0;
        if (!read32((uintptr_t)node, next)) break;
        if (next == node) break;
        node = next;
        ++nodes;
    }
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldFont);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
    g_unitCount = total;
}

// ----------------------------------------------------------------------------- hotkey polling (no RegisterHotKey)
// 控制台唯一显示/隐藏入口（v1.4/v1.5 修复）：
//   show=true：SW_RESTORE -> SW_SHOWNORMAL（恢复最小化/隐藏） -> SetWindowPos(HWND_TOPMOST,
//   SWP_SHOWWINDOW) -> BringWindowToTop/SetForegroundWindow（仅 activate=true 用于用户按热键时）；
//   show=false：ShowWindow(SW_HIDE)。
// activate=false 用于启动时显示（不抢游戏焦点）；activate=true 用于 Insert 恢复。
static void setPanelVisible(bool show, bool activate) {
    if (!g_panel || !IsWindow(g_panel)) { g_panelVisible = false; return; }
    if (show) {
        // Restore from hidden/minimized and force back to the topmost band. The v1.3 code
        // used SW_SHOWNOACTIVATE only, so a minimized or fullscreen-covered panel could stay
        // invisible even though the visibility flag was toggled.
        if (activate) {
            ShowWindow(g_panel, SW_RESTORE);
            ShowWindow(g_panel, SW_SHOWNORMAL);
        } else {
            ShowWindow(g_panel, IsIconic(g_panel) ? SW_SHOWNOACTIVATE : SW_SHOW);
        }
        SetWindowPos(g_panel, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        if (activate) {
            BringWindowToTop(g_panel);
            SetForegroundWindow(g_panel);
        }
        g_panelVisible = true;
    } else {
        ShowWindow(g_panel, SW_HIDE);
        g_panelVisible = false;
    }
}

static bool g_keyPanelDown = false, g_keyFogDown = false, g_keyUnitDown = false, g_keyEspDown = false;
// 纯轮询热键（不调用 RegisterHotKey、不装键盘钩子）：
//   Insert       全局无条件上升沿 -> setPanelVisible(!g_panelVisible, true)
//   Ctrl+Alt+F9  仅游戏/控制台在前台 -> setFog(!g_fogOn)
//   Ctrl+Alt+F10 仅游戏/控制台在前台 -> setUnitVisibility(!g_unitOn)
//   Ctrl+Alt+F11 仅游戏/控制台在前台 -> ESP 开关（需 espCalibrated）
// g_key*Down 保存上一 tick 状态用于边沿检测；GetAsyncKeyState 最高位 0x8000 表示按下。
// 33ms 轮询意味着极短的按键或切换焦点瞬间理论上可能漏检，正常按键持续 >33ms 无问题。
static void pollHotkeys() {
    auto down = [](int vk) -> bool { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
    HWND fg = GetForegroundWindow();
    DWORD fgPid = 0;
    if (fg) GetWindowThreadProcessId(fg, &fgPid);
    // Accept any foreground window belonging to the game process (platforms may use an
    // owned/child window rather than the exact HWND chosen for the overlay), plus our panel.
    const bool ours = (g_proc && fgPid == g_pid) || (g_panel && (fg == g_panel || (fg && IsChild(g_panel, fg))));
    const bool ctrlAlt = down(VK_CONTROL) && down(VK_MENU);
    // 面板显隐是全局边沿触发，不依赖前台窗口：
    //   主热键 = runtime.cfg [runtime] panel_hotkey_vk（默认 Insert=0x2D；0 表示停用）
    //   备用热键 = Ctrl+Alt+Q（panel_alt_hotkey，默认开启；两者任一按下都触发）。
    // hidden -> SW_RESTORE + TOPMOST + foreground；visible -> SW_HIDE。
    const bool primaryPanel = g_cfg.panelHotkeyVk != 0 && down((int)g_cfg.panelHotkeyVk);
    const bool altPanel = g_cfg.altPanelHotkey && ctrlAlt && down('Q');
    const bool panelDown = primaryPanel || altPanel;
    const bool fog = ours && ctrlAlt && down(VK_F9);
    const bool unit = ours && ctrlAlt && down(VK_F10);
    const bool esp = ours && ctrlAlt && down(VK_F11);
    if (panelDown && !g_keyPanelDown) {
        setPanelVisible(!g_panelVisible, true);
        logw(L"Panel hotkey pressed (%s): panelVisible=%d", altPanel ? L"Ctrl+Alt+Q" : L"primary", g_panelVisible ? 1 : 0);
    }
    if (fog && !g_keyFogDown) setFog(!g_fogOn);
    if (unit && !g_keyUnitDown) setUnitVisibility(!g_unitOn);
    if (esp && !g_keyEspDown) {
        if (!espCalibrated()) {
            logw(L"overlay offsets not calibrated");
        } else {
            g_espOn = !g_espOn;
        }
    }
    g_keyPanelDown = panelDown; g_keyFogDown = fog; g_keyUnitDown = unit; g_keyEspDown = esp;
}

// ----------------------------------------------------------------------------- overlay window
// 叠加层渲染（33ms WM_TIMER 调用）：
//   GetClientRect/ClientToScreen 跟踪游戏窗口客户区 -> MoveWindow 覆盖层；
//   若 overlayOnlyForeground 且游戏不是前台 -> 隐藏；
//   创建兼容 DC/Bitmap，填纯黑（LWA_COLORKEY 透明色），可选状态文字/ESP，BitBlt 到分层窗口。
// 注意：GDI 位图每帧新建/销毁，逻辑集中在单 UI 线程，无工作线程。
static void renderOverlay() {
    if (!g_cfg.drawStatus && !g_espOn) {
        if (g_overlay && IsWindow(g_overlay) && IsWindowVisible(g_overlay)) ShowWindow(g_overlay, SW_HIDE);
        return;
    }
    if (!g_proc || !IsWindow(g_gameHwnd)) return;
    RECT cr{};
    if (!GetClientRect(g_gameHwnd, &cr)) return;
    int cw = cr.right - cr.left, ch = cr.bottom - cr.top;
    if (cw <= 0 || ch <= 0) return;
    POINT origin{ 0, 0 };
    ClientToScreen(g_gameHwnd, &origin);

    if (g_cfg.overlayOnlyForeground) {
        HWND fg = GetForegroundWindow();
        DWORD fgPid = 0;
        if (fg) GetWindowThreadProcessId(fg, &fgPid);
        if (!g_proc || fgPid != g_pid) { ShowWindow(g_overlay, SW_HIDE); return; }
    }
    MoveWindow(g_overlay, origin.x, origin.y, cw, ch, TRUE);
    if (!IsWindowVisible(g_overlay)) ShowWindow(g_overlay, SW_SHOWNOACTIVATE);

    HDC screen = GetDC(g_overlay);
    if (!screen) return;
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateCompatibleBitmap(screen, cw, ch);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    RECT full{ 0, 0, cw, ch };
    HBRUSH black = CreateSolidBrush(RGB(0, 0, 0));
    FillRect(mem, &full, black);
    DeleteObject(black);

    if (g_cfg.drawStatus) {
        wchar_t line[512];
        fmtw(line, _countof(line),
            L"VIEW: %s   UNITS: %s   AUX: %s (n=%d)   DLL=%08lX",
            g_fogOn ? L"ON" : L"OFF", g_unitOn ? L"ON" : L"OFF",
            g_espOn ? L"ON" : (g_cfg.espEnabled ? L"CAL" : L"OFF"), g_unitCount, (unsigned long)g_gameDll);
        HFONT font = CreateFontW(-14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Consolas");
        HGDIOBJ oldFont = SelectObject(mem, font);
        SetBkMode(mem, TRANSPARENT);
        SetTextColor(mem, RGB(0, 255, 120));
        TextOutW(mem, 10, 8, line, (int)wcslen(line));
        SelectObject(mem, oldFont);
        DeleteObject(font);
    }

    if (g_espOn) drawEsp(mem, cw, ch);

    BitBlt(screen, 0, 0, cw, ch, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(g_overlay, screen);
}

#ifdef KKR_DIAG_DUMP
// 诊断构建专用：把 1.27a updateMiniMap 使用的两个单位列表及其对象标志导出到 exe 同目录
// unitdump.txt（ASCII 十六进制/十进制），用于确认视野外英雄是在列表阶段就被排除，
// 还是在循环内被某个标志位过滤。仅在定义了 KKR_DIAG_DUMP 的测试 exe 中编译调用。
static DWORD g_lastDiagDumpTick = 0;
static void dumpUnitDiagIfDue() {
    if (!g_proc || g_activeBuild != 52240) return;
    DWORD now = GetTickCount();
    if (now - g_lastDiagDumpTick < 2000) return;
    g_lastDiagDumpTick = now;
    std::wstring path = g_exeDir + L"\\unitdump.txt";
    FILE* f = _wfopen(path.c_str(), L"w");
    if (!f) return;
    uint32_t ui = 0, obj = 0, cnt1 = 0, arr1 = 0, cnt2 = 0, arr2 = 0;
    read32(g_gameDll + 0xBE6350, ui);
    if (ui) read32(ui + 0x3BC, obj);
    if (obj) {
        read32(obj + 0x604, cnt1); read32(obj + 0x608, arr1);
        read32(obj + 0x654, cnt2); read32(obj + 0x658, arr2);
    }
    fprintf(f, "DC v1.11 DIAG unitdump tick=%lu pid=%lu base=%08X ui=%08X obj=%08X\n",
        (unsigned long)now, (unsigned long)g_pid, (unsigned)g_gameDll, ui, obj);
    fprintf(f, "list1 (+0x600) count=%lu arr=%08X\n", (unsigned long)cnt1, arr1);
    fprintf(f, "list2 (+0x650) count=%lu arr=%08X\n", (unsigned long)cnt2, arr2);
    auto dumpList = [&](const char* tag, uint32_t cnt, uint32_t arr) {
        if (!arr || cnt > 3000) { fprintf(f, "list %s invalid/skipped count=%lu arr=%08X\n", tag, (unsigned long)cnt, arr); return; }
        for (uint32_t i = 0; i < cnt; ++i) {
            uint32_t p = 0;
            if (!read32(arr + i * 4, p) || !p) continue;
            uint32_t f20 = 0, f30 = 0, f5c = 0, f280 = 0;
            uint32_t v2c = 0, v48 = 0, b5f = 0, b60 = 0;
            float px = 0.0f, py = 0.0f;
            read32(p + 0x20, f20); read32(p + 0x30, f30); read32(p + 0x5c, f5c); read32(p + 0x280, f280);
            read32(p + 0x2c, v2c); read32(p + 0x48, v48);
            uint8_t bb = 0;
            if (readMem(p + 0x5f, &bb, 1)) b5f = bb;
            if (readMem(p + 0x60, &bb, 1)) b60 = bb;
            readFloat(p + 0x284, px); readFloat(p + 0x288, py);
            fprintf(f, "%s[%lu] p=%08X f20=%08X f30=%08X f5c=%08X f280=%08X v2c=%04X v48=%04X b5f=%02X b60=%02X pos=%.1f,%.1f\n",
                tag, (unsigned long)i, p, f20, f30, f5c, f280, v2c & 0xffff, v48 & 0xffff, b5f, b60, px, py);
        }
    };
    dumpList("L1", cnt1, arr1);
    dumpList("L2", cnt2, arr2);
    fclose(f);
}
#endif

// 叠加窗口消息处理：
//   WM_TIMER(TIMER_RENDER)：pollHotkeys -> 若无附着/窗口失效则 attach/detach ->
//     若游戏进程退出则 detach -> 否则 verifyActivePatches + renderOverlay ->
//     updatePanelUi。
//   WM_DESTROY：PostQuitMessage 结束主消息循环。
// 注意：v1.3 起自动附着只连接，不自动 setFog/setUnitVisibility；开图必须用户触发。
static LRESULT CALLBACK OverlayWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_TIMER:
        if (wp == TIMER_RENDER) {
            pollHotkeys();
            if (!g_proc || !IsWindow(g_gameHwnd)) {
                if (g_proc) detachGame();
                attachGame();   // attach only; never auto-apply patches at startup/attach
            } else if (WaitForSingleObject(g_proc, 0) == WAIT_OBJECT_0) {
                logw(L"game process exited");
                detachGame();
            } else {
                verifyActivePatches();
                renderOverlay();
#ifdef KKR_DIAG_DUMP
                if (g_fogOn) dumpUnitDiagIfDue();
#endif
            }
            updatePanelUi();
        }
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

// ----------------------------------------------------------------------------- control panel
// 创建控制台子控件并设置统一字体；只为减少 WM_CREATE 重复代码。
// 类名用系统标准 "STATIC"/"BUTTON"，控件 ID 与 PanelWndProc 的 WM_COMMAND 对应。
static HWND makePanelChild(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id, HFONT font) {
    HINSTANCE hi = (HINSTANCE)GetWindowLongPtrW(parent, GWLP_HINSTANCE);
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, parent, (HMENU)(INT_PTR)id, hi, nullptr);
    if (c && font) SendMessageW(c, WM_SETFONT, (WPARAM)font, TRUE);
    return c;
}

// 把当前诊断快照拼成可复制的纯文本：
// 状态行 + 最近诊断 + PID/build/profile/版本资源/站点 safe/开关/模块基址/热键。
static void copyDiagnostics(HWND owner) {
    wchar_t k1[32] = L"无", k2[32] = L"Ctrl+Alt+Q";
    if (g_cfg.panelHotkeyVk) hotkeyName(g_cfg.panelHotkeyVk, k1, _countof(k1));
    wchar_t buf[1200];
    fmtw(buf, _countof(buf),
        L"Display Control v1.11 diag\r\n"
        L"状态: %s\r\n"
        L"诊断: %s\r\n"
        L"PID: %lu  Game.dll base: 0x%08lX  size: 0x%X\r\n"
        L"detectedBuild=%lu activeBuild=%lu versionOk=%d buildOk=%d\r\n"
        L"fogSafe=%d unitSafe=%d fogOn=%d unitOn=%d\r\n"
        L"heroDotSafe=%d heroDotOn=%d nativeHeroIcon=%d\r\n"
        L"panelHotkey=%s altPanel(Ctrl+Alt+Q)=%d\r\n",
        g_statusSnapshot.empty() ? L"(尚未刷新)" : g_statusSnapshot.c_str(),
        g_diagText.c_str(), (unsigned long)g_pid, (unsigned long)g_gameDll, (unsigned)g_gameSize,
        (unsigned long)g_detectedBuild, (unsigned long)g_activeBuild,
        g_versionOk ? 1 : 0, g_buildOk ? 1 : 0, g_fogSafe ? 1 : 0, g_unitSafe ? 1 : 0,
        g_fogOn ? 1 : 0, g_unitOn ? 1 : 0, g_heroDotSafe ? 1 : 0, g_heroDotOn ? 1 : 0, g_cfg.nativeHeroIcon ? 1 : 0, k1, g_cfg.altPanelHotkey ? 1 : 0);
    // 若主热键为空且备用热键关闭，把 k2 也显示出来便于人工核对配置。
    (void)k2;
    if (!OpenClipboard(owner)) { setDiag(L"错误：OpenClipboard 失败 err=%lu", GetLastError()); return; }
    EmptyClipboard();
    SIZE_T bytes = (wcslen(buf) + 1) * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!h) { CloseClipboard(); setDiag(L"错误：GlobalAlloc 失败 err=%lu", GetLastError()); return; }
    void* dst = GlobalLock(h);
    if (!dst) { GlobalUnlock(h); GlobalFree(h); CloseClipboard(); setDiag(L"错误：GlobalLock 失败"); return; }
    memcpy(dst, buf, bytes);
    GlobalUnlock(h);
    if (!SetClipboardData(CF_UNICODETEXT, h)) { GlobalFree(h); CloseClipboard(); setDiag(L"错误：SetClipboardData 失败 err=%lu", GetLastError()); return; }
    CloseClipboard();
    setDiag(L"正常：诊断信息已复制到剪贴板");
    updatePanelUi(true);
}

// 图形控制台窗口过程：
// WM_CREATE  创建微软雅黑字体、标题/状态/主按钮/三复选框/提示/重连/退出按钮；
// WM_CTLCOLORSTATIC 状态行按连接/版本/安全状态着色；
// WM_COMMAND:
//   ID_MAIN      未连接先尝试 attach；两项（或联合特性）都开则全关，否则全开；
//   ID_CHK_FOG   读 BM_GETCHECK 后 setFog(want)；未连接时先 attach，失败则弹窗并回滚勾选；
//   ID_CHK_UNIT  同上 setUnitVisibility(want)（1.27a/b 下该控件被禁用并同步）；
//   ID_CHK_ESP   仅 espCalibrated 时可切换，否则保持关闭；
//   ID_REATTACH  detachGame -> attachGame -> 成功且校验通过则同时开启两项（显式“重新应用”）；
//   ID_COPY_DIAG copyDiagnostics() -> 状态/诊断/版本/PID/热键复制到剪贴板；
//   ID_QUIT      DestroyWindow(WindMain) -> 主循环退出 -> detachGame 恢复补丁；
// WM_CLOSE   隐藏控制台到后台（不退出进程，可用 Insert 恢复）；
// WM_DESTROY 删除字体并按控件 ID 无关地退出消息循环。
static LRESULT CALLBACK PanelWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        HINSTANCE hi = (HINSTANCE)GetWindowLongPtrW(hwnd, GWLP_HINSTANCE);
        (void)hi;
        g_uiFont = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
        g_boldFont = CreateFontW(-16, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
        g_titleFont = CreateFontW(-24, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");

        makePanelChild(hwnd, L"STATIC", L"Display Control", SS_LEFT, 24, 16, 384, 34, 0, g_titleFont);
        makePanelChild(hwnd, L"STATIC", L"KK / 11 / 16 · War3 1.24e / 1.26a / 1.27a / 1.27b", SS_LEFT, 24, 52, 384, 22, 0, g_uiFont);
        makePanelChild(hwnd, L"STATIC", L"● 正在初始化...", SS_LEFT | SS_NOPREFIX, 24, 80, 384, 22, ID_STATUS, g_boldFont);
        makePanelChild(hwnd, L"BUTTON", L"开启显示", BS_PUSHBUTTON | BS_TEXT, 24, 112, 384, 56, ID_MAIN, g_titleFont);
        makePanelChild(hwnd, L"STATIC", L"单项控制", SS_LEFT, 24, 182, 384, 22, 0, g_boldFont);
        makePanelChild(hwnd, L"BUTTON", L"视野增强  (Ctrl+Alt+F9)", BS_AUTOCHECKBOX | BS_TEXT, 24, 208, 384, 24, ID_CHK_FOG, g_uiFont);
        makePanelChild(hwnd, L"BUTTON", L"单位显示增强  (Ctrl+Alt+F10)", BS_AUTOCHECKBOX | BS_TEXT, 24, 238, 384, 24, ID_CHK_UNIT, g_uiFont);
        makePanelChild(hwnd, L"BUTTON", L"英雄大圆点（可选，仅 1.27a/1.27b）", BS_AUTOCHECKBOX | BS_TEXT, 24, 298, 384, 24, ID_CHK_HERODOT, g_uiFont);
        makePanelChild(hwnd, L"BUTTON", L"叠加辅助", BS_AUTOCHECKBOX | BS_TEXT, 24, 328, 384, 24, ID_CHK_ESP, g_uiFont);
        makePanelChild(hwnd, L"STATIC", L"面板热键：Insert / Ctrl+Alt+Q\r\n视野热键：Ctrl+Alt+F9/F10  ·  诊断可复制", SS_LEFT, 24, 366, 384, 44, ID_HINT, g_uiFont);
        makePanelChild(hwnd, L"BUTTON", L"重新连接 / 重新应用", BS_PUSHBUTTON | BS_TEXT, 24, 428, 186, 38, ID_REATTACH, g_uiFont);
        makePanelChild(hwnd, L"BUTTON", L"退出并恢复补丁", BS_PUSHBUTTON | BS_TEXT, 222, 428, 186, 38, ID_QUIT, g_uiFont);
        makePanelChild(hwnd, L"STATIC", L"诊断：等待 war3.exe 启动", SS_LEFT | SS_NOPREFIX, 24, 484, 384, 46, ID_DIAG, g_uiFont);
        makePanelChild(hwnd, L"BUTTON", L"复制诊断信息", BS_PUSHBUTTON | BS_TEXT, 24, 534, 384, 34, ID_COPY_DIAG, g_uiFont);
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        HDC hdc = (HDC)wp;
        HWND child = (HWND)lp;
        int id = GetDlgCtrlID(child);
        SetBkMode(hdc, TRANSPARENT);
        if (id == ID_STATUS) {
            if (!g_proc) SetTextColor(hdc, RGB(176, 96, 0));
            else if (!g_buildOk) SetTextColor(hdc, RGB(190, 32, 32));
            else SetTextColor(hdc, RGB(0, 132, 64));
        } else if (id == ID_DIAG) {
            if (g_diagText.rfind(L"错误", 0) == 0) SetTextColor(hdc, RGB(190, 32, 32));
            else if (g_diagText.rfind(L"正常", 0) == 0) SetTextColor(hdc, RGB(0, 132, 64));
            else SetTextColor(hdc, RGB(40, 60, 90));
        } else {
            SetTextColor(hdc, RGB(28, 38, 52));
        }
        return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
    }
    case WM_COMMAND: {
        auto tryAttach = [&]() -> bool {
            if (!g_proc) attachGame();
            if (!g_proc) {
                MessageBoxW(hwnd, L"未连接 war3.exe。\n请先进入 KK 的 DOTA1 6.83d 对局；若已进入仍失败，请看诊断区错误（OpenProcess err=5 需以管理员运行/平台拒绝句柄）。", L"未连接", MB_OK | MB_ICONINFORMATION);
                return false;
            }
            if (!g_buildOk) {
                MessageBoxW(hwnd, L"当前 Game.dll 不在受支持版本内：1.24e / 1.26a / 1.27a / 1.27b，\n且目标指令字节不匹配。已拒绝写入补丁。", L"版本不匹配", MB_OK | MB_ICONWARNING);
                return false;
            }
            return true;
        };
        switch (LOWORD(wp)) {
        case ID_MAIN:
            if (!tryAttach()) { updatePanelUi(true); return 0; }
            if (g_fogOn && g_unitOn) {
                if (g_heroDotOn) setHeroDot(false);
                setFog(false);
                setUnitVisibility(false);
            } else {
                setFog(true);
                setUnitVisibility(true);
                if (g_cfg.heroDotDefault && isCombinedProfile() && g_heroDotSafe) setHeroDot(true);
            }
            updatePanelUi(true);
            return 0;
        case ID_CHK_FOG: {
            bool want = SendMessageW(GetDlgItem(hwnd, ID_CHK_FOG), BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (want && !tryAttach()) { updatePanelUi(true); return 0; }
            setFog(want);
            updatePanelUi(true);
            return 0;
        }
        case ID_CHK_UNIT: {
            bool want = SendMessageW(GetDlgItem(hwnd, ID_CHK_UNIT), BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (want && !tryAttach()) { updatePanelUi(true); return 0; }
            setUnitVisibility(want);
            updatePanelUi(true);
            return 0;
        }
        case ID_CHK_HERODOT: {
            bool want = SendMessageW(GetDlgItem(hwnd, ID_CHK_HERODOT), BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (want && !tryAttach()) { updatePanelUi(true); return 0; }
            setHeroDot(want);
            updatePanelUi(true);
            return 0;
        }
        case ID_CHK_ESP: {
            bool want = SendMessageW(GetDlgItem(hwnd, ID_CHK_ESP), BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (!espCalibrated()) {
                g_espOn = false;
                updatePanelUi(true);
                return 0;
            }
            g_espOn = want;
            updatePanelUi(true);
            return 0;
        }
        case ID_REATTACH: {
            bool keepHeroDot = g_heroDotOn || g_cfg.heroDotDefault;
            detachGame();
            attachGame();
            if (g_proc && g_buildOk) {
                setFog(true);
                setUnitVisibility(true);
                if (keepHeroDot && isCombinedProfile() && g_heroDotSafe) setHeroDot(true);
            }
            updatePanelUi(true);
            return 0;
        }
        case ID_COPY_DIAG: copyDiagnostics(hwnd); return 0;
        case ID_QUIT: DestroyWindow(hwnd); PostQuitMessage(0); return 0;
        }
        return 0;
    }
    case WM_CLOSE:
        setPanelVisible(false, false); return 0;
    case WM_DESTROY:
        if (g_uiFont) { DeleteObject(g_uiFont); g_uiFont = nullptr; }
        if (g_boldFont) { DeleteObject(g_boldFont); g_boldFont = nullptr; }
        if (g_titleFont) { DeleteObject(g_titleFont); g_titleFont = nullptr; }
        PostQuitMessage(0); return 0;
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

// 用 CheckTokenMembership(Administrators) 判断当前进程是否已提权（不依赖 shell32 的
// IsUserAnAdmin 旧 API）。wWinMain 非管理员时通过 ShellExecuteW("runas") 重启自身。
static bool isUserAdmin() {
    // 用 TokenElevation 判断“当前进程是否已提升”；不要用 CheckTokenMembership 查 Administrators 组：
    // 标准管理员在 UAC 过滤令牌下组的 enabled 状态容易导致误判，令 auto_elevate 不触发。
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    TOKEN_ELEVATION te{};
    DWORD sz = 0;
    bool elevated = false;
    if (GetTokenInformation(tok, TokenElevation, &te, sizeof(te), &sz)) elevated = (te.TokenIsElevated != 0);
    CloseHandle(tok);
    return elevated;
}


// ----------------------------------------------------------------------------- entry
// 入口初始化顺序（维护时不要随意改顺序）：
//   SetProcessDPIAware
//   -> 非管理员 ShellExecuteW("runas") 自提权（可 KKR_NO_ELEVATE=1 跳过）
//   -> CreateMutexW 单实例检查（第二个实例提示后退出）
//   -> 计算 exeDir/runtime.cfg/runtime.log，loadConfig（不写默认文件）
//   -> KKR_DEBUG=1 时打开 runtime.log
//   -> 生成随机窗口类名（Cls<QPC><PID>，避免固定窗口类特征）
//   -> 创建 overlay（置顶、分层、透明、TOOLWINDOW、NOACTIVATE，WDA_EXCLUDEFROMCAPTURE）
//   -> 创建 panel（置顶工具窗，显示“DOTA1 开图控制台”，随机类名）
//   -> attachGame()（只附着不自动开图）
//   -> SetTimer(overlay, 33ms) + 消息循环
//   -> 退出：KillTimer、detachGame（恢复站点）、DestroyWindow、关闭日志/互斥量。
// 单实例互斥名固定为 Local\DisplayHelperRuntime_7f3a9c1e；如果更换，请同步文档。
int APIENTRY wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR cmdLine, int showCmd) {
    (void)hPrev; (void)cmdLine; (void)showCmd;
    SetProcessDPIAware();

    wchar_t exePath[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    // v1.11：先算目录并加载 runtime.cfg，再按 auto_elevate 决定是否自动请求 UAC。
    // auto_elevate=1（默认）保持 v1.10 的“双击即自动提权”体验；0 则手动右键管理员运行。
    std::wstring dir = exePath;
    size_t slash = dir.find_last_of(L"\\/");
    g_exeDir = (slash == std::wstring::npos) ? L"." : dir.substr(0, slash);
    g_iniPath = g_exeDir + L"\\runtime.cfg";
    g_logPath = g_exeDir + L"\\runtime.log";
    loadConfig();
    wchar_t noElev[4] = {0};
    if (g_cfg.autoElevate && GetEnvironmentVariableW(L"KKR_NO_ELEVATE", noElev, 4) == 0 && !isUserAdmin()) {
        HINSTANCE h = ShellExecuteW(nullptr, L"runas", exePath, nullptr, nullptr, SW_SHOWNORMAL);
        if ((INT_PTR)h > 32) return 0; // 管理员子进程已启动，原进程退出
        // 用户取消 UAC：继续以当前权限运行，后续写句柄失败时诊断区会提示 err=5
    }
    g_singleMutex = CreateMutexW(nullptr, TRUE, L"Local\\DispCtl_5a1f");
    if (g_singleMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(nullptr, L"Display Control 已在运行。\n请切换到已有窗口，或按面板热键（默认 Insert / 备用 Ctrl+Alt+Q）恢复隐藏的控制台。", L"Display Control", MB_OK | MB_ICONINFORMATION);
        CloseHandle(g_singleMutex);
        g_singleMutex = nullptr;
        return 0;
    }
    // loadConfig 已执行（在 auto_elevate 判断之前，便于读取该配置）
    wchar_t dbg[8] = {0};
    if (GetEnvironmentVariableW(L"KKR_DEBUG", dbg, 8) > 0 && dbg[0] == L'1') {
        g_log = _wfopen(g_logPath.c_str(), L"w, ccs=UTF-8");
        logw(L"dc starting; ini=%s", g_iniPath.c_str());
    }
    LARGE_INTEGER qpc{}; QueryPerformanceCounter(&qpc);
    wchar_t cls[64];
    fmtw(cls, _countof(cls), L"Cls%08X%04X", (unsigned)qpc.LowPart, (unsigned)GetCurrentProcessId());
    g_overlayClass = cls;
    fmtw(cls, _countof(cls), L"Cls%08X%04X", (unsigned)qpc.HighPart, (unsigned)GetCurrentProcessId() ^ 0x5A5A);
    g_panelClass = cls;
    logw(L"config: fogAob=%u bytes fogPatch=%u bytes unitRva=0x%X esp=%d unitList=0x%X",
         (unsigned)g_cfg.fogAob.size(), (unsigned)g_cfg.fogPatch.size(), g_cfg.unitRva,
         g_cfg.espEnabled ? 1 : 0, g_cfg.unitListRva);

    HINSTANCE hi = GetModuleHandleW(nullptr);

    WNDCLASSEXW owc{ sizeof(owc) };
    owc.lpfnWndProc = OverlayWndProc;
    owc.hInstance = hi;
    owc.lpszClassName = g_overlayClass.c_str();
    owc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    owc.hbrBackground = nullptr;
    RegisterClassExW(&owc);

    // v1.11 检测面优化：只有 drawStatus 或 ESP 启用时才创建可见分层 overlay；
    // 默认纯显示增强模式使用 message-only 隐藏窗口承载 TIMER，不产生可见顶置窗口。
    const bool needOverlayWindow = g_cfg.drawStatus || g_cfg.espEnabled;
    if (needOverlayWindow) {
        g_overlay = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TRANSPARENT | WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            g_overlayClass.c_str(), L"", WS_POPUP,
            0, 0, 800, 600, nullptr, nullptr, hi, nullptr);
        if (!g_overlay) { logw(L"CreateWindowEx(overlay) failed err=%lu", GetLastError()); }
        if (g_overlay) {
            SetLayeredWindowAttributes(g_overlay, RGB(0, 0, 0), 0, LWA_COLORKEY);
#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif
            SetWindowDisplayAffinity(g_overlay, WDA_EXCLUDEFROMCAPTURE);
        }
    } else {
        g_overlay = CreateWindowExW(0, g_overlayClass.c_str(), L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, hi, nullptr);
        if (!g_overlay) { logw(L"CreateWindowEx(msg) failed err=%lu", GetLastError()); }
    }

    WNDCLASSEXW pwc{ sizeof(pwc) };
    pwc.lpfnWndProc = PanelWndProc;
    pwc.hInstance = hi;
    pwc.lpszClassName = g_panelClass.c_str();
    pwc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    pwc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    RegisterClassExW(&pwc);
    const DWORD panelStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    const DWORD panelExStyle = WS_EX_TOPMOST | WS_EX_TOOLWINDOW;
    RECT panelRect{ 0, 0, 432, 582 };
    AdjustWindowRectEx(&panelRect, panelStyle, FALSE, panelExStyle);
    g_panel = CreateWindowExW(panelExStyle, g_panelClass.c_str(), L"Display Control",
        panelStyle, 100, 80, panelRect.right - panelRect.left, panelRect.bottom - panelRect.top, nullptr, nullptr, hi, nullptr);
    if (!g_panel) logw(L"CreateWindowEx(panel) failed err=%lu", GetLastError());
    if (g_panel) {
        setPanelVisible(true, false);
        updatePanelUi(true);
    }

    attachGame();   // attach only; user explicitly starts reveal from the GUI or hotkey
    SetTimer(g_overlay, TIMER_RENDER, 33, nullptr);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    KillTimer(g_overlay, TIMER_RENDER);
    detachGame();
    if (g_overlay) DestroyWindow(g_overlay);
    if (g_panel) DestroyWindow(g_panel);
    logw(L"exit");
    if (g_log) { fclose(g_log); g_log = nullptr; }
    if (g_singleMutex) { ReleaseMutex(g_singleMutex); CloseHandle(g_singleMutex); g_singleMutex = nullptr; }
    return 0;
}

#ifdef KKR_WINMAIN_WRAPPER
// Zig 0.11 的 MSVCRT 目标链接器需要经典 WinMainCRTStartup/_WinMain 入口；
// 正常 wWinMain 仍保留，包装器只把命令行转成 wide 版 argv 交给 wWinMain。
extern "C" int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmdLine, int nCmdShow) {
    (void)lpCmdLine;
    return wWinMain(hInst, hPrev, GetCommandLineW(), nCmdShow);
}
#endif
