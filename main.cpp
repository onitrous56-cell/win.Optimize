// WinRamOptimizer - Native Zero-Dependency 32-bit (x86) Windows Optimizer
// Supports Windows 7 Starter (32-bit) through Windows 11 26H2 (64-bit)
// Build:
//   i686-w64-mingw32-windres resource.rc -o resource.o
//   i686-w64-mingw32-g++ -O2 -static -mwindows main.cpp resource.o -o WinRamOptimizer.exe -lpsapi -ladvapi32 -lcomctl32 -lshell32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WINVER
#define WINVER 0x0601
#endif
#ifndef _WIN32_IE
#define _WIN32_IE 0x0800
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <winsvc.h>
#include <winreg.h>
#include <commctrl.h>
#include <shellapi.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <wchar.h>
#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <string>
#include <vector>

// Compatibility fallbacks for older MinGW headers
#ifndef PBM_SETSTATE
#define PBM_SETSTATE (WM_USER + 16)
#endif
#ifndef PBST_NORMAL
#define PBST_NORMAL 0x0001
#endif
#ifndef PBST_ERROR
#define PBST_ERROR 0x0002
#endif
#ifndef PBST_PAUSED
#define PBST_PAUSED 0x0003
#endif
#ifndef KEY_WOW64_64KEY
#define KEY_WOW64_64KEY 0x0100
#endif
#ifndef PROCESS_QUERY_LIMITED_INFORMATION
#define PROCESS_QUERY_LIMITED_INFORMATION 0x1000
#endif
#ifndef VER_NT_WORKSTATION
#define VER_NT_WORKSTATION 0x0000001
#endif
#ifndef PRODUCT_STARTER
#define PRODUCT_STARTER 0x0000000B
#endif
#ifndef PRODUCT_HOME_BASIC
#define PRODUCT_HOME_BASIC 0x00000002
#endif
#ifndef PRODUCT_HOME_PREMIUM
#define PRODUCT_HOME_PREMIUM 0x00000003
#endif
#ifndef PRODUCT_CORE
#define PRODUCT_CORE 0x00000065
#endif
#ifndef PRODUCT_PROFESSIONAL
#define PRODUCT_PROFESSIONAL 0x00000030
#endif
#ifndef PRODUCT_ENTERPRISE
#define PRODUCT_ENTERPRISE 0x00000004
#endif
#ifndef PRODUCT_ULTIMATE
#define PRODUCT_ULTIMATE 0x00000001
#endif
#ifndef IMAGE_FILE_MACHINE_ARM64
#define IMAGE_FILE_MACHINE_ARM64 0xAA64
#endif
#ifndef IMAGE_FILE_MACHINE_AMD64
#define IMAGE_FILE_MACHINE_AMD64 0x8664
#endif
#ifndef ECM_FIRST
#define ECM_FIRST 0x1500
#endif

// Custom Window Messages
#define WM_TRAYICON        (WM_APP + 1)
#define WM_APP_RESTORE_PT  (WM_APP + 2)
#define WM_APP_APPX_DONE   (WM_APP + 3)

// Timers
#define TIMER_RAM_POLL     1

// Tray menu IDs
#define IDM_TRAY_OPEN      2001
#define IDM_TRAY_TRIM      2002
#define IDM_TRAY_AUTOTRIM  2003
#define IDM_TRAY_EXIT      2004

// Control IDs
enum ControlID {
    IDC_TAB_MAIN = 1000,

    // Dashboard
    IDC_BTN_TRIM_NOW = 1100,
    IDC_BTN_DRY_SCAN,
    IDC_BTN_RESTORE_PT,
    IDC_BTN_RESTORE_ALL_DASH,
    IDC_LBL_OS,
    IDC_LBL_ARCH,
    IDC_LBL_TIER,
    IDC_LBL_BACKUP_STATUS,
    IDC_LBL_RAM_SUMMARY,
    IDC_LBL_RAM_PERCENT,
    IDC_PRG_RAM,
    IDC_EDT_LOG,
    IDC_BTN_CLEAR_LOG,

    // Services & Tweaks
    IDC_CHK_DRYRUN_ST = 1200,
    IDC_BTN_REC_ST,
    IDC_BTN_APPLY_ST,
    IDC_BTN_RESTORE_ALL_ST,

    // OS Bloat Removal
    IDC_CHK_DRYRUN_BLOAT = 1300,
    IDC_BTN_REC_BLOAT,
    IDC_BTN_APPLY_BLOAT,
    IDC_BTN_APPLY_APPX,
    IDC_LBL_BLOAT_DISABLED,

    // Tray & Auto-Trim
    IDC_CHK_MIN_TO_TRAY = 1400,
    IDC_CHK_AUTO_TRIM,
    IDC_EDT_THRESHOLD,
    IDC_UD_THRESHOLD,
    IDC_BTN_MIN_TRAY_NOW,
    IDC_BTN_SAVE_TRAY,
    IDC_LBL_TRAY_STATUS,

    // Dynamic checkbox base ranges
    IDC_SVC_BASE = 3000,
    IDC_REG_BASE = 3100,
    IDC_BLOAT_REG_BASE = 3200,
    IDC_APPX_BASE = 3300
};

// Dynamic ntdll / kernel32 / user32 / srclient structs and typedefs
struct MY_OSVERSIONINFOEXW {
    ULONG  dwOSVersionInfoSize;
    ULONG  dwMajorVersion;
    ULONG  dwMinorVersion;
    ULONG  dwBuildNumber;
    ULONG  dwPlatformId;
    WCHAR  szCSDVersion[128];
    USHORT wServicePackMajor;
    USHORT wServicePackMinor;
    USHORT wSuiteMask;
    UCHAR  wProductType;
    UCHAR  wReserved;
};

#pragma pack(push, 1)
struct MY_RESTOREPOINTINFOW {
    DWORD dwEventType;
    DWORD dwRestorePtType;
    INT64 llSequenceNumber;
    WCHAR szDescription[256];
};

struct MY_STATEMGRSTATUS {
    DWORD nStatus;
    INT64 llSequenceNumber;
};
#pragma pack(pop)

typedef LONG (WINAPI *PFN_RtlGetVersion)(MY_OSVERSIONINFOEXW*);
typedef BOOL (WINAPI *PFN_IsWow64Process)(HANDLE, PBOOL);
typedef BOOL (WINAPI *PFN_IsWow64Process2)(HANDLE, USHORT*, USHORT*);
typedef BOOL (WINAPI *PFN_GetProductInfo)(DWORD, DWORD, DWORD, DWORD, PDWORD);
typedef BOOL (WINAPI *PFN_SetProcessDPIAware)(void);
typedef BOOL (WINAPI *PFN_SRSetRestorePointW)(MY_RESTOREPOINTINFOW*, MY_STATEMGRSTATUS*);

// RAM Tiers
enum RamTier {
    TIER_ULTRA_LOW = 0, // <= 2 GB
    TIER_LOW       = 1, // <= 4 GB
    TIER_STANDARD  = 2  // 8 GB+ (or > 4.5 GB)
};

// OS Info
struct SystemInfo {
    ULONG majorVer;
    ULONG minorVer;
    ULONG buildNum;
    bool  isWorkstation;
    bool  isWin7;
    bool  isWin8Or81;
    bool  isWin10;
    bool  isWin11;
    bool  isWin10Or11;
    bool  isWin11_24H2Plus;
    bool  is64BitOS;
    bool  isARM64OS;
    DWORD productType;
    std::wstring displayVersion;
    std::wstring osName;
    std::wstring archName;
    ULONGLONG totalPhysBytes;
    ULONGLONG availPhysBytes;
    DWORD memoryLoad;
    RamTier ramTier;
    std::wstring tierName;
};

// Service Tweak Definition
struct ServiceTweak {
    const wchar_t* serviceName;
    const wchar_t* displayName;
    const wchar_t* description;
    bool win10PlusOnly;
    int  recMask; // bit 0=UltraLow, bit 1=Low, bit 2=Standard
    bool installed;
    DWORD currentStartType;
    bool currentlyRunning;
    HWND hCheck;
    HWND hStatus;
};

// Registry Entry Definition (a tweak can touch 1 or 2 keys)
struct RegOp {
    HKEY           root;
    const wchar_t* subKey;
    const wchar_t* valueName;
    DWORD          type; // REG_DWORD or REG_SZ
    DWORD          dwordVal;
    const wchar_t* strVal;
};

struct RegistryTweak {
    const wchar_t* id;
    const wchar_t* label;
    bool win10PlusOnly;
    bool win11_24H2Only;
    bool isBloatTab;
    int  recMask; // bit 0=UltraLow, bit 1=Low, bit 2=Standard
    RegOp ops[2];
    int   opCount;
    HWND  hCheck;
};

// Optional UWP/Appx Bloat Definition (Win10/11 only)
struct AppxItem {
    const wchar_t* packagePattern;
    const wchar_t* displayName;
    int  recMask;
    HWND hCheck;
};

// Backup INI records
struct BackupService {
    std::wstring name;
    bool  existed;
    DWORD startType;
    bool  wasRunning;
};

struct BackupReg {
    std::wstring root; // "HKLM" or "HKCU"
    bool  wow64_64;
    std::wstring subKey;
    std::wstring valueName;
    bool  existed;
    DWORD type;
    std::wstring data; // decimal for REG_DWORD, raw string for REG_SZ/REG_EXPAND_SZ
};

// Settings
struct AppSettings {
    bool minimizeToTray;
    bool autoTrimEnabled;
    int  autoTrimThresholdPct; // free RAM %
};

// Globals
static HINSTANCE  g_hInst = NULL;
static HWND       g_hWnd = NULL;
static HWND       g_hTab = NULL;
static HFONT      g_hFont = NULL;
static HFONT      g_hFontBold = NULL;
static HFONT      g_hFontMetric = NULL;
static HFONT      g_hFontMono = NULL;
static HBRUSH     g_hTabBgBrush = NULL;
static HICON      g_hTrayIcon = NULL;
static UINT       g_wmTaskbarCreated = 0;
static float      g_dpiScale = 1.0f;
static int        g_currentTab = 0;
static bool       g_trayVisible = false;
static bool       g_busyBackground = false;
static DWORD      g_lastAutoTrimTick = 0;
static HANDLE     g_hMutex = NULL;
static CRITICAL_SECTION g_cs;

static SystemInfo   g_sysInfo;
static AppSettings  g_settings = { true, false, 20 };
static std::wstring g_appDir;
static std::wstring g_backupPath;
static std::wstring g_backupRestoredPath;
static std::wstring g_settingsPath;

static HWND g_hTabPages[4] = { NULL, NULL, NULL, NULL };

// Controls needed frequently
static HWND g_hLblOS = NULL;
static HWND g_hLblArch = NULL;
static HWND g_hLblTier = NULL;
static HWND g_hLblBackup = NULL;
static HWND g_hLblRamSummary = NULL;
static HWND g_hLblRamPercent = NULL;
static HWND g_hPrgRam = NULL;
static HWND g_hLog = NULL;
static HWND g_hBtnRestorePt = NULL;
static HWND g_hChkDryST = NULL;
static HWND g_hBtnApplyST = NULL;
static HWND g_hChkDryBloat = NULL;
static HWND g_hBtnApplyBloat = NULL;
static HWND g_hBtnApplyAppx = NULL;
static HWND g_hChkMinTray = NULL;
static HWND g_hChkAutoTrim = NULL;
static HWND g_hEdtThreshold = NULL;
static HWND g_hUdThreshold = NULL;
static HWND g_hLblTrayStatus = NULL;

// Service list
static ServiceTweak g_services[] = {
    { L"SysMain",          L"SysMain / Superfetch",      L"Prefetching cache (helps on ≤4 GB HDD PCs)", false, 0x03, false, 0, false, NULL, NULL },
    { L"WSearch",          L"Windows Search Indexer",    L"Background disk & RAM indexing",             false, 0x01, false, 0, false, NULL, NULL },
    { L"DiagTrack",        L"Telemetry (DiagTrack)",     L"Connected User Experiences & Telemetry",     true,  0x07, false, 0, false, NULL, NULL },
    { L"dmwappushservice", L"WAP Push Telemetry",        L"Diagnostics push message routing",           true,  0x03, false, 0, false, NULL, NULL },
    { L"MapsBroker",       L"Downloaded Maps Manager",   L"Background offline map updates",             true,  0x03, false, 0, false, NULL, NULL },
    { L"Fax",              L"Fax Service",               L"Legacy fax support (if installed)",          false, 0x07, false, 0, false, NULL, NULL },
    { L"WerSvc",           L"Windows Error Reporting",   L"Background crash report uploader",           false, 0x01, false, 0, false, NULL, NULL },
    { L"RemoteRegistry",   L"Remote Registry",           L"Remote registry editing service",            false, 0x07, false, 0, false, NULL, NULL },
    { L"WMPNetworkSvc",    L"WMP Network Sharing",       L"Media Player UPnP sharing service",          false, 0x03, false, 0, false, NULL, NULL },
    { L"RetailDemo",       L"Retail Demo Service",       L"In-store demo mode service",                 true,  0x07, false, 0, false, NULL, NULL },
    { L"lfsvc",            L"Geolocation Service",       L"Background location tracking",               true,  0x01, false, 0, false, NULL, NULL }
};
static const int g_serviceCount = (int)(sizeof(g_services) / sizeof(g_services[0]));

// Registry tweaks (General + Win10/11 OS Bloat)
static RegistryTweak g_regTweaks[] = {
    // Services & Tweaks Tab (Pure Advapi32, No PowerShell)
    {
        L"MinAnimate",
        L"Disable Window Minimize/Maximize Animations",
        false, false, false, 0x01,
        {
            { HKEY_CURRENT_USER, L"Control Panel\\Desktop\\WindowMetrics", L"MinAnimate", REG_SZ, 0, L"0" }
        }, 1, NULL
    },
    {
        L"TaskbarAnim",
        L"Disable Taskbar Animations",
        false, false, false, 0x01,
        {
            { HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", L"TaskbarAnimations", REG_DWORD, 0, NULL }
        }, 1, NULL
    },
    {
        L"MenuDelay",
        L"Zero Menu Show Delay (Snappier Menus)",
        false, false, false, 0x03,
        {
            { HKEY_CURRENT_USER, L"Control Panel\\Desktop", L"MenuShowDelay", REG_SZ, 0, L"0" }
        }, 1, NULL
    },
    {
        L"BackgroundApps",
        L"Disable UWP Background Apps (Win10/11)",
        true, false, false, 0x03,
        {
            { HKEY_LOCAL_MACHINE, L"SOFTWARE\\Policies\\Microsoft\\Windows\\AppPrivacy", L"LetAppsRunInBackground", REG_DWORD, 2, NULL },
            { HKEY_CURRENT_USER,  L"Software\\Microsoft\\Windows\\CurrentVersion\\BackgroundAccessApplications", L"GlobalUserDisabled", REG_DWORD, 1, NULL }
        }, 2, NULL
    },
    {
        L"GameDVR",
        L"Disable Game DVR / Background Recording (Win10/11)",
        true, false, false, 0x03,
        {
            { HKEY_LOCAL_MACHINE, L"SOFTWARE\\Policies\\Microsoft\\Windows\\GameDVR", L"AllowGameDVR", REG_DWORD, 0, NULL }
        }, 1, NULL
    },
    {
        L"TelemetryMin",
        L"Set Diagnostic Telemetry Policy to Minimal (Win10/11)",
        true, false, false, 0x07,
        {
            { HKEY_LOCAL_MACHINE, L"SOFTWARE\\Policies\\Microsoft\\Windows\\DataCollection", L"AllowTelemetry", REG_DWORD, 0, NULL }
        }, 1, NULL
    },

    // OS Bloat Removal Tab (Win10/11 Only)
    {
        L"Copilot",
        L"Disable Windows Copilot (Policy)",
        true, false, true, 0x07,
        {
            { HKEY_LOCAL_MACHINE, L"SOFTWARE\\Policies\\Microsoft\\Windows\\WindowsCopilot", L"TurnOffWindowsCopilot", REG_DWORD, 1, NULL },
            { HKEY_CURRENT_USER,  L"Software\\Policies\\Microsoft\\Windows\\WindowsCopilot", L"TurnOffWindowsCopilot", REG_DWORD, 1, NULL }
        }, 2, NULL
    },
    {
        L"Widgets",
        L"Disable Widgets / News and Interests",
        true, false, true, 0x07,
        {
            { HKEY_LOCAL_MACHINE, L"SOFTWARE\\Policies\\Microsoft\\Dsh", L"AllowNewsAndInterests", REG_DWORD, 0, NULL },
            { HKEY_CURRENT_USER,  L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", L"TaskbarDa", REG_DWORD, 0, NULL }
        }, 2, NULL
    },
    {
        L"ConsumerFeatures",
        L"Disable Consumer Features / Suggested Apps",
        true, false, true, 0x07,
        {
            { HKEY_LOCAL_MACHINE, L"SOFTWARE\\Policies\\Microsoft\\Windows\\CloudContent", L"DisableWindowsConsumerFeatures", REG_DWORD, 1, NULL }
        }, 1, NULL
    },
    {
        L"WebSearch",
        L"Disable Start Menu Web Search Suggestions",
        true, false, true, 0x03,
        {
            { HKEY_LOCAL_MACHINE, L"SOFTWARE\\Policies\\Microsoft\\Windows\\Explorer", L"DisableSearchBoxSuggestions", REG_DWORD, 1, NULL }
        }, 1, NULL
    },
    {
        L"RecallAI",
        L"Disable Recall / AI Snapshots (Win11 24H2+)",
        true, true, true, 0x07,
        {
            { HKEY_LOCAL_MACHINE, L"SOFTWARE\\Policies\\Microsoft\\Windows\\WindowsAI", L"DisableAIDataAnalysis", REG_DWORD, 1, NULL }
        }, 1, NULL
    }
};
static const int g_regTweakCount = (int)(sizeof(g_regTweaks) / sizeof(g_regTweaks[0]));

// Safe removable preinstalled UWP / Appx bloat items (Win10/11 only)
static AppxItem g_appxItems[] = {
    { L"Microsoft.BingNews",                  L"Microsoft News / Start",       0x07, NULL },
    { L"Microsoft.BingWeather",               L"MSN Weather",                  0x03, NULL },
    { L"Clipchamp.Clipchamp",                 L"Clipchamp Video Editor",       0x03, NULL },
    { L"Microsoft.549981C3F5F10",             L"Cortana (Legacy App)",         0x07, NULL },
    { L"Microsoft.Getstarted",                L"Tips / Get Started",           0x07, NULL },
    { L"Microsoft.GetHelp",                   L"Get Help",                     0x01, NULL },
    { L"Microsoft.MicrosoftSolitaireCollection", L"Solitaire Collection",      0x03, NULL },
    { L"Microsoft.WindowsFeedbackHub",        L"Feedback Hub",                 0x03, NULL },
    { L"Microsoft.People",                    L"Microsoft People",             0x03, NULL },
    { L"Microsoft.MicrosoftOfficeHub",        L"Microsoft 365 / Office Hub",   0x01, NULL },
    { L"Microsoft.Todos",                     L"Microsoft To Do",              0x00, NULL },
    { L"Microsoft.YourPhone",                 L"Phone Link / Your Phone",      0x01, NULL },
    { L"Microsoft.GamingApp",                 L"Xbox Gaming App",              0x00, NULL },
    { L"Microsoft.ZuneVideo",                 L"Movies & TV",                  0x00, NULL }
};
static const int g_appxCount = (int)(sizeof(g_appxItems) / sizeof(g_appxItems[0]));

// Forward declarations
static void AppendLog(const std::wstring& msg);
static void UpdateMemoryUI(void);
static void UpdateBackupStatusUI(void);
static void RefreshServiceStatuses(void);
static void UpdateTrayIconAndTip(void);
static void UpdateApplyButtonLabels(void);

// ---------------------------------------------------------------------------
// Utility & String Helpers (CRT-safe across all MinGW-w64 versions)
// ---------------------------------------------------------------------------
static int S(int px) {
    return (int)(px * g_dpiScale + 0.5f);
}

static std::wstring FmtUInt(ULONGLONG v) {
    wchar_t buf[32];
    int idx = 31;
    buf[idx] = L'\0';
    do {
        buf[--idx] = (wchar_t)(L'0' + (v % 10));
        v /= 10;
    } while (v > 0 && idx > 0);
    return std::wstring(&buf[idx]);
}

static std::wstring FmtInt(int v) {
    if (v < 0) {
        return L"-" + FmtUInt((ULONGLONG)(-(LONGLONG)v));
    }
    return FmtUInt((ULONGLONG)v);
}

static std::wstring FmtDouble1(double v) {
    wchar_t buf[64];
    swprintf(buf, 64, L"%.1f", v);
    return std::wstring(buf);
}

static std::wstring FmtDouble2(double v) {
    wchar_t buf[64];
    swprintf(buf, 64, L"%.2f", v);
    return std::wstring(buf);
}

static std::wstring TrimWS(const std::wstring& s) {
    size_t start = 0;
    while (start < s.size() && (s[start] == L' ' || s[start] == L'\t' || s[start] == L'\r' || s[start] == L'\n')) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && (s[end - 1] == L' ' || s[end - 1] == L'\t' || s[end - 1] == L'\r' || s[end - 1] == L'\n')) {
        --end;
    }
    return s.substr(start, end - start);
}

static bool EqualsNoCase(const wchar_t* a, const wchar_t* b) {
    return _wcsicmp(a, b) == 0;
}

static std::wstring WideToEscape(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'\\') out += L"\\\\";
        else if (s[i] == L'\n') out += L"\\n";
        else if (s[i] == L'\r') out += L"\\r";
        else out += s[i];
    }
    return out;
}

static std::wstring EscapeToWide(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'\\' && i + 1 < s.size()) {
            ++i;
            if (s[i] == L'\\') out += L'\\';
            else if (s[i] == L'n') out += L'\n';
            else if (s[i] == L'r') out += L'\r';
            else out += s[i];
        } else {
            out += s[i];
        }
    }
    return out;
}

static std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return std::string();
    int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), NULL, 0, NULL, NULL);
    if (len <= 0) return std::string();
    std::string out(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &out[0], len, NULL, NULL);
    return out;
}

static std::wstring Utf8ToWide(const std::string& u) {
    if (u.empty()) return std::wstring();
    int len = MultiByteToWideChar(CP_UTF8, 0, u.c_str(), (int)u.size(), NULL, 0);
    if (len <= 0) return std::wstring();
    std::wstring out(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, u.c_str(), (int)u.size(), &out[0], len);
    return out;
}

static bool FileExists(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));
}

static std::wstring GetTimestamp(void) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t buf[64];
    swprintf(buf, 64, L"%04d-%02d-%02d %02d:%02d:%02d",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return std::wstring(buf);
}

static std::wstring GetShortTime(void) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t buf[32];
    swprintf(buf, 32, L"%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond);
    return std::wstring(buf);
}

static void InitAppPaths(void) {
    wchar_t buf[MAX_PATH * 2];
    DWORD len = GetModuleFileNameW(NULL, buf, MAX_PATH * 2);
    if (len > 0) {
        std::wstring full(buf, len);
        size_t pos = full.find_last_of(L"\\/");
        if (pos != std::wstring::npos) {
            g_appDir = full.substr(0, pos);
        } else {
            g_appDir = L".";
        }
    } else {
        g_appDir = L".";
    }
    g_backupPath = g_appDir + L"\\backup.ini";
    g_backupRestoredPath = g_appDir + L"\\backup.restored.ini";
    g_settingsPath = g_appDir + L"\\settings.ini";
}

static bool ReadUtf8File(const std::wstring& path, std::wstring& outContent) {
    outContent.clear();
    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    DWORD size = GetFileSize(hFile, NULL);
    if (size == INVALID_FILE_SIZE || size == 0) {
        CloseHandle(hFile);
        return true;
    }
    std::string bytes(size, '\0');
    DWORD read = 0;
    BOOL ok = ReadFile(hFile, &bytes[0], size, &read, NULL);
    CloseHandle(hFile);
    if (!ok) return false;
    bytes.resize(read);

    // Strip UTF-8 BOM if present
    if (bytes.size() >= 3 &&
        (unsigned char)bytes[0] == 0xEF &&
        (unsigned char)bytes[1] == 0xBB &&
        (unsigned char)bytes[2] == 0xBF) {
        bytes.erase(0, 3);
    }
    outContent = Utf8ToWide(bytes);
    return true;
}

static bool WriteUtf8File(const std::wstring& path, const std::wstring& content) {
    std::string bytes = WideToUtf8(content);
    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_WRITE, 0, NULL,
                               CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    BOOL ok = TRUE;
    if (!bytes.empty()) {
        ok = WriteFile(hFile, bytes.data(), (DWORD)bytes.size(), &written, NULL);
    }
    CloseHandle(hFile);
    return ok == TRUE;
}

static std::wstring RootToString(HKEY root) {
    return (root == HKEY_CURRENT_USER) ? L"HKCU" : L"HKLM";
}

static HKEY StringToRoot(const std::wstring& s) {
    if (EqualsNoCase(s.c_str(), L"HKCU")) return HKEY_CURRENT_USER;
    return HKEY_LOCAL_MACHINE;
}

static REGSAM GetRegSamFlags(HKEY root, REGSAM baseAccess) {
    if (root == HKEY_LOCAL_MACHINE && g_sysInfo.is64BitOS) {
        return baseAccess | KEY_WOW64_64KEY;
    }
    return baseAccess;
}

static bool ReadRegStringHelper(HKEY root, const wchar_t* subKey, const wchar_t* valueName, std::wstring& out) {
    out.clear();
    HKEY hKey = NULL;
    if (RegOpenKeyExW(root, subKey, 0, GetRegSamFlags(root, KEY_QUERY_VALUE), &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD cb = 0;
    if (RegQueryValueExW(hKey, valueName, NULL, &type, NULL, &cb) != ERROR_SUCCESS ||
        (type != REG_SZ && type != REG_EXPAND_SZ) || cb == 0) {
        RegCloseKey(hKey);
        return false;
    }
    std::vector<wchar_t> buf((cb / sizeof(wchar_t)) + 2, L'\0');
    if (RegQueryValueExW(hKey, valueName, NULL, &type, (LPBYTE)&buf[0], &cb) == ERROR_SUCCESS) {
        out = std::wstring(&buf[0]);
        RegCloseKey(hKey);
        return true;
    }
    RegCloseKey(hKey);
    return false;
}

static std::wstring StartTypeToLabel(DWORD st) {
    switch (st) {
        case SERVICE_AUTO_START:   return L"Auto";
        case SERVICE_DEMAND_START: return L"Manual";
        case SERVICE_DISABLED:     return L"Disabled";
        case SERVICE_BOOT_START:   return L"Boot";
        case SERVICE_SYSTEM_START: return L"System";
        default:                   return L"Unknown";
    }
}

static std::wstring FormatWin32Error(DWORD err) {
    LPWSTR pBuf = NULL;
    DWORD n = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        NULL, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), (LPWSTR)&pBuf, 0, NULL);
    std::wstring res = L"Error " + FmtUInt(err);
    if (n > 0 && pBuf) {
        res += L": " + TrimWS(std::wstring(pBuf));
        LocalFree(pBuf);
    }
    return res;
}

static int GetTierBit(RamTier t) {
    if (t == TIER_ULTRA_LOW) return 0x01;
    if (t == TIER_LOW)       return 0x02;
    return 0x04;
}

// ---------------------------------------------------------------------------
// Privilege Helper (polite SeDebugPrivilege for broader EmptyWorkingSet)
// ---------------------------------------------------------------------------
static void EnableDebugPrivilege(void) {
    HANDLE hToken = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hToken)) {
        return;
    }
    LUID luid;
    if (LookupPrivilegeValueW(NULL, SE_DEBUG_NAME, &luid)) {
        TOKEN_PRIVILEGES tp;
        tp.PrivilegeCount = 1;
        tp.Privileges[0].Luid = luid;
        tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        AdjustTokenPrivileges(hToken, FALSE, &tp, sizeof(tp), NULL, NULL);
    }
    CloseHandle(hToken);
}

// ---------------------------------------------------------------------------
// OS, Architecture & RAM Detection (RtlGetVersion, IsWow64Process, GlobalMemoryStatusEx)
// ---------------------------------------------------------------------------
static std::wstring GetEditionSuffix(DWORD productType) {
    switch (productType) {
        case PRODUCT_STARTER:      return L"Starter";
        case PRODUCT_HOME_BASIC:   return L"Home Basic";
        case PRODUCT_HOME_PREMIUM: return L"Home Premium";
        case PRODUCT_CORE:         return L"Home";
        case PRODUCT_PROFESSIONAL: return L"Pro";
        case PRODUCT_ENTERPRISE:   return L"Enterprise";
        case PRODUCT_ULTIMATE:     return L"Ultimate";
        default:                   return L"";
    }
}

static void RefreshMemoryStatsOnly(void) {
    MEMORYSTATUSEX msx;
    msx.dwLength = sizeof(msx);
    if (GlobalMemoryStatusEx(&msx)) {
        g_sysInfo.totalPhysBytes = msx.ullTotalPhys;
        g_sysInfo.availPhysBytes = msx.ullAvailPhys;
        g_sysInfo.memoryLoad = msx.dwMemoryLoad;
    }
}

static void DetectSystemInfo(void) {
    g_sysInfo = SystemInfo();
    g_sysInfo.isWorkstation = true;

    // 1. Exact OS version via RtlGetVersion (ntdll.dll) - immune to compatibility shims
    HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll");
    if (hNtdll) {
        PFN_RtlGetVersion pRtlGetVersion =
            (PFN_RtlGetVersion)GetProcAddress(hNtdll, "RtlGetVersion");
        if (pRtlGetVersion) {
            MY_OSVERSIONINFOEXW osv;
            ZeroMemory(&osv, sizeof(osv));
            osv.dwOSVersionInfoSize = sizeof(osv);
            if (pRtlGetVersion(&osv) == 0) {
                g_sysInfo.majorVer = osv.dwMajorVersion;
                g_sysInfo.minorVer = osv.dwMinorVersion;
                g_sysInfo.buildNum = osv.dwBuildNumber;
                g_sysInfo.isWorkstation = (osv.wProductType == VER_NT_WORKSTATION);
            }
        }
    }

    // 2. OS architecture via IsWow64Process (since this executable is 32-bit x86)
    HMODULE hKernel = GetModuleHandleW(L"kernel32.dll");
    if (hKernel) {
        PFN_IsWow64Process pIsWow64 =
            (PFN_IsWow64Process)GetProcAddress(hKernel, "IsWow64Process");
        if (pIsWow64) {
            BOOL wow64 = FALSE;
            if (pIsWow64(GetCurrentProcess(), &wow64) && wow64) {
                g_sysInfo.is64BitOS = true;
            }
        }

        // Optional ARM64 check on Windows 10 1709+ / Windows 11
        PFN_IsWow64Process2 pIsWow64_2 =
            (PFN_IsWow64Process2)GetProcAddress(hKernel, "IsWow64Process2");
        if (pIsWow64_2) {
            USHORT procMachine = 0, nativeMachine = 0;
            if (pIsWow64_2(GetCurrentProcess(), &procMachine, &nativeMachine)) {
                if (nativeMachine == IMAGE_FILE_MACHINE_ARM64) {
                    g_sysInfo.is64BitOS = true;
                    g_sysInfo.isARM64OS = true;
                } else if (nativeMachine == IMAGE_FILE_MACHINE_AMD64) {
                    g_sysInfo.is64BitOS = true;
                }
            }
        }

        // Optional edition lookup
        PFN_GetProductInfo pGetProductInfo =
            (PFN_GetProductInfo)GetProcAddress(hKernel, "GetProductInfo");
        if (pGetProductInfo && g_sysInfo.majorVer >= 6) {
            DWORD pt = 0;
            if (pGetProductInfo(g_sysInfo.majorVer, g_sysInfo.minorVer, 0, 0, &pt)) {
                g_sysInfo.productType = pt;
            }
        }
    }

    // Read DisplayVersion (e.g. 24H2, 25H2, 26H2) or ReleaseId from native 64-bit hive
    if (!ReadRegStringHelper(HKEY_LOCAL_MACHINE,
            L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
            L"DisplayVersion", g_sysInfo.displayVersion)) {
        ReadRegStringHelper(HKEY_LOCAL_MACHINE,
            L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
            L"ReleaseId", g_sysInfo.displayVersion);
    }

    // Classify Windows version
    if (g_sysInfo.majorVer == 6 && g_sysInfo.minorVer == 1) {
        g_sysInfo.isWin7 = true;
        g_sysInfo.osName = g_sysInfo.isWorkstation ? L"Windows 7" : L"Windows Server 2008 R2";
    } else if (g_sysInfo.majorVer == 6 && g_sysInfo.minorVer == 2) {
        g_sysInfo.isWin8Or81 = true;
        g_sysInfo.osName = g_sysInfo.isWorkstation ? L"Windows 8" : L"Windows Server 2012";
    } else if (g_sysInfo.majorVer == 6 && g_sysInfo.minorVer == 3) {
        g_sysInfo.isWin8Or81 = true;
        g_sysInfo.osName = g_sysInfo.isWorkstation ? L"Windows 8.1" : L"Windows Server 2012 R2";
    } else if (g_sysInfo.majorVer == 10 && g_sysInfo.buildNum >= 22000) {
        g_sysInfo.isWin11 = true;
        g_sysInfo.isWin10Or11 = true;
        g_sysInfo.isWin11_24H2Plus = (g_sysInfo.buildNum >= 26100);
        g_sysInfo.osName = g_sysInfo.isWorkstation ? L"Windows 11" : L"Windows Server 2025";
    } else if (g_sysInfo.majorVer == 10) {
        g_sysInfo.isWin10 = true;
        g_sysInfo.isWin10Or11 = true;
        g_sysInfo.osName = g_sysInfo.isWorkstation ? L"Windows 10" : L"Windows Server 2016/2019/2022";
    } else {
        g_sysInfo.osName = L"Windows " + FmtUInt(g_sysInfo.majorVer) + L"." + FmtUInt(g_sysInfo.minorVer);
    }

    std::wstring edition = GetEditionSuffix(g_sysInfo.productType);
    if (!edition.empty() && g_sysInfo.isWorkstation) {
        g_sysInfo.osName += L" " + edition;
    }
    if (!g_sysInfo.displayVersion.empty() && g_sysInfo.isWin10Or11) {
        g_sysInfo.osName += L" " + g_sysInfo.displayVersion;
    }
    g_sysInfo.osName += L" (Build " + FmtUInt(g_sysInfo.buildNum) + L")";

    if (g_sysInfo.isARM64OS) {
        g_sysInfo.archName = L"64-bit ARM64 (running x86 WOW64)";
    } else if (g_sysInfo.is64BitOS) {
        g_sysInfo.archName = L"64-bit x64 (native 64-bit registry via KEY_WOW64_64KEY)";
    } else {
        g_sysInfo.archName = L"32-bit x86";
    }

    // 3. RAM & Adaptive Tier classification
    RefreshMemoryStatsOnly();
    double totalMB = (double)g_sysInfo.totalPhysBytes / (1024.0 * 1024.0);
    if (totalMB <= 2304.0) { // Accounts for hardware-reserved RAM on 2 GB systems
        g_sysInfo.ramTier = TIER_ULTRA_LOW;
        g_sysInfo.tierName = L"Ultra-Low (<= 2 GB)";
    } else if (totalMB <= 4608.0) { // Accounts for hardware-reserved RAM on 4 GB systems
        g_sysInfo.ramTier = TIER_LOW;
        g_sysInfo.tierName = L"Low (<= 4 GB)";
    } else {
        g_sysInfo.ramTier = TIER_STANDARD;
        g_sysInfo.tierName = L"Standard (8 GB+)";
    }
}

// ---------------------------------------------------------------------------
// Settings Persistence (settings.ini)
// ---------------------------------------------------------------------------
static void LoadSettings(void) {
    // Default threshold from adaptive RAM tier
    if (g_sysInfo.ramTier == TIER_ULTRA_LOW) g_settings.autoTrimThresholdPct = 25;
    else if (g_sysInfo.ramTier == TIER_LOW)  g_settings.autoTrimThresholdPct = 20;
    else                                     g_settings.autoTrimThresholdPct = 15;

    std::wstring content;
    if (!ReadUtf8File(g_settingsPath, content)) return;

    size_t pos = 0;
    while (pos < content.size()) {
        size_t nl = content.find(L'\n', pos);
        std::wstring line = (nl == std::wstring::npos) ? content.substr(pos) : content.substr(pos, nl - pos);
        pos = (nl == std::wstring::npos) ? content.size() : nl + 1;
        line = TrimWS(line);
        if (line.empty() || line[0] == L';' || line[0] == L'[' || line[0] == L'#') continue;
        size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) continue;
        std::wstring k = TrimWS(line.substr(0, eq));
        std::wstring v = TrimWS(line.substr(eq + 1));
        if (EqualsNoCase(k.c_str(), L"MinimizeToTray")) g_settings.minimizeToTray = (_wtoi(v.c_str()) != 0);
        else if (EqualsNoCase(k.c_str(), L"AutoTrimEnabled")) g_settings.autoTrimEnabled = (_wtoi(v.c_str()) != 0);
        else if (EqualsNoCase(k.c_str(), L"AutoTrimThresholdPct")) {
            int t = _wtoi(v.c_str());
            if (t >= 5 && t <= 50) g_settings.autoTrimThresholdPct = t;
        }
    }
}

static bool SaveSettings(void) {
    std::wstring out = L"[Tray]\r\n";
    out += L"MinimizeToTray=" + FmtInt(g_settings.minimizeToTray ? 1 : 0) + L"\r\n";
    out += L"AutoTrimEnabled=" + FmtInt(g_settings.autoTrimEnabled ? 1 : 0) + L"\r\n";
    out += L"AutoTrimThresholdPct=" + FmtInt(g_settings.autoTrimThresholdPct) + L"\r\n";
    return WriteUtf8File(g_settingsPath, out);
}

// ---------------------------------------------------------------------------
// Backup INI Engine (First-Write-Wins Original State Preservation)
// ---------------------------------------------------------------------------
static void LoadBackupIni(std::vector<BackupService>& svcs, std::vector<BackupReg>& regs) {
    svcs.clear();
    regs.clear();
    std::wstring content;
    if (!ReadUtf8File(g_backupPath, content)) return;

    std::wstring section;
    int curSvc = -1;
    int curReg = -1;

    size_t pos = 0;
    while (pos < content.size()) {
        size_t nl = content.find(L'\n', pos);
        std::wstring line = (nl == std::wstring::npos) ? content.substr(pos) : content.substr(pos, nl - pos);
        pos = (nl == std::wstring::npos) ? content.size() : nl + 1;
        line = TrimWS(line);
        if (line.empty() || line[0] == L';') continue;

        if (line[0] == L'[' && line[line.size() - 1] == L']') {
            section = line.substr(1, line.size() - 2);
            curSvc = -1;
            curReg = -1;
            if (section.compare(0, 8, L"Service:") == 0) {
                BackupService bs;
                bs.name = section.substr(8);
                bs.existed = true;
                bs.startType = SERVICE_DEMAND_START;
                bs.wasRunning = false;
                svcs.push_back(bs);
                curSvc = (int)svcs.size() - 1;
            } else if (section.compare(0, 9, L"Registry:") == 0) {
                BackupReg br;
                br.root = L"HKLM";
                br.wow64_64 = true;
                br.existed = false;
                br.type = REG_DWORD;
                regs.push_back(br);
                curReg = (int)regs.size() - 1;
            }
            continue;
        }

        size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) continue;
        std::wstring k = TrimWS(line.substr(0, eq));
        std::wstring v = line.substr(eq + 1); // preserve spaces inside registry string values

        if (curSvc >= 0) {
            BackupService& bs = svcs[curSvc];
            if (EqualsNoCase(k.c_str(), L"Existed")) bs.existed = (_wtoi(v.c_str()) != 0);
            else if (EqualsNoCase(k.c_str(), L"StartType")) bs.startType = (DWORD)wcstoul(v.c_str(), NULL, 10);
            else if (EqualsNoCase(k.c_str(), L"WasRunning")) bs.wasRunning = (_wtoi(v.c_str()) != 0);
        } else if (curReg >= 0) {
            BackupReg& br = regs[curReg];
            if (EqualsNoCase(k.c_str(), L"Root")) br.root = TrimWS(v);
            else if (EqualsNoCase(k.c_str(), L"View64")) br.wow64_64 = (_wtoi(v.c_str()) != 0);
            else if (EqualsNoCase(k.c_str(), L"SubKey")) br.subKey = EscapeToWide(v);
            else if (EqualsNoCase(k.c_str(), L"ValueName")) br.valueName = EscapeToWide(v);
            else if (EqualsNoCase(k.c_str(), L"Existed")) br.existed = (_wtoi(v.c_str()) != 0);
            else if (EqualsNoCase(k.c_str(), L"Type")) br.type = (DWORD)wcstoul(v.c_str(), NULL, 10);
            else if (EqualsNoCase(k.c_str(), L"Data")) br.data = EscapeToWide(v);
        }
    }
}

static bool SaveBackupIni(const std::vector<BackupService>& svcs, const std::vector<BackupReg>& regs) {
    std::wstring out = L"; WinRamOptimizer Original State Backup\r\n";
    out += L"[Meta]\r\n";
    out += L"Timestamp=" + GetTimestamp() + L"\r\n";
    out += L"OS=" + g_sysInfo.osName + L"\r\n";
    out += L"Arch=" + (g_sysInfo.is64BitOS ? std::wstring(L"x64") : std::wstring(L"x86")) + L"\r\n\r\n";

    for (size_t i = 0; i < svcs.size(); ++i) {
        const BackupService& bs = svcs[i];
        out += L"[Service:" + bs.name + L"]\r\n";
        out += L"Existed=" + FmtInt(bs.existed ? 1 : 0) + L"\r\n";
        out += L"StartType=" + FmtUInt(bs.startType) + L"\r\n";
        out += L"WasRunning=" + FmtInt(bs.wasRunning ? 1 : 0) + L"\r\n\r\n";
    }

    for (size_t i = 0; i < regs.size(); ++i) {
        const BackupReg& br = regs[i];
        out += L"[Registry:" + FmtUInt((ULONGLONG)i) + L"]\r\n";
        out += L"Root=" + br.root + L"\r\n";
        out += L"View64=" + FmtInt(br.wow64_64 ? 1 : 0) + L"\r\n";
        out += L"SubKey=" + WideToEscape(br.subKey) + L"\r\n";
        out += L"ValueName=" + WideToEscape(br.valueName) + L"\r\n";
        out += L"Existed=" + FmtInt(br.existed ? 1 : 0) + L"\r\n";
        out += L"Type=" + FmtUInt(br.type) + L"\r\n";
        out += L"Data=" + WideToEscape(br.data) + L"\r\n\r\n";
    }

    return WriteUtf8File(g_backupPath, out);
}

static bool HasBackupService(const std::vector<BackupService>& svcs, const wchar_t* name) {
    for (size_t i = 0; i < svcs.size(); ++i) {
        if (EqualsNoCase(svcs[i].name.c_str(), name)) return true;
    }
    return false;
}

static bool HasBackupReg(const std::vector<BackupReg>& regs, const std::wstring& root,
                         const std::wstring& subKey, const std::wstring& valueName) {
    for (size_t i = 0; i < regs.size(); ++i) {
        if (EqualsNoCase(regs[i].root.c_str(), root.c_str()) &&
            EqualsNoCase(regs[i].subKey.c_str(), subKey.c_str()) &&
            EqualsNoCase(regs[i].valueName.c_str(), valueName.c_str())) {
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// Native Service Engine (Advapi32 - No PowerShell)
// ---------------------------------------------------------------------------
static bool QueryServiceStateNative(SC_HANDLE hSCM, const wchar_t* svcName,
                                    bool& outInstalled, DWORD& outStartType, bool& outRunning) {
    outInstalled = false;
    outStartType = SERVICE_DEMAND_START;
    outRunning = false;

    SC_HANDLE hSvc = OpenServiceW(hSCM, svcName, SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS);
    if (!hSvc) return false;

    outInstalled = true;
    DWORD needed = 0;
    QueryServiceConfigW(hSvc, NULL, 0, &needed);
    if (needed > 0) {
        std::vector<BYTE> buf(needed, 0);
        LPQUERY_SERVICE_CONFIGW pCfg = (LPQUERY_SERVICE_CONFIGW)&buf[0];
        if (QueryServiceConfigW(hSvc, pCfg, needed, &needed)) {
            outStartType = pCfg->dwStartType;
        }
    }

    SERVICE_STATUS_PROCESS ssp;
    DWORD sspNeeded = 0;
    if (QueryServiceStatusEx(hSvc, SC_STATUS_PROCESS_INFO, (LPBYTE)&ssp, sizeof(ssp), &sspNeeded)) {
        outRunning = (ssp.dwCurrentState == SERVICE_RUNNING || ssp.dwCurrentState == SERVICE_START_PENDING);
    }

    CloseServiceHandle(hSvc);
    return true;
}

static void RefreshServiceStatuses(void) {
    SC_HANDLE hSCM = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    for (int i = 0; i < g_serviceCount; ++i) {
        ServiceTweak& st = g_services[i];
        st.installed = false;
        if (hSCM) {
            QueryServiceStateNative(hSCM, st.serviceName, st.installed, st.currentStartType, st.currentlyRunning);
        }
        bool osAllowed = (!st.win10PlusOnly || g_sysInfo.isWin10Or11);
        if (st.hCheck) {
            EnableWindow(st.hCheck, (st.installed && osAllowed) ? TRUE : FALSE);
            if (!st.installed || !osAllowed) {
                SendMessageW(st.hCheck, BM_SETCHECK, BST_UNCHECKED, 0);
            }
        }
        if (st.hStatus) {
            std::wstring label;
            if (!osAllowed) {
                label = L"[Win10/11 only]";
            } else if (!st.installed) {
                label = L"[Not installed]";
            } else {
                label = L"[" + StartTypeToLabel(st.currentStartType) + L", " +
                        (st.currentlyRunning ? L"Running]" : L"Stopped]");
            }
            SetWindowTextW(st.hStatus, label.c_str());
        }
    }
    if (hSCM) CloseServiceHandle(hSCM);
}

static bool SetServiceToManualNative(SC_HANDLE hSCM, const wchar_t* svcName,
                                     std::vector<BackupService>& backupList,
                                     std::wstring& outMsg) {
    SC_HANDLE hSvc = OpenServiceW(hSCM, svcName,
        SERVICE_QUERY_CONFIG | SERVICE_CHANGE_CONFIG | SERVICE_QUERY_STATUS | SERVICE_STOP);
    if (!hSvc) {
        outMsg = L"Failed to open service " + std::wstring(svcName) + L" (" + FormatWin32Error(GetLastError()) + L")";
        return false;
    }

    DWORD origStart = SERVICE_DEMAND_START;
    DWORD needed = 0;
    QueryServiceConfigW(hSvc, NULL, 0, &needed);
    if (needed > 0) {
        std::vector<BYTE> buf(needed, 0);
        LPQUERY_SERVICE_CONFIGW pCfg = (LPQUERY_SERVICE_CONFIGW)&buf[0];
        if (QueryServiceConfigW(hSvc, pCfg, needed, &needed)) {
            origStart = pCfg->dwStartType;
        }
    }

    SERVICE_STATUS_PROCESS ssp;
    DWORD sspNeeded = 0;
    bool wasRunning = false;
    if (QueryServiceStatusEx(hSvc, SC_STATUS_PROCESS_INFO, (LPBYTE)&ssp, sizeof(ssp), &sspNeeded)) {
        wasRunning = (ssp.dwCurrentState == SERVICE_RUNNING || ssp.dwCurrentState == SERVICE_START_PENDING);
    }

    // First-write-wins backup
    if (!HasBackupService(backupList, svcName)) {
        BackupService bs;
        bs.name = svcName;
        bs.existed = true;
        bs.startType = origStart;
        bs.wasRunning = wasRunning;
        backupList.push_back(bs);
    }

    BOOL changed = ChangeServiceConfigW(
        hSvc,
        SERVICE_NO_CHANGE,
        SERVICE_DEMAND_START, // Safe Manual mode
        SERVICE_NO_CHANGE,
        NULL, NULL, NULL, NULL, NULL, NULL, NULL);

    if (!changed) {
        DWORD err = GetLastError();
        CloseServiceHandle(hSvc);
        outMsg = L"Failed to set " + std::wstring(svcName) + L" to Manual (" + FormatWin32Error(err) + L")";
        return false;
    }

    std::wstring stopNote;
    if (wasRunning) {
        SERVICE_STATUS status;
        if (ControlService(hSvc, SERVICE_CONTROL_STOP, &status)) {
            stopNote = L" and stopped";
        } else {
            stopNote = L" (will stop on next reboot)";
        }
    }

    CloseServiceHandle(hSvc);
    outMsg = L"Service " + std::wstring(svcName) + L": " + StartTypeToLabel(origStart) +
             L" -> Manual" + stopNote;
    return true;
}

// ---------------------------------------------------------------------------
// Native Registry Engine (Advapi32 + KEY_WOW64_64KEY)
// ---------------------------------------------------------------------------
static bool QueryRegBackup(const RegOp& op, BackupReg& outRec) {
    outRec.root = RootToString(op.root);
    outRec.wow64_64 = (op.root == HKEY_LOCAL_MACHINE && g_sysInfo.is64BitOS);
    outRec.subKey = op.subKey;
    outRec.valueName = op.valueName;
    outRec.existed = false;
    outRec.type = op.type;
    outRec.data.clear();

    HKEY hKey = NULL;
    if (RegOpenKeyExW(op.root, op.subKey, 0, GetRegSamFlags(op.root, KEY_QUERY_VALUE), &hKey) != ERROR_SUCCESS) {
        return true; // Key did not exist -> value did not exist
    }

    DWORD type = 0, cb = 0;
    LONG r = RegQueryValueExW(hKey, op.valueName, NULL, &type, NULL, &cb);
    if (r == ERROR_SUCCESS) {
        outRec.existed = true;
        outRec.type = type;
        if (type == REG_DWORD && cb == sizeof(DWORD)) {
            DWORD val = 0;
            if (RegQueryValueExW(hKey, op.valueName, NULL, &type, (LPBYTE)&val, &cb) == ERROR_SUCCESS) {
                outRec.data = FmtUInt(val);
            }
        } else if ((type == REG_SZ || type == REG_EXPAND_SZ) && cb > 0) {
            std::vector<wchar_t> buf((cb / sizeof(wchar_t)) + 2, L'\0');
            if (RegQueryValueExW(hKey, op.valueName, NULL, &type, (LPBYTE)&buf[0], &cb) == ERROR_SUCCESS) {
                outRec.data = std::wstring(&buf[0]);
            }
        }
    }
    RegCloseKey(hKey);
    return true;
}

static bool ApplyRegOpNative(const RegOp& op, std::vector<BackupReg>& backupList, std::wstring& outMsg) {
    std::wstring rootStr = RootToString(op.root);
    if (!HasBackupReg(backupList, rootStr, op.subKey, op.valueName)) {
        BackupReg br;
        QueryRegBackup(op, br);
        backupList.push_back(br);
    }

    HKEY hKey = NULL;
    DWORD disp = 0;
    LONG r = RegCreateKeyExW(op.root, op.subKey, 0, NULL, REG_OPTION_NON_VOLATILE,
                             GetRegSamFlags(op.root, KEY_SET_VALUE | KEY_QUERY_VALUE),
                             NULL, &hKey, &disp);
    if (r != ERROR_SUCCESS) {
        outMsg = L"Failed to open/create " + rootStr + L"\\" + op.subKey + L" (" + FormatWin32Error((DWORD)r) + L")";
        return false;
    }

    if (op.type == REG_DWORD) {
        DWORD val = op.dwordVal;
        r = RegSetValueExW(hKey, op.valueName, 0, REG_DWORD, (const BYTE*)&val, sizeof(DWORD));
        if (r == ERROR_SUCCESS) {
            outMsg = rootStr + (op.root == HKEY_LOCAL_MACHINE && g_sysInfo.is64BitOS ? L"[64]" : L"") +
                     L"\\" + op.subKey + L" -> " + op.valueName + L" = " + FmtUInt(val);
        }
    } else {
        std::wstring val = op.strVal ? op.strVal : L"";
        DWORD cb = (DWORD)((val.size() + 1) * sizeof(wchar_t));
        r = RegSetValueExW(hKey, op.valueName, 0, REG_SZ, (const BYTE*)val.c_str(), cb);
        if (r == ERROR_SUCCESS) {
            outMsg = rootStr + L"\\" + op.subKey + L" -> " + op.valueName + L" = \"" + val + L"\"";
        }
    }
    RegCloseKey(hKey);

    if (r != ERROR_SUCCESS) {
        outMsg = L"Failed to set " + std::wstring(op.valueName) + L" (" + FormatWin32Error((DWORD)r) + L")";
        return false;
    }
    return true;
}

static void RestoreAllFromBackup(void) {
    if (!FileExists(g_backupPath)) {
        AppendLog(L"[Restore] No backup.ini found. Nothing to restore.");
        MessageBoxW(g_hWnd, L"No backup.ini file was found alongside WinRamOptimizer.exe.",
                    L"1-Click Restore All", MB_ICONINFORMATION);
        return;
    }

    int confirm = MessageBoxW(
        g_hWnd,
        L"Restore all original service start types and registry values saved in backup.ini?",
        L"Confirm 1-Click Restore All",
        MB_YESNO | MB_ICONQUESTION);
    if (confirm != IDYES) return;

    std::vector<BackupService> svcs;
    std::vector<BackupReg> regs;
    LoadBackupIni(svcs, regs);

    int okCount = 0, errCount = 0;
    AppendLog(L"=== 1-Click Restore All Started ===");

    // Restore Services
    SC_HANDLE hSCM = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    for (size_t i = 0; i < svcs.size(); ++i) {
        const BackupService& bs = svcs[i];
        if (!bs.existed || !hSCM) continue;

        SC_HANDLE hSvc = OpenServiceW(hSCM, bs.name.c_str(),
            SERVICE_CHANGE_CONFIG | SERVICE_START | SERVICE_QUERY_STATUS);
        if (!hSvc) {
            AppendLog(L"[Restore][ERR] Service " + bs.name + L": " + FormatWin32Error(GetLastError()));
            ++errCount;
            continue;
        }
        if (ChangeServiceConfigW(hSvc, SERVICE_NO_CHANGE, bs.startType, SERVICE_NO_CHANGE,
                                 NULL, NULL, NULL, NULL, NULL, NULL, NULL)) {
            std::wstring note;
            if (bs.wasRunning && bs.startType == SERVICE_AUTO_START) {
                if (StartServiceW(hSvc, 0, NULL)) note = L" and restarted";
            }
            AppendLog(L"[Restore][OK] Service " + bs.name + L" -> " + StartTypeToLabel(bs.startType) + note);
            ++okCount;
        } else {
            AppendLog(L"[Restore][ERR] Service " + bs.name + L": " + FormatWin32Error(GetLastError()));
            ++errCount;
        }
        CloseServiceHandle(hSvc);
    }
    if (hSCM) CloseServiceHandle(hSCM);

    // Restore Registry
    for (size_t i = 0; i < regs.size(); ++i) {
        const BackupReg& br = regs[i];
        HKEY root = StringToRoot(br.root);
        REGSAM sam = KEY_SET_VALUE | KEY_QUERY_VALUE;
        if (root == HKEY_LOCAL_MACHINE && (br.wow64_64 || g_sysInfo.is64BitOS)) {
            sam |= KEY_WOW64_64KEY;
        }

        if (!br.existed) {
            HKEY hKey = NULL;
            LONG r = RegOpenKeyExW(root, br.subKey.c_str(), 0, sam, &hKey);
            if (r == ERROR_SUCCESS) {
                LONG dr = RegDeleteValueW(hKey, br.valueName.c_str());
                RegCloseKey(hKey);
                if (dr == ERROR_SUCCESS || dr == ERROR_FILE_NOT_FOUND) {
                    AppendLog(L"[Restore][OK] Removed added value " + br.root + L"\\" + br.subKey + L" -> " + br.valueName);
                    ++okCount;
                } else {
                    AppendLog(L"[Restore][ERR] Delete " + br.valueName + L": " + FormatWin32Error((DWORD)dr));
                    ++errCount;
                }
            } else {
                // Key itself no longer exists
                ++okCount;
            }
        } else {
            HKEY hKey = NULL;
            DWORD disp = 0;
            LONG r = RegCreateKeyExW(root, br.subKey.c_str(), 0, NULL, REG_OPTION_NON_VOLATILE,
                                     sam, NULL, &hKey, &disp);
            if (r != ERROR_SUCCESS) {
                AppendLog(L"[Restore][ERR] Open " + br.subKey + L": " + FormatWin32Error((DWORD)r));
                ++errCount;
                continue;
            }
            if (br.type == REG_DWORD) {
                DWORD val = (DWORD)wcstoul(br.data.c_str(), NULL, 10);
                r = RegSetValueExW(hKey, br.valueName.c_str(), 0, REG_DWORD, (const BYTE*)&val, sizeof(DWORD));
            } else {
                DWORD cb = (DWORD)((br.data.size() + 1) * sizeof(wchar_t));
                r = RegSetValueExW(hKey, br.valueName.c_str(), 0, br.type, (const BYTE*)br.data.c_str(), cb);
            }
            RegCloseKey(hKey);
            if (r == ERROR_SUCCESS) {
                AppendLog(L"[Restore][OK] Restored " + br.root + L"\\" + br.subKey + L" -> " + br.valueName + L" = " + br.data);
                ++okCount;
            } else {
                AppendLog(L"[Restore][ERR] Set " + br.valueName + L": " + FormatWin32Error((DWORD)r));
                ++errCount;
            }
        }
    }

    if (errCount == 0) {
        MoveFileExW(g_backupPath.c_str(), g_backupRestoredPath.c_str(), MOVEFILE_REPLACE_EXISTING);
        AppendLog(L"=== Restore Complete: " + FmtInt(okCount) + L" restored, 0 errors (saved as backup.restored.ini) ===");
    } else {
        AppendLog(L"=== Restore Finished: " + FmtInt(okCount) + L" restored, " + FmtInt(errCount) + L" errors (backup.ini retained) ===");
    }

    RefreshServiceStatuses();
    UpdateBackupStatusUI();
}

// ---------------------------------------------------------------------------
// Safe RAM Trimmer (EmptyWorkingSet)
// ---------------------------------------------------------------------------
static bool IsProtectedProcess(DWORD pid, const wchar_t* exeName) {
    if (pid == 0 || pid == 4 || pid == GetCurrentProcessId()) return true;
    static const wchar_t* const protectedList[] = {
        L"[System Process]",
        L"System",
        L"Secure System",
        L"Registry",
        L"MemCompression",
        L"Memory Compression",
        L"smss.exe",
        L"csrss.exe",
        L"wininit.exe",
        L"services.exe",
        L"lsass.exe",
        L"lsm.exe",
        L"winlogon.exe",
        L"dwm.exe",
        L"audiodg.exe",
        L"fontdrvhost.exe",
        L"sihost.exe",
        L"MsMpEng.exe",
        L"NisSrv.exe",
        L"SecurityHealthService.exe",
        L"SgrmBroker.exe",
        L"vmmem"
    };
    for (size_t i = 0; i < sizeof(protectedList) / sizeof(protectedList[0]); ++i) {
        if (EqualsNoCase(exeName, protectedList[i])) return true;
    }
    return false;
}

static void TrimRamSafe(bool isAutoTrim) {
    RefreshMemoryStatsOnly();
    ULONGLONG beforeAvail = g_sysInfo.availPhysBytes;

    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap == INVALID_HANDLE_VALUE) {
        AppendLog(L"[RAM Trim] Failed to enumerate processes (" + FormatWin32Error(GetLastError()) + L").");
        return;
    }

    int trimmed = 0;
    int skipped = 0;
    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(hSnap, &pe)) {
        do {
            if (IsProtectedProcess(pe.th32ProcessID, pe.szExeFile)) {
                ++skipped;
                continue;
            }
            HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_SET_QUOTA,
                                       FALSE, pe.th32ProcessID);
            if (!hProc) {
                ++skipped;
                continue;
            }
            if (EmptyWorkingSet(hProc)) {
                ++trimmed;
            } else {
                ++skipped;
            }
            CloseHandle(hProc);
        } while (Process32NextW(hSnap, &pe));
    }
    CloseHandle(hSnap);

    RefreshMemoryStatsOnly();
    double reclaimedMB = ((double)((LONGLONG)g_sysInfo.availPhysBytes - (LONGLONG)beforeAvail)) / (1024.0 * 1024.0);
    if (reclaimedMB < 0.0) reclaimedMB = 0.0;

    if (isAutoTrim) {
        g_lastAutoTrimTick = GetTickCount();
        AppendLog(L"[Auto-Trim] Trimmed " + FmtInt(trimmed) + L" processes (skipped " + FmtInt(skipped) +
                  L"), reclaimed ~" + FmtDouble1(reclaimedMB) + L" MB free RAM.");
        if (g_hLblTrayStatus) {
            std::wstring s = L"Last auto-trim: " + GetShortTime() + L" — " + FmtInt(trimmed) +
                             L" processes, ~" + FmtDouble1(reclaimedMB) + L" MB reclaimed.";
            SetWindowTextW(g_hLblTrayStatus, s.c_str());
        }
    } else {
        AppendLog(L"[RAM Trim] Trimmed " + FmtInt(trimmed) + L" processes (skipped " + FmtInt(skipped) +
                  L" protected/system), reclaimed ~" + FmtDouble1(reclaimedMB) + L" MB free RAM.");
    }

    UpdateMemoryUI();
    UpdateTrayIconAndTip();
}

// ---------------------------------------------------------------------------
// Recommended Profile Selection & Dry Run Scan
// ---------------------------------------------------------------------------
static void SelectRecommendedAll(bool logIt) {
    int bit = GetTierBit(g_sysInfo.ramTier);
    int svcRec = 0, regRec = 0, bloatRec = 0;

    for (int i = 0; i < g_serviceCount; ++i) {
        bool allowed = g_services[i].installed && (!g_services[i].win10PlusOnly || g_sysInfo.isWin10Or11);
        bool check = allowed && ((g_services[i].recMask & bit) != 0);
        if (g_services[i].hCheck) {
            SendMessageW(g_services[i].hCheck, BM_SETCHECK, check ? BST_CHECKED : BST_UNCHECKED, 0);
        }
        if (check) ++svcRec;
    }

    for (int i = 0; i < g_regTweakCount; ++i) {
        bool allowed = (!g_regTweaks[i].win10PlusOnly || g_sysInfo.isWin10Or11) &&
                       (!g_regTweaks[i].win11_24H2Only || g_sysInfo.isWin11_24H2Plus);
        bool check = allowed && ((g_regTweaks[i].recMask & bit) != 0);
        if (g_regTweaks[i].hCheck) {
            SendMessageW(g_regTweaks[i].hCheck, BM_SETCHECK, check ? BST_CHECKED : BST_UNCHECKED, 0);
        }
        if (check) {
            if (g_regTweaks[i].isBloatTab) ++bloatRec;
            else ++regRec;
        }
    }

    // Never auto-check Appx package uninstallations silently; keep unchecked for safety
    for (int i = 0; i < g_appxCount; ++i) {
        if (g_appxItems[i].hCheck) {
            SendMessageW(g_appxItems[i].hCheck, BM_SETCHECK, BST_UNCHECKED, 0);
        }
    }

    if (logIt) {
        AppendLog(L"[Profile] Selected safe recommended tweaks for " + g_sysInfo.tierName +
                  L": " + FmtInt(svcRec) + L" services, " + FmtInt(regRec) +
                  L" registry tweaks, " + FmtInt(bloatRec) + L" OS bloat policies.");
    }
}

static void SelectRecommendedBloat(void) {
    if (!g_sysInfo.isWin10Or11) return;
    int bit = GetTierBit(g_sysInfo.ramTier);
    int regRec = 0, appxRec = 0;

    for (int i = 0; i < g_regTweakCount; ++i) {
        if (!g_regTweaks[i].isBloatTab) continue;
        bool allowed = (!g_regTweaks[i].win11_24H2Only || g_sysInfo.isWin11_24H2Plus);
        bool check = allowed && ((g_regTweaks[i].recMask & bit) != 0);
        if (g_regTweaks[i].hCheck) {
            SendMessageW(g_regTweaks[i].hCheck, BM_SETCHECK, check ? BST_CHECKED : BST_UNCHECKED, 0);
        }
        if (check) ++regRec;
    }

    for (int i = 0; i < g_appxCount; ++i) {
        bool check = ((g_appxItems[i].recMask & bit) != 0);
        if (g_appxItems[i].hCheck) {
            SendMessageW(g_appxItems[i].hCheck, BM_SETCHECK, check ? BST_CHECKED : BST_UNCHECKED, 0);
        }
        if (check) ++appxRec;
    }

    AppendLog(L"[Bloat Profile] Selected " + FmtInt(regRec) + L" native policies and " +
              FmtInt(appxRec) + L" optional UWP/Appx apps (Dry Run preview recommended first).");
}

static void RunDryRunScan(void) {
    RefreshMemoryStatsOnly();
    RefreshServiceStatuses();
    double totalGB = (double)g_sysInfo.totalPhysBytes / (1024.0 * 1024.0 * 1024.0);
    double freeGB  = (double)g_sysInfo.availPhysBytes / (1024.0 * 1024.0 * 1024.0);

    AppendLog(L"=== Dry Run System Scan (Read-Only, Zero Changes Made) ===");
    AppendLog(L"  OS      : " + g_sysInfo.osName);
    AppendLog(L"  Arch    : " + g_sysInfo.archName);
    AppendLog(L"  RAM     : " + FmtDouble2(totalGB) + L" GB total, " + FmtDouble2(freeGB) +
              L" GB free (" + FmtUInt(g_sysInfo.memoryLoad) + L"% used)");
    AppendLog(L"  Tier    : " + g_sysInfo.tierName);

    int svcAutoRunning = 0;
    for (int i = 0; i < g_serviceCount; ++i) {
        const ServiceTweak& st = g_services[i];
        bool allowed = st.installed && (!st.win10PlusOnly || g_sysInfo.isWin10Or11);
        if (allowed && st.currentStartType == SERVICE_AUTO_START) {
            ++svcAutoRunning;
            AppendLog(L"  [Service] " + std::wstring(st.serviceName) + L" (" + st.displayName +
                      L") - " + st.description + L" -> currently Auto" +
                      (st.currentlyRunning ? L", Running" : L", Stopped") +
                      L" (can switch to Manual)");
        }
    }
    if (svcAutoRunning == 0) {
        AppendLog(L"  [Service] No targeted non-essential services are currently set to Auto.");
    }

    int bit = GetTierBit(g_sysInfo.ramTier);
    int regPreview = 0;
    for (int i = 0; i < g_regTweakCount; ++i) {
        const RegistryTweak& rt = g_regTweaks[i];
        bool allowed = (!rt.win10PlusOnly || g_sysInfo.isWin10Or11) &&
                       (!rt.win11_24H2Only || g_sysInfo.isWin11_24H2Plus);
        if (allowed && (rt.recMask & bit)) {
            ++regPreview;
            std::wstring where = rt.isBloatTab ? L"[OS Bloat]" : L"[Reg Tweak]";
            AppendLog(L"  " + where + L" Recommended: " + rt.label);
        }
    }

    if (!g_sysInfo.isWin10Or11) {
        AppendLog(L"  [OS Bloat] Windows 7/8/8.1 detected: UWP/Appx, Copilot, and Widgets controls are disabled.");
    }
    AppendLog(L"=== Scan Complete: " + FmtInt(svcAutoRunning) + L" Auto services, " +
              FmtInt(regPreview) + L" recommended registry tweaks. ===");
}

// ---------------------------------------------------------------------------
// Apply Handlers (Services & Tweaks / OS Bloat Policies / Appx Removal)
// ---------------------------------------------------------------------------
static void ApplyServicesAndTweaks(void) {
    bool dryRun = (SendMessageW(g_hChkDryST, BM_GETCHECK, 0, 0) == BST_CHECKED);

    int selSvc = 0, selReg = 0;
    for (int i = 0; i < g_serviceCount; ++i) {
        if (g_services[i].hCheck && SendMessageW(g_services[i].hCheck, BM_GETCHECK, 0, 0) == BST_CHECKED)
            ++selSvc;
    }
    for (int i = 0; i < g_regTweakCount; ++i) {
        if (!g_regTweaks[i].isBloatTab && g_regTweaks[i].hCheck &&
            SendMessageW(g_regTweaks[i].hCheck, BM_GETCHECK, 0, 0) == BST_CHECKED)
            ++selReg;
    }

    if (selSvc == 0 && selReg == 0) {
        MessageBoxW(g_hWnd, L"Select at least one service or registry tweak first.",
                    L"Services & Tweaks", MB_ICONINFORMATION);
        return;
    }

    if (dryRun) {
        AppendLog(L"=== Dry Run Preview: Services & Tweaks (No Changes Applied) ===");
        for (int i = 0; i < g_serviceCount; ++i) {
            if (g_services[i].hCheck && SendMessageW(g_services[i].hCheck, BM_GETCHECK, 0, 0) == BST_CHECKED) {
                AppendLog(L"  [PREVIEW SVC] " + std::wstring(g_services[i].serviceName) +
                          L": " + StartTypeToLabel(g_services[i].currentStartType) + L" -> Manual");
            }
        }
        for (int i = 0; i < g_regTweakCount; ++i) {
            if (!g_regTweaks[i].isBloatTab && g_regTweaks[i].hCheck &&
                SendMessageW(g_regTweaks[i].hCheck, BM_GETCHECK, 0, 0) == BST_CHECKED) {
                for (int j = 0; j < g_regTweaks[i].opCount; ++j) {
                    const RegOp& op = g_regTweaks[i].ops[j];
                    std::wstring val = (op.type == REG_DWORD) ? FmtUInt(op.dwordVal) : std::wstring(op.strVal);
                    AppendLog(L"  [PREVIEW REG] " + RootToString(op.root) +
                              (op.root == HKEY_LOCAL_MACHINE && g_sysInfo.is64BitOS ? L"[64]" : L"") +
                              L"\\" + op.subKey + L" -> " + op.valueName + L" = " + val);
                }
            }
        }
        AppendLog(L"=== Uncheck 'Dry Run / Preview Mode' to apply these changes live. ===");
        return;
    }

    int confirm = MessageBoxW(
        g_hWnd,
        L"Apply the selected native service and registry optimizations?\n\n"
        L"Original states will be saved to backup.ini (first-write-wins) so you can revert with 1-Click Restore All.",
        L"Confirm Apply Optimizations",
        MB_YESNO | MB_ICONQUESTION);
    if (confirm != IDYES) return;

    std::vector<BackupService> bkSvcs;
    std::vector<BackupReg> bkRegs;
    LoadBackupIni(bkSvcs, bkRegs);

    AppendLog(L"=== Applying Services & Tweaks (Native Advapi32) ===");
    int okCount = 0, errCount = 0;

    SC_HANDLE hSCM = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (selSvc > 0 && !hSCM) {
        AppendLog(L"[ERR] OpenSCManagerW failed (" + FormatWin32Error(GetLastError()) + L").");
        errCount += selSvc;
    } else if (hSCM) {
        for (int i = 0; i < g_serviceCount; ++i) {
            if (g_services[i].hCheck && SendMessageW(g_services[i].hCheck, BM_GETCHECK, 0, 0) == BST_CHECKED) {
                std::wstring msg;
                if (SetServiceToManualNative(hSCM, g_services[i].serviceName, bkSvcs, msg)) {
                    AppendLog(L"[OK] " + msg);
                    ++okCount;
                } else {
                    AppendLog(L"[ERR] " + msg);
                    ++errCount;
                }
            }
        }
        CloseServiceHandle(hSCM);
    }

    for (int i = 0; i < g_regTweakCount; ++i) {
        if (!g_regTweaks[i].isBloatTab && g_regTweaks[i].hCheck &&
            SendMessageW(g_regTweaks[i].hCheck, BM_GETCHECK, 0, 0) == BST_CHECKED) {
            for (int j = 0; j < g_regTweaks[i].opCount; ++j) {
                std::wstring msg;
                if (ApplyRegOpNative(g_regTweaks[i].ops[j], bkRegs, msg)) {
                    AppendLog(L"[OK] " + msg);
                    ++okCount;
                } else {
                    AppendLog(L"[ERR] " + msg);
                    ++errCount;
                }
            }
        }
    }

    if (SaveBackupIni(bkSvcs, bkRegs)) {
        AppendLog(L"[Backup] Saved original state to backup.ini.");
    } else {
        AppendLog(L"[Backup][ERR] Could not write backup.ini!");
    }

    AppendLog(L"=== Done: " + FmtInt(okCount) + L" applied, " + FmtInt(errCount) + L" errors. ===");
    RefreshServiceStatuses();
    UpdateBackupStatusUI();
}

static void ApplyBloatPolicies(void) {
    if (!g_sysInfo.isWin10Or11) return;
    bool dryRun = (SendMessageW(g_hChkDryBloat, BM_GETCHECK, 0, 0) == BST_CHECKED);

    int sel = 0;
    for (int i = 0; i < g_regTweakCount; ++i) {
        if (g_regTweaks[i].isBloatTab && g_regTweaks[i].hCheck &&
            SendMessageW(g_regTweaks[i].hCheck, BM_GETCHECK, 0, 0) == BST_CHECKED)
            ++sel;
    }
    if (sel == 0) {
        MessageBoxW(g_hWnd, L"Select at least one Copilot / Widgets / OS policy tweak first.",
                    L"OS Bloat Policies", MB_ICONINFORMATION);
        return;
    }

    if (dryRun) {
        AppendLog(L"=== Dry Run Preview: OS Bloat Policies (No Changes Applied) ===");
        for (int i = 0; i < g_regTweakCount; ++i) {
            if (g_regTweaks[i].isBloatTab && g_regTweaks[i].hCheck &&
                SendMessageW(g_regTweaks[i].hCheck, BM_GETCHECK, 0, 0) == BST_CHECKED) {
                for (int j = 0; j < g_regTweaks[i].opCount; ++j) {
                    const RegOp& op = g_regTweaks[i].ops[j];
                    AppendLog(L"  [PREVIEW POLICY] " + RootToString(op.root) +
                              (op.root == HKEY_LOCAL_MACHINE && g_sysInfo.is64BitOS ? L"[64]" : L"") +
                              L"\\" + op.subKey + L" -> " + op.valueName + L" = " + FmtUInt(op.dwordVal));
                }
            }
        }
        AppendLog(L"=== Uncheck 'Dry Run / Preview Mode' to apply these policies live. ===");
        return;
    }

    int confirm = MessageBoxW(
        g_hWnd,
        L"Apply the selected Windows 10/11 policy tweaks?\n\n"
        L"Original values will be saved to backup.ini for 1-Click Restore All.\n"
        L"Note: Some taskbar changes (Copilot/Widgets) take effect after signing out or restarting Explorer.",
        L"Confirm OS Bloat Policies",
        MB_YESNO | MB_ICONQUESTION);
    if (confirm != IDYES) return;

    std::vector<BackupService> bkSvcs;
    std::vector<BackupReg> bkRegs;
    LoadBackupIni(bkSvcs, bkRegs);

    AppendLog(L"=== Applying OS Bloat Policies (Native Advapi32) ===");
    int okCount = 0, errCount = 0;
    for (int i = 0; i < g_regTweakCount; ++i) {
        if (g_regTweaks[i].isBloatTab && g_regTweaks[i].hCheck &&
            SendMessageW(g_regTweaks[i].hCheck, BM_GETCHECK, 0, 0) == BST_CHECKED) {
            for (int j = 0; j < g_regTweaks[i].opCount; ++j) {
                std::wstring msg;
                if (ApplyRegOpNative(g_regTweaks[i].ops[j], bkRegs, msg)) {
                    AppendLog(L"[OK] " + msg);
                    ++okCount;
                } else {
                    AppendLog(L"[ERR] " + msg);
                    ++errCount;
                }
            }
        }
    }

    SaveBackupIni(bkSvcs, bkRegs);
    AppendLog(L"=== OS Policies Done: " + FmtInt(okCount) + L" applied, " + FmtInt(errCount) + L" errors. ===");
    UpdateBackupStatusUI();
}

// Background thread for optional Appx removal (Win10/11 only)
struct AppxJob {
    std::vector<std::wstring> patterns;
};

static DWORD WINAPI AppxRemovalThread(LPVOID lpParam) {
    AppxJob* job = (AppxJob*)lpParam;
    int removedCalls = 0, failedCalls = 0;
    std::wstring summary = L"=== UWP / Appx Removal Finished ===\r\n";

    for (size_t i = 0; i < job->patterns.size(); ++i) {
        const std::wstring& pat = job->patterns[i];
        std::wstring cmd = L"powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command "
                           L"\"Get-AppxPackage -Name '" + pat + L"' | Remove-AppxPackage -ErrorAction SilentlyContinue\"";

        STARTUPINFOW si;
        PROCESS_INFORMATION pi;
        ZeroMemory(&si, sizeof(si));
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        ZeroMemory(&pi, sizeof(pi));

        std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
        cmdBuf.push_back(L'\0');

        if (CreateProcessW(NULL, &cmdBuf[0], NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
            WaitForSingleObject(pi.hProcess, 60000);
            DWORD exitCode = 1;
            GetExitCodeProcess(pi.hProcess, &exitCode);
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
            if (exitCode == 0) {
                summary += L"  [OK] Processed: " + pat + L"\r\n";
                ++removedCalls;
            } else {
                summary += L"  [SKIP/WARN] " + pat + L" (exit " + FmtUInt(exitCode) + L")\r\n";
                ++failedCalls;
            }
        } else {
            summary += L"  [ERR] Could not launch removal for " + pat + L"\r\n";
            ++failedCalls;
        }
    }

    summary += L"Completed: " + FmtInt(removedCalls) + L" OK, " + FmtInt(failedCalls) + L" warnings/errors.";
    delete job;

    std::wstring* pMsg = new std::wstring(summary);
    PostMessageW(g_hWnd, WM_APP_APPX_DONE, 0, (LPARAM)pMsg);
    return 0;
}

static void ApplyAppxRemoval(void) {
    if (!g_sysInfo.isWin10Or11) return;
    if (g_busyBackground) {
        MessageBoxW(g_hWnd, L"A background operation is already running. Please wait.", L"Busy", MB_ICONINFORMATION);
        return;
    }

    bool dryRun = (SendMessageW(g_hChkDryBloat, BM_GETCHECK, 0, 0) == BST_CHECKED);
    std::vector<std::wstring> selected;
    for (int i = 0; i < g_appxCount; ++i) {
        if (g_appxItems[i].hCheck && SendMessageW(g_appxItems[i].hCheck, BM_GETCHECK, 0, 0) == BST_CHECKED) {
            selected.push_back(g_appxItems[i].packagePattern);
        }
    }
    if (selected.empty()) {
        MessageBoxW(g_hWnd, L"Select at least one UWP / Appx app to remove.", L"Appx Removal", MB_ICONINFORMATION);
        return;
    }

    if (dryRun) {
        AppendLog(L"=== Dry Run Preview: UWP / Appx Removal (No Apps Removed) ===");
        for (size_t i = 0; i < selected.size(); ++i) {
            AppendLog(L"  [PREVIEW APPX] Would remove package: " + selected[i]);
        }
        AppendLog(L"=== Uncheck 'Dry Run / Preview Mode' to remove selected apps. ===");
        return;
    }

    int confirm = MessageBoxW(
        g_hWnd,
        L"Remove the selected preinstalled UWP / Appx apps for the current user?\n\n"
        L"Note: App removals are NOT undone by backup.ini, but removed apps can be reinstalled from Microsoft Store.\n"
        L"This step invokes Windows' built-in Remove-AppxPackage cmdlet in the background.",
        L"Confirm UWP / Appx Removal",
        MB_YESNO | MB_ICONWARNING);
    if (confirm != IDYES) return;

    g_busyBackground = true;
    EnableWindow(g_hBtnApplyAppx, FALSE);
    AppendLog(L"[Appx] Removing " + FmtUInt((ULONGLONG)selected.size()) + L" selected package(s) in background...");

    AppxJob* job = new AppxJob();
    job->patterns = selected;
    HANDLE hThread = CreateThread(NULL, 0, AppxRemovalThread, job, 0, NULL);
    if (hThread) {
        CloseHandle(hThread);
    } else {
        delete job;
        g_busyBackground = false;
        EnableWindow(g_hBtnApplyAppx, TRUE);
        AppendLog(L"[Appx][ERR] Failed to start background thread.");
    }
}

// ---------------------------------------------------------------------------
// System Restore Point (Dynamic srclient.dll on Background Thread)
// ---------------------------------------------------------------------------
static DWORD WINAPI RestorePointThread(LPVOID) {
    std::wstring result;
    HMODULE hSr = LoadLibraryW(L"srclient.dll");
    if (!hSr) {
        result = L"[Restore Point][ERR] srclient.dll is not available on this Windows edition.";
    } else {
        PFN_SRSetRestorePointW pSR = (PFN_SRSetRestorePointW)GetProcAddress(hSr, "SRSetRestorePointW");
        if (!pSR) {
            result = L"[Restore Point][ERR] SRSetRestorePointW entry point not found.";
        } else {
            MY_RESTOREPOINTINFOW rpi;
            MY_STATEMGRSTATUS sms;
            ZeroMemory(&rpi, sizeof(rpi));
            ZeroMemory(&sms, sizeof(sms));
            rpi.dwEventType = 100;      // BEGIN_SYSTEM_CHANGE
            rpi.dwRestorePtType = 12;   // MODIFY_SETTINGS
            rpi.llSequenceNumber = 0;
            wcsncpy(rpi.szDescription, L"WinRamOptimizer Pre-Tweak Restore Point", 255);

            BOOL ok = pSR(&rpi, &sms);
            if (ok && sms.nStatus == ERROR_SUCCESS) {
                // End the restore point cleanly
                rpi.dwEventType = 101; // END_SYSTEM_CHANGE
                rpi.llSequenceNumber = sms.llSequenceNumber;
                pSR(&rpi, &sms);
                result = L"[Restore Point][OK] Created Windows System Restore Point (#" +
                         FmtUInt((ULONGLONG)sms.llSequenceNumber) + L").";
            } else if (sms.nStatus == 1058) { // ERROR_SERVICE_DISABLED
                result = L"[Restore Point][WARN] System Restore is disabled on this PC (Error 1058). Enable System Protection in Control Panel -> System.";
            } else if (sms.nStatus == 1359) {
                result = L"[Restore Point][ERR] System Restore internal error (1359).";
            } else {
                result = L"[Restore Point][WARN] Could not create restore point (" +
                         FormatWin32Error(sms.nStatus ? sms.nStatus : GetLastError()) +
                         L"). Note: Windows may throttle creation to once per 24 hours.";
            }
        }
        FreeLibrary(hSr);
    }

    std::wstring* pMsg = new std::wstring(result);
    PostMessageW(g_hWnd, WM_APP_RESTORE_PT, 0, (LPARAM)pMsg);
    return 0;
}

static void StartRestorePointCreation(void) {
    if (g_busyBackground) {
        MessageBoxW(g_hWnd, L"A background operation is already running. Please wait.", L"Busy", MB_ICONINFORMATION);
        return;
    }
    g_busyBackground = true;
    EnableWindow(g_hBtnRestorePt, FALSE);
    AppendLog(L"[Restore Point] Creating Windows System Restore Point (this may take 10-30 seconds)...");
    HANDLE hThread = CreateThread(NULL, 0, RestorePointThread, NULL, 0, NULL);
    if (hThread) {
        CloseHandle(hThread);
    } else {
        g_busyBackground = false;
        EnableWindow(g_hBtnRestorePt, TRUE);
        AppendLog(L"[Restore Point][ERR] Failed to start worker thread.");
    }
}

// ---------------------------------------------------------------------------
// Dynamic 16x16 System Tray RAM Meter Icon (Zero external .ico files)
// ---------------------------------------------------------------------------
static HICON CreateRamMeterIcon(DWORD usedPercent) {
    const int W = 16, H = 16;
    BITMAPV5HEADER bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = W;
    bi.bV5Height = -H; // top-down
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask   = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask  = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    HDC hdc = GetDC(NULL);
    DWORD* bits = NULL;
    HBITMAP hColor = CreateDIBSection(hdc, (BITMAPINFO*)&bi, DIB_RGB_COLORS, (void**)&bits, NULL, 0);
    ReleaseDC(NULL, hdc);
    if (!hColor || !bits) return LoadIconW(NULL, IDI_APPLICATION);

    // Choose color based on RAM load
    DWORD fillColor = 0xFF22B14C; // Green (< 70%)
    if (usedPercent >= 85)      fillColor = 0xFFE53935; // Red
    else if (usedPercent >= 70) fillColor = 0xFFF5A623; // Amber

    DWORD bgColor     = 0xFF1F2937; // Dark slate
    DWORD borderColor = 0xFF94A3B8; // Muted steel border

    int filledRows = (int)((usedPercent * 12 + 50) / 100);
    if (filledRows < 1 && usedPercent > 0) filledRows = 1;
    if (filledRows > 12) filledRows = 12;

    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            bool isBorder = (x == 1 || x == W - 2 || y == 1 || y == H - 2) &&
                            (x >= 1 && x <= W - 2 && y >= 1 && y <= H - 2);
            bool isOuter = (x == 0 || x == W - 1 || y == 0 || y == H - 1);
            if (isOuter) {
                bits[y * W + x] = 0x00000000; // Transparent
            } else if (isBorder) {
                bits[y * W + x] = borderColor;
            } else {
                // Inside (y from 2..13 -> 12 rows)
                int rowFromBottom = (H - 3) - y;
                if (rowFromBottom < filledRows) {
                    bits[y * W + x] = fillColor;
                } else {
                    bits[y * W + x] = bgColor;
                }
            }
        }
    }

    HBITMAP hMask = CreateBitmap(W, H, 1, 1, NULL);
    ICONINFO ii;
    ZeroMemory(&ii, sizeof(ii));
    ii.fIcon = TRUE;
    ii.hbmColor = hColor;
    ii.hbmMask = hMask;
    HICON hIcon = CreateIconIndirect(&ii);

    DeleteObject(hMask);
    DeleteObject(hColor);
    return hIcon ? hIcon : LoadIconW(NULL, IDI_APPLICATION);
}

static void EnsureTrayIcon(bool add) {
    NOTIFYICONDATAW nid;
    ZeroMemory(&nid, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_hWnd;
    nid.uID = 1;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_TRAYICON;

    HICON newIcon = CreateRamMeterIcon(g_sysInfo.memoryLoad);
    nid.hIcon = newIcon;

    double freeGB = (double)g_sysInfo.availPhysBytes / (1024.0 * 1024.0 * 1024.0);
    int freePct = 100 - (int)g_sysInfo.memoryLoad;
    if (freePct < 0) freePct = 0;

    std::wstring tip = L"WinRamOptimizer - Free: " + FmtDouble1(freeGB) + L" GB (" +
                       FmtInt(freePct) + L"%) | Used: " + FmtUInt(g_sysInfo.memoryLoad) + L"%";
    wcsncpy(nid.szTip, tip.c_str(), 127);

    if (add || !g_trayVisible) {
        if (Shell_NotifyIconW(NIM_ADD, &nid)) {
            g_trayVisible = true;
        }
    } else {
        Shell_NotifyIconW(NIM_MODIFY, &nid);
    }

    if (g_hTrayIcon) DestroyIcon(g_hTrayIcon);
    g_hTrayIcon = newIcon;
}

static void RemoveTrayIcon(void) {
    if (!g_trayVisible) return;
    NOTIFYICONDATAW nid;
    ZeroMemory(&nid, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_hWnd;
    nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    g_trayVisible = false;
}

static void UpdateTrayIconAndTip(void) {
    if (g_trayVisible) {
        EnsureTrayIcon(false);
    }
}

static void HideToTray(void) {
    EnsureTrayIcon(true);
    ShowWindow(g_hWnd, SW_HIDE);
}

static void RestoreFromTray(void) {
    ShowWindow(g_hWnd, SW_RESTORE);
    SetForegroundWindow(g_hWnd);
}

// ---------------------------------------------------------------------------
// UI Helpers
// ---------------------------------------------------------------------------
static void AppendLog(const std::wstring& msg) {
    if (!g_hLog) return;
    EnterCriticalSection(&g_cs);
    std::wstring line = L"[" + GetShortTime() + L"] " + msg + L"\r\n";
    int len = GetWindowTextLengthW(g_hLog);
    if (len > 48000) {
        SetWindowTextW(g_hLog, L"");
        len = 0;
    }
    SendMessageW(g_hLog, EM_SETSEL, (WPARAM)len, (LPARAM)len);
    SendMessageW(g_hLog, EM_REPLACESEL, FALSE, (LPARAM)line.c_str());
    SendMessageW(g_hLog, EM_SCROLLCARET, 0, 0);
    LeaveCriticalSection(&g_cs);
}

static void UpdateMemoryUI(void) {
    double totalGB = (double)g_sysInfo.totalPhysBytes / (1024.0 * 1024.0 * 1024.0);
    double freeGB  = (double)g_sysInfo.availPhysBytes / (1024.0 * 1024.0 * 1024.0);
    double usedGB  = totalGB - freeGB;
    if (usedGB < 0.0) usedGB = 0.0;
    int freePct = 100 - (int)g_sysInfo.memoryLoad;
    if (freePct < 0) freePct = 0;

    if (g_hLblRamSummary) {
        std::wstring s = L"Used: " + FmtDouble2(usedGB) + L" GB  |  Free: " +
                         FmtDouble2(freeGB) + L" GB (" + FmtInt(freePct) + L"%)  |  Total: " +
                         FmtDouble2(totalGB) + L" GB";
        SetWindowTextW(g_hLblRamSummary, s.c_str());
    }
    if (g_hLblRamPercent) {
        std::wstring p = FmtUInt(g_sysInfo.memoryLoad) + L"% Used";
        SetWindowTextW(g_hLblRamPercent, p.c_str());
    }
    if (g_hPrgRam) {
        SendMessageW(g_hPrgRam, PBM_SETPOS, (WPARAM)g_sysInfo.memoryLoad, 0);
        WPARAM state = PBST_NORMAL;
        if (g_sysInfo.memoryLoad >= 85)      state = PBST_ERROR;
        else if (g_sysInfo.memoryLoad >= 70) state = PBST_PAUSED;
        SendMessageW(g_hPrgRam, PBM_SETSTATE, state, 0);
    }
}

static void UpdateBackupStatusUI(void) {
    if (!g_hLblBackup) return;
    if (FileExists(g_backupPath)) {
        SetWindowTextW(g_hLblBackup, L"Active (backup.ini ready for 1-Click Restore All)");
    } else if (FileExists(g_backupRestoredPath)) {
        SetWindowTextW(g_hLblBackup, L"Restored (previous backup saved as backup.restored.ini)");
    } else {
        SetWindowTextW(g_hLblBackup, L"None yet (created automatically on first Apply)");
    }
}

static void UpdateApplyButtonLabels(void) {
    if (g_hChkDryST && g_hBtnApplyST) {
        bool dry = (SendMessageW(g_hChkDryST, BM_GETCHECK, 0, 0) == BST_CHECKED);
        SetWindowTextW(g_hBtnApplyST, dry ? L"Preview Changes" : L"Apply Selected");
    }
    if (g_hChkDryBloat && g_hBtnApplyBloat && g_hBtnApplyAppx) {
        bool dry = (SendMessageW(g_hChkDryBloat, BM_GETCHECK, 0, 0) == BST_CHECKED);
        SetWindowTextW(g_hBtnApplyBloat, dry ? L"Preview Policies" : L"Apply Policies");
        SetWindowTextW(g_hBtnApplyAppx, dry ? L"Preview Appx" : L"Remove Selected Appx");
    }
}

static LRESULT CALLBACK TabPageProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_COMMAND:
            return SendMessageW(g_hWnd, WM_COMMAND, wParam, lParam);
        case WM_CTLCOLORSTATIC: {
            HDC hdc = (HDC)wParam;
            SetBkMode(hdc, OPAQUE);
            SetBkColor(hdc, GetSysColor(COLOR_WINDOW));
            SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
            return (LRESULT)g_hTabBgBrush;
        }
        case WM_CTLCOLORBTN: {
            HDC hdc = (HDC)wParam;
            SetBkColor(hdc, GetSysColor(COLOR_WINDOW));
            SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
            return (LRESULT)g_hTabBgBrush;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void SwitchTab(int tabIdx) {
    g_currentTab = tabIdx;
    for (int t = 0; t < 4; ++t) {
        if (g_hTabPages[t]) {
            ShowWindow(g_hTabPages[t], (t == tabIdx) ? SW_SHOW : SW_HIDE);
        }
    }
}

static HWND AddCtrl(int tabIdx, DWORD exStyle, const wchar_t* cls, const wchar_t* text,
                    DWORD style, int x, int y, int w, int h, int id, HFONT font) {
    HWND parent = (tabIdx >= 0 && tabIdx < 4 && g_hTabPages[tabIdx]) ? g_hTabPages[tabIdx] : g_hWnd;
    HWND hw = CreateWindowExW(exStyle, cls, text, style | WS_CHILD | WS_VISIBLE,
                              S(x), S(y), S(w), S(h),
                              parent, (HMENU)(INT_PTR)id, g_hInst, NULL);
    SendMessageW(hw, WM_SETFONT, (WPARAM)(font ? font : g_hFont), TRUE);
    return hw;
}

static void CreateUI(HWND hwnd) {
    g_hWnd = hwnd;

    // Fonts (Segoe UI works natively on Windows 7 through Windows 11)
    int basePt = -MulDiv(9, (int)(96 * g_dpiScale), 72);
    int boldPt = -MulDiv(9, (int)(96 * g_dpiScale), 72);
    int metPt  = -MulDiv(12, (int)(96 * g_dpiScale), 72);
    int monoPt = -MulDiv(8, (int)(96 * g_dpiScale), 72);

    g_hFont       = CreateFontW(basePt, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g_hFontBold   = CreateFontW(boldPt, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g_hFontMetric = CreateFontW(metPt, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g_hFontMono   = CreateFontW(monoPt, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH, L"Consolas");
    g_hTabBgBrush = GetSysColorBrush(COLOR_WINDOW);

    // Tab control filling main window
    g_hTab = CreateWindowExW(0, WC_TABCONTROLW, L"",
                             WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                             S(8), S(8), S(724), S(504),
                             hwnd, (HMENU)(INT_PTR)IDC_TAB_MAIN, g_hInst, NULL);
    SendMessageW(g_hTab, WM_SETFONT, (WPARAM)g_hFont, TRUE);

    TCITEMW tie;
    ZeroMemory(&tie, sizeof(tie));
    tie.mask = TCIF_TEXT;
    const wchar_t* tabNames[4] = {
        L"Dashboard",
        L"Services & Tweaks",
        L"OS Bloat Removal",
        L"Tray & Auto-Trim"
    };
    for (int i = 0; i < 4; ++i) {
        tie.pszText = (LPWSTR)tabNames[i];
        SendMessageW(g_hTab, TCM_INSERTITEMW, (WPARAM)i, (LPARAM)&tie);
    }

    // Register clean white container page class (prevents groupbox/label clipping artifacts)
    WNDCLASSEXW pc;
    ZeroMemory(&pc, sizeof(pc));
    pc.cbSize = sizeof(pc);
    pc.lpfnWndProc = TabPageProc;
    pc.hInstance = g_hInst;
    pc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    pc.hbrBackground = g_hTabBgBrush;
    pc.lpszClassName = L"WinRamOptTabPageClass";
    RegisterClassExW(&pc);

    RECT rcPage = { S(8), S(8), S(8 + 724), S(8 + 504) };
    TabCtrl_AdjustRect(g_hTab, FALSE, &rcPage);
    int pageW = rcPage.right - rcPage.left;
    int pageH = rcPage.bottom - rcPage.top;

    for (int i = 0; i < 4; ++i) {
        g_hTabPages[i] = CreateWindowExW(
            WS_EX_CONTROLPARENT,
            L"WinRamOptTabPageClass", L"",
            WS_CHILD | WS_CLIPCHILDREN | (i == 0 ? WS_VISIBLE : 0),
            rcPage.left, rcPage.top, pageW, pageH,
            hwnd, NULL, g_hInst, NULL);
    }

    // Coordinates relative to each TabPage container
    const int L = 12;
    const int T = 10;
    const int W = (int)(pageW / g_dpiScale) - 24;

    // =======================================================================
    // TAB 0: DASHBOARD
    // =======================================================================
    AddCtrl(0, 0, L"BUTTON", L"System Information", BS_GROUPBOX, L, T, W, 108, -1, g_hFontBold);
    AddCtrl(0, 0, L"STATIC", L"Windows Version:", 0, L + 14, T + 22, 120, 18, -1, g_hFontBold);
    g_hLblOS = AddCtrl(0, 0, L"STATIC", L"", SS_ENDELLIPSIS, L + 138, T + 22, W - 152, 18, IDC_LBL_OS, g_hFont);

    AddCtrl(0, 0, L"STATIC", L"OS Architecture:", 0, L + 14, T + 43, 120, 18, -1, g_hFontBold);
    g_hLblArch = AddCtrl(0, 0, L"STATIC", L"", SS_ENDELLIPSIS, L + 138, T + 43, W - 152, 18, IDC_LBL_ARCH, g_hFont);

    AddCtrl(0, 0, L"STATIC", L"Adaptive RAM Tier:", 0, L + 14, T + 64, 120, 18, -1, g_hFontBold);
    g_hLblTier = AddCtrl(0, 0, L"STATIC", L"", 0, L + 138, T + 64, W - 152, 18, IDC_LBL_TIER, g_hFontBold);

    AddCtrl(0, 0, L"STATIC", L"Backup State:", 0, L + 14, T + 84, 120, 18, -1, g_hFontBold);
    g_hLblBackup = AddCtrl(0, 0, L"STATIC", L"", SS_ENDELLIPSIS, L + 138, T + 84, W - 152, 18, IDC_LBL_BACKUP_STATUS, g_hFont);

    // Live Memory Group
    AddCtrl(0, 0, L"BUTTON", L"Live Memory Status", BS_GROUPBOX, L, T + 116, W, 82, -1, g_hFontBold);
    g_hLblRamPercent = AddCtrl(0, 0, L"STATIC", L"0% Used", 0, L + 14, T + 136, 130, 22, IDC_LBL_RAM_PERCENT, g_hFontMetric);
    g_hLblRamSummary = AddCtrl(0, 0, L"STATIC", L"", SS_RIGHT, L + 150, T + 140, W - 166, 18, IDC_LBL_RAM_SUMMARY, g_hFont);
    g_hPrgRam = AddCtrl(0, 0, PROGRESS_CLASSW, L"", PBS_SMOOTH, L + 14, T + 165, W - 28, 20, IDC_PRG_RAM, g_hFont);
    SendMessageW(g_hPrgRam, PBM_SETRANGE, 0, MAKELPARAM(0, 100));

    // Action Buttons
    AddCtrl(0, 0, L"BUTTON", L"Trim RAM Now", BS_PUSHBUTTON | BS_DEFPUSHBUTTON | WS_TABSTOP, L, T + 208, 152, 32, IDC_BTN_TRIM_NOW, g_hFontBold);
    AddCtrl(0, 0, L"BUTTON", L"Dry Run Scan", BS_PUSHBUTTON | WS_TABSTOP, L + 162, T + 208, 140, 32, IDC_BTN_DRY_SCAN, g_hFont);
    g_hBtnRestorePt = AddCtrl(0, 0, L"BUTTON", L"Create Restore Point", BS_PUSHBUTTON | WS_TABSTOP, L + 312, T + 208, 168, 32, IDC_BTN_RESTORE_PT, g_hFont);
    AddCtrl(0, 0, L"BUTTON", L"1-Click Restore All", BS_PUSHBUTTON | WS_TABSTOP, L + 490, T + 208, 134, 32, IDC_BTN_RESTORE_ALL_DASH, g_hFont);
    AddCtrl(0, 0, L"BUTTON", L"Clear", BS_PUSHBUTTON | WS_TABSTOP, L + 634, T + 208, W - 634, 32, IDC_BTN_CLEAR_LOG, g_hFont);

    // Activity Log
    AddCtrl(0, 0, L"STATIC", L"Activity Log (all scans, previews, trims, and restore results appear here):", 0, L, T + 248, W, 16, -1, g_hFontBold);
    g_hLog = AddCtrl(0, WS_EX_CLIENTEDGE, L"EDIT", L"",
                     ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL,
                     L, T + 266, W, 178, IDC_EDT_LOG, g_hFontMono);

    // =======================================================================
    // TAB 1: SERVICES & TWEAKS (Native Advapi32, No PowerShell)
    // =======================================================================
    AddCtrl(1, 0, L"STATIC",
            L"Native Advapi32 Engine (No PowerShell) — Uses KEY_WOW64_64KEY on 64-bit Windows. Services are switched to Manual (safe).",
            0, L, T + 2, W, 18, -1, g_hFontBold);

    // Left: Safe Services
    AddCtrl(1, 0, L"BUTTON", L"Non-Essential Services (Switch to Manual)", BS_GROUPBOX, L, T + 24, 378, 370, -1, g_hFontBold);
    for (int i = 0; i < g_serviceCount; ++i) {
        int rowY = T + 44 + i * 29;
        g_services[i].hCheck = AddCtrl(1, 0, L"BUTTON", g_services[i].displayName,
                                       BS_AUTOCHECKBOX | WS_TABSTOP, L + 12, rowY, 210, 22, IDC_SVC_BASE + i, g_hFont);
        g_services[i].hStatus = AddCtrl(1, 0, L"STATIC", L"[...]", SS_RIGHT,
                                        L + 224, rowY + 3, 142, 18, -1, g_hFont);
    }

    // Right: Safe Registry Tweaks
    AddCtrl(1, 0, L"BUTTON", L"Performance & Privacy Registry Tweaks", BS_GROUPBOX, L + 388, T + 24, W - 388, 370, -1, g_hFontBold);
    int regY = T + 46;
    for (int i = 0; i < g_regTweakCount; ++i) {
        if (g_regTweaks[i].isBloatTab) continue;
        g_regTweaks[i].hCheck = AddCtrl(1, 0, L"BUTTON", g_regTweaks[i].label,
                                        BS_AUTOCHECKBOX | BS_MULTILINE | WS_TABSTOP,
                                        L + 400, regY, W - 412, 38, IDC_REG_BASE + i, g_hFont);
        if (g_regTweaks[i].win10PlusOnly && !g_sysInfo.isWin10Or11) {
            EnableWindow(g_regTweaks[i].hCheck, FALSE);
        }
        regY += 44;
    }
    AddCtrl(1, 0, L"STATIC",
            L"Tip: First-write-wins backup saves original service and registry states to backup.ini before any change is applied.",
            0, L + 400, T + 318, W - 412, 56, -1, g_hFont);

    // Bottom bar
    g_hChkDryST = AddCtrl(1, 0, L"BUTTON", L"Dry Run / Preview Mode", BS_AUTOCHECKBOX | WS_TABSTOP, L, T + 408, 175, 24, IDC_CHK_DRYRUN_ST, g_hFontBold);
    SendMessageW(g_hChkDryST, BM_SETCHECK, BST_CHECKED, 0);
    AddCtrl(1, 0, L"BUTTON", L"Select Recommended", BS_PUSHBUTTON | WS_TABSTOP, L + 186, T + 404, 152, 32, IDC_BTN_REC_ST, g_hFont);
    g_hBtnApplyST = AddCtrl(1, 0, L"BUTTON", L"Preview Changes", BS_PUSHBUTTON | WS_TABSTOP, L + 348, T + 404, 166, 32, IDC_BTN_APPLY_ST, g_hFontBold);
    AddCtrl(1, 0, L"BUTTON", L"1-Click Restore All", BS_PUSHBUTTON | WS_TABSTOP, L + 524, T + 404, W - 524, 32, IDC_BTN_RESTORE_ALL_ST, g_hFont);

    // =======================================================================
    // TAB 2: OS-SPECIFIC BLOAT REMOVAL (Windows 10 / 11 Only)
    // =======================================================================
    if (!g_sysInfo.isWin10Or11) {
        std::wstring disabledMsg =
            L"You are running " + g_sysInfo.osName + L".\r\n\r\n"
            L"Windows Copilot, Widgets / News & Interests, and UWP / Appx bloat removal controls are "
            L"automatically hidden and disabled on Windows 7, Windows 8, and Windows 8.1.\r\n\r\n"
            L"Use the 'Dashboard' and 'Services & Tweaks' tabs for safe native optimizations on this OS.";
        AddCtrl(2, 0, L"BUTTON", L"OS-Specific Bloat Removal (Windows 10 / 11 Only)", BS_GROUPBOX, L, T + 10, W, 160, -1, g_hFontBold);
        AddCtrl(2, 0, L"STATIC", disabledMsg.c_str(),
                0, L + 18, T + 38, W - 36, 114, IDC_LBL_BLOAT_DISABLED, g_hFont);
    } else {
        AddCtrl(2, 0, L"STATIC",
                L"Windows 10 / 11 Detected — Reversible native policies (Copilot, Widgets, Recall) + optional UWP/Appx bloat removal.",
                0, L, T + 2, W, 18, -1, g_hFontBold);

        // Native Policy Group
        AddCtrl(2, 0, L"BUTTON", L"Native Registry Policies (Reversible via backup.ini, No PowerShell)", BS_GROUPBOX, L, T + 24, W, 118, -1, g_hFontBold);
        int bIdx = 0;
        for (int i = 0; i < g_regTweakCount; ++i) {
            if (!g_regTweaks[i].isBloatTab) continue;
            int col = bIdx % 2;
            int row = bIdx / 2;
            int bx = L + 14 + col * 336;
            int by = T + 48 + row * 28;
            g_regTweaks[i].hCheck = AddCtrl(2, 0, L"BUTTON", g_regTweaks[i].label,
                                            BS_AUTOCHECKBOX | WS_TABSTOP, bx, by, 322, 22, IDC_BLOAT_REG_BASE + i, g_hFont);
            if (g_regTweaks[i].win11_24H2Only && !g_sysInfo.isWin11_24H2Plus) {
                EnableWindow(g_regTweaks[i].hCheck, FALSE);
            }
            ++bIdx;
        }

        // UWP / Appx Group
        AddCtrl(2, 0, L"BUTTON", L"Optional Preinstalled UWP / Appx Bloat Removal (Uses Remove-AppxPackage; not in backup.ini)", BS_GROUPBOX, L, T + 150, W, 242, -1, g_hFontBold);
        for (int i = 0; i < g_appxCount; ++i) {
            int col = i % 2;
            int row = i / 2;
            int ax = L + 14 + col * 336;
            int ay = T + 174 + row * 26;
            g_appxItems[i].hCheck = AddCtrl(2, 0, L"BUTTON", g_appxItems[i].displayName,
                                            BS_AUTOCHECKBOX | WS_TABSTOP, ax, ay, 322, 22, IDC_APPX_BASE + i, g_hFont);
        }
        AddCtrl(2, 0, L"STATIC",
                L"Note: Microsoft Store, Calculator, Photos, Terminal, Settings, and Windows Security are never targeted.",
                0, L + 14, T + 362, W - 28, 20, -1, g_hFont);

        // Action Bar
        g_hChkDryBloat = AddCtrl(2, 0, L"BUTTON", L"Dry Run / Preview Mode", BS_AUTOCHECKBOX | WS_TABSTOP, L, T + 408, 175, 24, IDC_CHK_DRYRUN_BLOAT, g_hFontBold);
        SendMessageW(g_hChkDryBloat, BM_SETCHECK, BST_CHECKED, 0);
        AddCtrl(2, 0, L"BUTTON", L"Select Recommended", BS_PUSHBUTTON | WS_TABSTOP, L + 184, T + 404, 146, 32, IDC_BTN_REC_BLOAT, g_hFont);
        g_hBtnApplyBloat = AddCtrl(2, 0, L"BUTTON", L"Preview Policies", BS_PUSHBUTTON | WS_TABSTOP, L + 340, T + 404, 160, 32, IDC_BTN_APPLY_BLOAT, g_hFontBold);
        g_hBtnApplyAppx  = AddCtrl(2, 0, L"BUTTON", L"Preview Appx", BS_PUSHBUTTON | WS_TABSTOP, L + 510, T + 404, W - 510, 32, IDC_BTN_APPLY_APPX, g_hFont);
    }

    // =======================================================================
    // TAB 3: SYSTEM TRAY & AUTO-TRIM
    // =======================================================================
    AddCtrl(3, 0, L"BUTTON", L"System Tray RAM Monitor", BS_GROUPBOX, L, T + 8, W, 172, -1, g_hFontBold);

    g_hChkMinTray = AddCtrl(3, 0, L"BUTTON", L"Minimize to System Tray when minimized (shows live color-coded RAM bar icon)",
                            BS_AUTOCHECKBOX, L + 16, T + 36, W - 32, 24, IDC_CHK_MIN_TO_TRAY, g_hFont);
    SendMessageW(g_hChkMinTray, BM_SETCHECK, g_settings.minimizeToTray ? BST_CHECKED : BST_UNCHECKED, 0);

    g_hChkAutoTrim = AddCtrl(3, 0, L"BUTTON", L"Automatically trim safe processes when FREE RAM drops below threshold",
                             BS_AUTOCHECKBOX, L + 16, T + 68, W - 32, 24, IDC_CHK_AUTO_TRIM, g_hFontBold);
    SendMessageW(g_hChkAutoTrim, BM_SETCHECK, g_settings.autoTrimEnabled ? BST_CHECKED : BST_UNCHECKED, 0);

    AddCtrl(3, 0, L"STATIC", L"Free RAM Threshold (%):", 0, L + 36, T + 105, 160, 20, -1, g_hFont);
    g_hEdtThreshold = AddCtrl(3, WS_EX_CLIENTEDGE, L"EDIT", FmtInt(g_settings.autoTrimThresholdPct).c_str(),
                              ES_NUMBER | ES_CENTER, L + 200, T + 102, 54, 24, IDC_EDT_THRESHOLD, g_hFont);
    g_hUdThreshold = AddCtrl(3, 0, UPDOWN_CLASSW, L"",
                             UDS_SETBUDDYINT | UDS_ALIGNRIGHT | UDS_ARROWKEYS | UDS_NOTHOUSANDS,
                             L + 254, T + 102, 18, 24, IDC_UD_THRESHOLD, g_hFont);
    SendMessageW(g_hUdThreshold, UDM_SETBUDDY, (WPARAM)g_hEdtThreshold, 0);
    SendMessageW(g_hUdThreshold, UDM_SETRANGE32, 5, 50);
    SendMessageW(g_hUdThreshold, UDM_SETPOS32, 0, (LPARAM)g_settings.autoTrimThresholdPct);

    AddCtrl(3, 0, L"STATIC", L"(Range: 5% - 50%  |  Polling interval: 2 seconds  |  Cooldown: 30 seconds)",
            0, L + 286, T + 105, 396, 20, -1, g_hFont);

    g_hLblTrayStatus = AddCtrl(3, 0, L"STATIC", L"Last auto-trim: Never", 0, L + 16, T + 142, W - 32, 22, IDC_LBL_TRAY_STATUS, g_hFont);

    AddCtrl(3, 0, L"BUTTON", L"Save Tray Settings", BS_PUSHBUTTON, L, T + 194, 160, 32, IDC_BTN_SAVE_TRAY, g_hFontBold);
    AddCtrl(3, 0, L"BUTTON", L"Minimize to Tray Now", BS_PUSHBUTTON, L + 172, T + 194, 174, 32, IDC_BTN_MIN_TRAY_NOW, g_hFont);

    AddCtrl(3, 0, L"BUTTON", L"Safety Information & Protected Processes", BS_GROUPBOX, L, T + 244, W, 166, -1, g_hFontBold);
    AddCtrl(3, 0, L"STATIC",
            L"How EmptyWorkingSet trimming works:\r\n"
            L"  • Moves inactive memory pages from safe user/background processes to Windows' standby/page pool.\r\n"
            L"  • Enforces a 30-second cooldown during Auto-Trim to avoid unnecessary disk/CPU thrashing.\r\n"
            L"  • Tray icon colors: Green (<70% used), Amber (70-84% used), Red (85%+ used).\r\n\r\n"
            L"Always skipped (never trimmed):\r\n"
            L"  System, Secure System, Registry, MemCompression, smss.exe, csrss.exe, wininit.exe,\r\n"
            L"  services.exe, lsass.exe, winlogon.exe, dwm.exe, audiodg.exe, fontdrvhost.exe, MsMpEng.exe.",
            0, L + 16, T + 270, W - 32, 128, -1, g_hFont);

    // Populate system fields and defaults
    SetWindowTextW(g_hLblOS, g_sysInfo.osName.c_str());
    SetWindowTextW(g_hLblArch, g_sysInfo.archName.c_str());
    SetWindowTextW(g_hLblTier, g_sysInfo.tierName.c_str());
    UpdateBackupStatusUI();
    UpdateMemoryUI();
    RefreshServiceStatuses();
    SelectRecommendedAll(false);
    UpdateApplyButtonLabels();
    SwitchTab(0);
}

static void SaveTraySettingsFromUI(void) {
    g_settings.minimizeToTray = (SendMessageW(g_hChkMinTray, BM_GETCHECK, 0, 0) == BST_CHECKED);
    g_settings.autoTrimEnabled = (SendMessageW(g_hChkAutoTrim, BM_GETCHECK, 0, 0) == BST_CHECKED);
    wchar_t buf[32];
    GetWindowTextW(g_hEdtThreshold, buf, 31);
    int pct = _wtoi(buf);
    if (pct < 5) pct = 5;
    if (pct > 50) pct = 50;
    g_settings.autoTrimThresholdPct = pct;
    SendMessageW(g_hUdThreshold, UDM_SETPOS32, 0, (LPARAM)pct);
    SetWindowTextW(g_hEdtThreshold, FmtInt(pct).c_str());

    if (SaveSettings()) {
        AppendLog(L"[Tray] Saved settings (MinToTray=" + FmtInt(g_settings.minimizeToTray ? 1 : 0) +
                  L", AutoTrim=" + FmtInt(g_settings.autoTrimEnabled ? 1 : 0) +
                  L", Threshold=" + FmtInt(pct) + L"% free).");
    } else {
        AppendLog(L"[Tray][ERR] Could not save settings.ini.");
    }
}

static void ShowTrayContextMenu(HWND hwnd) {
    POINT pt;
    GetCursorPos(&pt);
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;
    AppendMenuW(hMenu, MF_STRING, IDM_TRAY_OPEN, L"Open WinRamOptimizer");
    AppendMenuW(hMenu, MF_STRING, IDM_TRAY_TRIM, L"Trim RAM Now");
    AppendMenuW(hMenu, MF_STRING | (g_settings.autoTrimEnabled ? MF_CHECKED : 0),
                IDM_TRAY_AUTOTRIM, L"Auto-Trim Below Threshold");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_STRING, IDM_TRAY_EXIT, L"Exit");
    SetMenuDefaultItem(hMenu, IDM_TRAY_OPEN, FALSE);

    SetForegroundWindow(hwnd);
    TrackPopupMenu(hMenu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd, NULL);
    PostMessageW(hwnd, WM_NULL, 0, 0);
    DestroyMenu(hMenu);
}

// ---------------------------------------------------------------------------
// Window Procedure
// ---------------------------------------------------------------------------
static LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == g_wmTaskbarCreated && g_wmTaskbarCreated != 0) {
        if (g_trayVisible) {
            g_trayVisible = false;
            EnsureTrayIcon(true);
        }
        return 0;
    }

    switch (msg) {
        case WM_CREATE:
            CreateUI(hwnd);
            SetTimer(hwnd, TIMER_RAM_POLL, 2000, NULL);
            AppendLog(L"WinRamOptimizer initialized — " + g_sysInfo.osName + L" | " + g_sysInfo.tierName);
            AppendLog(L"Safety note: Dry Run / Preview Mode is ON by default. Click 'Dry Run Scan' to inspect safely.");
            return 0;

        case WM_TIMER:
            if (wParam == TIMER_RAM_POLL) {
                RefreshMemoryStatsOnly();
                UpdateMemoryUI();
                UpdateTrayIconAndTip();

                // Auto-trim when enabled and FREE RAM % drops below threshold (with 30s cooldown)
                if (g_settings.autoTrimEnabled) {
                    int freePct = 100 - (int)g_sysInfo.memoryLoad;
                    if (freePct < g_settings.autoTrimThresholdPct &&
                        (DWORD)(GetTickCount() - g_lastAutoTrimTick) >= 30000) {
                        TrimRamSafe(true);
                    }
                }
            }
            return 0;

        case WM_NOTIFY: {
            LPNMHDR pnm = (LPNMHDR)lParam;
            if (pnm && pnm->idFrom == IDC_TAB_MAIN && pnm->code == TCN_SELCHANGE) {
                int sel = (int)SendMessageW(g_hTab, TCM_GETCURSEL, 0, 0);
                if (sel >= 0 && sel < 4) {
                    SwitchTab(sel);
                    if (sel == 1) RefreshServiceStatuses();
                }
            }
            return 0;
        }

        case WM_CTLCOLORSTATIC: {
            HDC hdc = (HDC)wParam;
            HWND hCtrl = (HWND)lParam;
            if (hCtrl == g_hLog) {
                // Keep read-only log edit control with crisp system window colors
                SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
                SetBkColor(hdc, GetSysColor(COLOR_WINDOW));
                return (LRESULT)g_hTabBgBrush;
            }
            SetBkMode(hdc, OPAQUE);
            SetBkColor(hdc, GetSysColor(COLOR_WINDOW));
            SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
            return (LRESULT)g_hTabBgBrush;
        }

        case WM_CTLCOLORBTN: {
            HDC hdc = (HDC)wParam;
            SetBkColor(hdc, GetSysColor(COLOR_WINDOW));
            SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
            return (LRESULT)g_hTabBgBrush;
        }

        case WM_SIZE:
            if (wParam == SIZE_MINIMIZED && g_settings.minimizeToTray) {
                HideToTray();
                return 0;
            }
            break;

        case WM_TRAYICON:
            if (lParam == WM_LBUTTONDBLCLK) {
                RestoreFromTray();
            } else if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
                ShowTrayContextMenu(hwnd);
            }
            return 0;

        case WM_APP_RESTORE_PT: {
            std::wstring* pMsg = (std::wstring*)lParam;
            if (pMsg) {
                AppendLog(*pMsg);
                delete pMsg;
            }
            g_busyBackground = false;
            if (g_hBtnRestorePt) EnableWindow(g_hBtnRestorePt, TRUE);
            return 0;
        }

        case WM_APP_APPX_DONE: {
            std::wstring* pMsg = (std::wstring*)lParam;
            if (pMsg) {
                AppendLog(*pMsg);
                delete pMsg;
            }
            g_busyBackground = false;
            if (g_hBtnApplyAppx) EnableWindow(g_hBtnApplyAppx, TRUE);
            return 0;
        }

        case WM_COMMAND: {
            int id = LOWORD(wParam);
            switch (id) {
                case IDC_BTN_TRIM_NOW:
                case IDM_TRAY_TRIM:
                    TrimRamSafe(false);
                    break;

                case IDC_BTN_DRY_SCAN:
                    RunDryRunScan();
                    break;

                case IDC_BTN_RESTORE_PT:
                    StartRestorePointCreation();
                    break;

                case IDC_BTN_RESTORE_ALL_DASH:
                case IDC_BTN_RESTORE_ALL_ST:
                    RestoreAllFromBackup();
                    break;

                case IDC_BTN_CLEAR_LOG:
                    SetWindowTextW(g_hLog, L"");
                    break;

                case IDC_CHK_DRYRUN_ST:
                case IDC_CHK_DRYRUN_BLOAT:
                    UpdateApplyButtonLabels();
                    break;

                case IDC_BTN_REC_ST:
                    SelectRecommendedAll(true);
                    break;

                case IDC_BTN_APPLY_ST:
                    ApplyServicesAndTweaks();
                    break;

                case IDC_BTN_REC_BLOAT:
                    SelectRecommendedBloat();
                    break;

                case IDC_BTN_APPLY_BLOAT:
                    ApplyBloatPolicies();
                    break;

                case IDC_BTN_APPLY_APPX:
                    ApplyAppxRemoval();
                    break;

                case IDC_CHK_MIN_TO_TRAY:
                    g_settings.minimizeToTray = (SendMessageW(g_hChkMinTray, BM_GETCHECK, 0, 0) == BST_CHECKED);
                    break;

                case IDC_CHK_AUTO_TRIM:
                    g_settings.autoTrimEnabled = (SendMessageW(g_hChkAutoTrim, BM_GETCHECK, 0, 0) == BST_CHECKED);
                    break;

                case IDC_BTN_SAVE_TRAY:
                    SaveTraySettingsFromUI();
                    break;

                case IDC_BTN_MIN_TRAY_NOW:
                    SaveTraySettingsFromUI();
                    HideToTray();
                    break;

                case IDM_TRAY_OPEN:
                    RestoreFromTray();
                    break;

                case IDM_TRAY_AUTOTRIM:
                    g_settings.autoTrimEnabled = !g_settings.autoTrimEnabled;
                    if (g_hChkAutoTrim) {
                        SendMessageW(g_hChkAutoTrim, BM_SETCHECK,
                                     g_settings.autoTrimEnabled ? BST_CHECKED : BST_UNCHECKED, 0);
                    }
                    SaveSettings();
                    AppendLog(std::wstring(L"[Tray] Auto-Trim ") +
                              (g_settings.autoTrimEnabled ? L"ENABLED." : L"DISABLED."));
                    break;

                case IDM_TRAY_EXIT:
                    DestroyWindow(hwnd);
                    break;
            }
            return 0;
        }

        case WM_DESTROY:
            KillTimer(hwnd, TIMER_RAM_POLL);
            RemoveTrayIcon();
            if (g_hTrayIcon)   { DestroyIcon(g_hTrayIcon); g_hTrayIcon = NULL; }
            if (g_hFont)       { DeleteObject(g_hFont); g_hFont = NULL; }
            if (g_hFontBold)   { DeleteObject(g_hFontBold); g_hFontBold = NULL; }
            if (g_hFontMetric) { DeleteObject(g_hFontMetric); g_hFontMetric = NULL; }
            if (g_hFontMono)   { DeleteObject(g_hFontMono); g_hFontMono = NULL; }
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ---------------------------------------------------------------------------
// Entry Point (standard WinMain for MinGW-w64 -mwindows)
// ---------------------------------------------------------------------------
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow) {
    g_hInst = hInstance;

    // Single-instance check
    g_hMutex = CreateMutexW(NULL, TRUE, L"Local\\WinRamOptimizer_SingleInstance_Mutex");
    if (g_hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(L"WinRamOptimizerWndClass", NULL);
        if (existing) {
            ShowWindow(existing, SW_RESTORE);
            SetForegroundWindow(existing);
        }
        CloseHandle(g_hMutex);
        return 0;
    }

    InitializeCriticalSection(&g_cs);

    // DPI awareness (Vista/7+)
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (hUser32) {
        PFN_SetProcessDPIAware pDPI =
            (PFN_SetProcessDPIAware)GetProcAddress(hUser32, "SetProcessDPIAware");
        if (pDPI) pDPI();
    }
    HDC hdc = GetDC(NULL);
    if (hdc) {
        int dpiY = GetDeviceCaps(hdc, LOGPIXELSY);
        if (dpiY >= 96) g_dpiScale = (float)dpiY / 96.0f;
        ReleaseDC(NULL, hdc);
    }

    // Initialize Common Controls v6
    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_TAB_CLASSES | ICC_PROGRESS_CLASS | ICC_UPDOWN_CLASS | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    InitAppPaths();
    EnableDebugPrivilege();
    DetectSystemInfo();
    LoadSettings();
    g_wmTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hIcon = CreateRamMeterIcon(g_sysInfo.memoryLoad);
    wc.hIconSm = wc.hIcon;
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    wc.lpszClassName = L"WinRamOptimizerWndClass";

    if (!RegisterClassExW(&wc)) {
        MessageBoxW(NULL, L"Failed to register window class.", L"WinRamOptimizer", MB_ICONERROR);
        DeleteCriticalSection(&g_cs);
        if (g_hMutex) CloseHandle(g_hMutex);
        return 1;
    }

    // Calculate window size that fits cleanly even on 1024x600 netbooks (Win7 Starter)
    RECT rc = { 0, 0, S(740), S(520) };
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRectEx(&rc, style, FALSE, 0);
    int winW = rc.right - rc.left;
    int winH = rc.bottom - rc.top;
    int posX = (GetSystemMetrics(SM_CXSCREEN) - winW) / 2;
    int posY = (GetSystemMetrics(SM_CYSCREEN) - winH) / 2;
    if (posX < 0) posX = 0;
    if (posY < 0) posY = 0;

    std::wstring title = L"WinRamOptimizer — " + g_sysInfo.tierName;
    HWND hwnd = CreateWindowExW(
        0, L"WinRamOptimizerWndClass", title.c_str(),
        style, posX, posY, winW, winH,
        NULL, NULL, hInstance, NULL);

    if (!hwnd) {
        MessageBoxW(NULL, L"Failed to create main window.", L"WinRamOptimizer", MB_ICONERROR);
        if (wc.hIcon) DestroyIcon(wc.hIcon);
        DeleteCriticalSection(&g_cs);
        if (g_hMutex) CloseHandle(g_hMutex);
        return 1;
    }

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (wc.hIcon) DestroyIcon(wc.hIcon);
    DeleteCriticalSection(&g_cs);
    if (g_hMutex) CloseHandle(g_hMutex);
    return (int)msg.wParam;
}
