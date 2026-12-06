// Wireless Battery Pro - lightweight taskbar & tray battery monitor for wireless peripherals.
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <dbt.h>
#include <initguid.h>
#include <hidclass.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cwctype>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "analytics.h"
#include "devices.h"
#include "flyout.h"
#include "platform_compat.h"
#include "widget.h"

namespace {

constexpr UINT WM_TRAY = WM_APP + 1;
constexpr UINT WM_RESULTS = WM_APP + 2;
constexpr UINT WM_WIDGET_CLICK = WM_APP + 3;
constexpr UINT WM_FLYOUT_ACTION = WM_APP + 4;
constexpr UINT_PTR TIMER_DEBOUNCE = 1;
constexpr UINT_PTR TIMER_WIDGET = 2;
constexpr UINT_PTR TIMER_NOTIFY_HIDE = 3;
constexpr UINT PLACEHOLDER_ID = 1;
constexpr UINT ALERT_ICON_ID = 2;

enum MenuId : UINT {
    ID_REFRESH = 100,
    ID_AUTOSTART,
    ID_HIDE_LAST_KNOWN,
    ID_WIDGET_BACKGROUND,
    ID_WIDGET_BARS,
    ID_FULL_CHARGE_NOTIFY,
    ID_SHOW_USB_KBD,
    ID_OPEN_BT,
    ID_EXIT,
    ID_MODE_WIDGET,
    ID_MODE_TRAY,
    ID_THRESH_25,
    ID_THRESH_20,
    ID_THRESH_15,
    ID_THRESH_10,
    ID_POLL_15,
    ID_POLL_30,
    ID_POLL_60,
    ID_POLL_120,
    ID_POLL_300,
    ID_DEVICE_FIRST = 1000,
    ID_RENAME_FIRST = 2000
};

const wchar_t* kAppName = L"Wireless Battery Pro";
const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t* kRunValue = L"WirelessBattery";
const wchar_t* kSettingsKey = L"Software\\WirelessBattery";
const wchar_t* kNamesKey = L"Software\\WirelessBattery\\DeviceNames";

HINSTANCE g_inst;
HWND g_hwnd;
HANDLE g_refreshEvt, g_stopEvt, g_quitEvt, g_worker;
UINT g_taskbarCreatedMsg;
bool g_lightTaskbar;
bool g_wantWidget = true;
bool g_useWidget = false;
bool g_hideLastKnown = false;
bool g_widgetBackground = false;
bool g_widgetBars = true;
bool g_fullChargeNotify = true;
bool g_showUsbKeyboards = true;
int g_lowThreshold = 20;
std::atomic<DWORD> g_pollIntervalMs{ 60 * 1000 };
ULONGLONG g_lastPollTick = 0;

struct TrayEntry {
    UINT uid = 0;
    DeviceStatus st;
    int lastPct = -1;
    ULONGLONG lastSeen = 0;
    bool added = false;
    bool lowWarned = false;
    bool critWarned = false;
    bool sawChargingBelow100 = false;
    bool fullWarned = false;
    std::wstring iconSig;
    HICON icon = nullptr;
};
std::map<std::wstring, TrayEntry> g_entries;
bool g_placeholder = false;
HICON g_placeholderIcon = nullptr;
bool g_alertActive = false;
HICON g_alertIcon = nullptr;

// ---- helpers ----------------------------------------------------------------------------------

UINT StableId(const std::wstring& key) {
    UINT h = 2166136261u;
    for (wchar_t c : key) { h ^= c; h *= 16777619u; }
    return (h & 0x7FFFFFFF) | 0x100;
}

bool ReadLightTaskbar() {
    DWORD v = 0, sz = sizeof(v);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &sz) == ERROR_SUCCESS)
        return v != 0;
    return false;
}

void ApplyMenuTheme(bool light) {
    using SetPreferredAppModeFn = int(WINAPI*)(int);
    using FlushMenuThemesFn = void(WINAPI*)();
    static HMODULE ux = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    static auto setMode = ux ? (SetPreferredAppModeFn)GetProcAddress(ux, MAKEINTRESOURCEA(135)) : nullptr;
    static auto flush = ux ? (FlushMenuThemesFn)GetProcAddress(ux, MAKEINTRESOURCEA(136)) : nullptr;
    if (setMode) setMode(light ? 3 : 2);
    if (flush) flush();
}

std::wstring ExePath() {
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(nullptr, p, MAX_PATH);
    return p;
}

std::set<std::wstring> g_hidden;
std::map<std::wstring, std::wstring> g_customNames;

std::wstring TrimStr(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && iswspace(s[a])) a++;
    while (b > a && iswspace(s[b - 1])) b--;
    return s.substr(a, b - a);
}

void LoadCustomNames() {
    g_customNames.clear();
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kNamesKey, 0, KEY_READ, &k) != ERROR_SUCCESS) return;
    DWORD idx = 0;
    wchar_t nameBuf[256];
    wchar_t valBuf[512];
    for (;;) {
        DWORD nLen = ARRAYSIZE(nameBuf);
        DWORD vBytes = sizeof(valBuf);
        DWORD type = 0;
        LSTATUS st = RegEnumValueW(k, idx++, nameBuf, &nLen, nullptr, &type, (LPBYTE)valBuf, &vBytes);
        if (st == ERROR_NO_MORE_ITEMS) break;
        if (st == ERROR_SUCCESS && type == REG_SZ) {
            std::wstring v = TrimStr(valBuf);
            if (!v.empty()) g_customNames[nameBuf] = v;
        }
    }
    RegCloseKey(k);
}

void SaveCustomName(const std::wstring& key, const std::wstring& customName) {
    std::wstring trimmed = TrimStr(customName);
    if (trimmed.empty()) {
        g_customNames.erase(key);
        HKEY k = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kNamesKey, 0, KEY_SET_VALUE, &k) == ERROR_SUCCESS) {
            RegDeleteValueW(k, key.c_str());
            RegCloseKey(k);
        }
        return;
    }
    g_customNames[key] = trimmed;
    HKEY k = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kNamesKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) == ERROR_SUCCESS) {
        RegSetValueExW(k, key.c_str(), 0, REG_SZ, (const BYTE*)trimmed.c_str(),
                       (DWORD)((trimmed.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(k);
    }
}

std::wstring DisplayName(const DeviceStatus& s) {
    auto it = g_customNames.find(s.key);
    if (it != g_customNames.end() && !it->second.empty()) return it->second;
    return s.name;
}

bool ExtractVidPidFromKey(const std::wstring& key, std::wstring& outVidPid) {
    auto isHex4 = [](const std::wstring& s, size_t pos) {
        if (pos + 4 > s.size()) return false;
        for (size_t i = 0; i < 4; i++) {
            if (!iswxdigit(s[pos + i])) return false;
        }
        return true;
    };
    for (size_t i = 0; i + 9 <= key.size(); i++) {
        if (key[i + 4] == L':' && isHex4(key, i) && isHex4(key, i + 5)) {
            if ((i == 0 || !iswalnum(key[i - 1])) && (i + 9 == key.size() || !iswalnum(key[i + 9]))) {
                outVidPid = key.substr(i, 9);
                for (auto& ch : outVidPid) ch = (wchar_t)towupper(ch);
                return true;
            }
        }
    }
    return false;
}

void AppendIgnoredDevice(const std::wstring& vidPid) {
    wchar_t buf[1024] = {};
    DWORD sz = sizeof(buf);
    RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, L"IgnoreDevices", RRF_RT_REG_SZ, nullptr, buf, &sz);
    std::wstring cur = TrimStr(buf);
    std::wstring upCur = cur;
    for (auto& ch : upCur) ch = (wchar_t)towupper(ch);
    if (upCur.find(vidPid) != std::wstring::npos) return;
    if (!cur.empty()) cur += L", ";
    cur += vidPid;
    RegSetKeyValueW(HKEY_CURRENT_USER, kSettingsKey, L"IgnoreDevices", REG_SZ, cur.c_str(),
                    (DWORD)((cur.size() + 1) * sizeof(wchar_t)));
}

void CopyTextToClipboard(const std::wstring& text) {
    if (!OpenClipboard(g_hwnd)) return;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (mem) {
        void* p = GlobalLock(mem);
        if (p) {
            memcpy(p, text.c_str(), bytes);
            GlobalUnlock(mem);
            if (!SetClipboardData(CF_UNICODETEXT, mem)) GlobalFree(mem);
        } else {
            GlobalFree(mem);
        }
    }
    CloseClipboard();
}

void LoadHidden() {
    DWORD size = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, L"HiddenDevices", RRF_RT_REG_MULTI_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS || !size)
        return;
    std::vector<wchar_t> buf(size / sizeof(wchar_t) + 1, 0);
    if (RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, L"HiddenDevices", RRF_RT_REG_MULTI_SZ, nullptr, buf.data(), &size) != ERROR_SUCCESS)
        return;
    for (const wchar_t* p = buf.data(); *p; p += wcslen(p) + 1) g_hidden.insert(p);
}

void SaveHidden() {
    std::wstring multi;
    for (const auto& k : g_hidden) { multi += k; multi.push_back(L'\0'); }
    multi.push_back(L'\0');
    RegSetKeyValueW(HKEY_CURRENT_USER, kSettingsKey, L"HiddenDevices", REG_MULTI_SZ, multi.data(), (DWORD)(multi.size() * sizeof(wchar_t)));
}

bool IsHidden(const std::wstring& key) { return g_hidden.count(key) != 0; }

bool IsEntryHidden(const TrayEntry& e) {
    bool isAsleepOrStale = e.st.asleep || (e.st.percent < 0 && e.st.levelText.empty() && e.lastPct >= 0);
    return IsHidden(e.st.key) || (g_hideLastKnown && isAsleepOrStale);
}

bool HasNoLiveTelemetry(const TrayEntry& e) {
    return e.st.key.rfind(L"actions:", 0) == 0 && e.st.percent < 0 && e.lastPct < 0;
}

DWORD LoadDwordSetting(const wchar_t* name, DWORD defaultVal) {
    DWORD v = defaultVal, sz = sizeof(v);
    RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, name, RRF_RT_REG_DWORD, nullptr, &v, &sz);
    return v;
}

void SaveDwordSetting(const wchar_t* name, DWORD val) {
    RegSetKeyValueW(HKEY_CURRENT_USER, kSettingsKey, name, REG_DWORD, &val, sizeof(val));
}

bool LoadBoolSetting(const wchar_t* name, bool defaultVal) { return LoadDwordSetting(name, defaultVal ? 1 : 0) != 0; }
void SaveBoolSetting(const wchar_t* name, bool on) { SaveDwordSetting(name, on ? 1 : 0); }

int LoadLowThreshold() {
    DWORD v = LoadDwordSetting(L"LowBatteryThreshold", 20);
    if (v == 10 || v == 15 || v == 20 || v == 25) return (int)v;
    return 20;
}

DWORD LoadPollIntervalSec() {
    DWORD v = LoadDwordSetting(L"PollIntervalSec", 60);
    if (v == 15 || v == 30 || v == 60 || v == 120 || v == 300) return v;
    return 60;
}

bool AutostartEnabled() {
    wchar_t buf[MAX_PATH * 2];
    DWORD sz = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, RRF_RT_REG_SZ, nullptr, buf, &sz) != ERROR_SUCCESS) return false;
    return _wcsicmp(buf, (L"\"" + ExePath() + L"\"").c_str()) == 0;
}

void SetAutostart(bool on) {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS) return;
    if (on) {
        std::wstring v = L"\"" + ExePath() + L"\"";
        RegSetValueExW(k, kRunValue, 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(k, kRunValue);
    }
    RegCloseKey(k);
}

// ---- icon rendering ---------------------------------------------------------------------------

struct Rgb { BYTE r, g, b; };

HICON RenderIcon(const std::wstring& text, int barPct, Rgb textColor, Rgb barColor, bool dim) {
    HWND taskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    UINT dpi = taskbar ? GetDpiForWindow(taskbar) : 0;
    const int S = GetSystemMetricsForDpi(SM_CXSMICON, dpi ? dpi : GetDpiForSystem());
    const int barH = std::max(2, S / 8);
    const int textH = S - barH - 1;

    HDC dc = CreateCompatibleDC(nullptr);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    const int W = S * 3, H = S * 2;
    bi.bmiHeader.biWidth = W;
    bi.bmiHeader.biHeight = -H;
    void* sbits = nullptr;
    HBITMAP scratch = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &sbits, nullptr, 0);
    HGDIOBJ oldBmp = SelectObject(dc, scratch);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    auto* sp = static_cast<DWORD*>(sbits);

    int bx0 = 0, by0 = 0, bx1 = -1, by1 = -1;
    for (int fh = textH * 2; fh >= 6; fh--) {
        HFONT f = CreateFontW(-fh, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HGDIOBJ oldF = SelectObject(dc, f);
        SetTextCharacterExtra(dc, text.size() >= 3 ? -1 : 0);
        memset(sbits, 0, (size_t)W * H * 4);
        TextOutW(dc, 2, 0, text.c_str(), (int)text.size());
        GdiFlush();
        SelectObject(dc, oldF);
        DeleteObject(f);
        bx0 = W; by0 = H; bx1 = -1; by1 = -1;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++)
                if (sp[y * W + x] & 0xFF) { bx0 = std::min(bx0, x); bx1 = std::max(bx1, x); by0 = std::min(by0, y); by1 = std::max(by1, y); }
        if (bx1 < 0) break;
        if (bx1 - bx0 + 1 <= S && by1 - by0 + 1 <= textH) break;
    }

    bi.bmiHeader.biWidth = S;
    bi.bmiHeader.biHeight = -S;
    void* ibits = nullptr;
    HBITMAP color = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &ibits, nullptr, 0);
    auto* ip = static_cast<DWORD*>(ibits);
    memset(ip, 0, (size_t)S * S * 4);
    const int alphaScale = dim ? 140 : 255;
    auto put = [&](int x, int y, Rgb c, int a) {
        if (x < 0 || y < 0 || x >= S || y >= S || a <= 0) return;
        a = a * alphaScale / 255;
        ip[y * S + x] = ((DWORD)a << 24) | ((DWORD)c.r << 16) | ((DWORD)c.g << 8) | c.b;
    };
    if (bx1 >= 0) {
        int gw = bx1 - bx0 + 1, gh = by1 - by0 + 1;
        int ox = (S - gw) / 2, oy = (textH - gh) / 2;
        for (int y = 0; y < gh; y++)
            for (int x = 0; x < gw; x++)
                put(ox + x, oy + y, textColor, sp[(by0 + y) * W + (bx0 + x)] & 0xFF);
    }
    int fill = barPct < 0 ? 0 : std::max(barPct > 0 ? 1 : 0, (barPct * S + 50) / 100);
    for (int y = S - barH; y < S; y++)
        for (int x = 0; x < S; x++) {
            if (x < fill) put(x, y, barColor, 255);
            else put(x, y, g_lightTaskbar ? Rgb{ 0, 0, 0 } : Rgb{ 255, 255, 255 }, 70);
        }

    SelectObject(dc, oldBmp);
    DeleteObject(scratch);
    DeleteDC(dc);

    HBITMAP mask = CreateBitmap(S, S, 1, 1, nullptr);
    {
        HDC mdc = CreateCompatibleDC(nullptr);
        HGDIOBJ o = SelectObject(mdc, mask);
        PatBlt(mdc, 0, 0, S, S, BLACKNESS);
        SelectObject(mdc, o);
        DeleteDC(mdc);
    }
    ICONINFO ii{ TRUE, 0, 0, mask, color };
    HICON icon = CreateIconIndirect(&ii);
    DeleteObject(mask);
    DeleteObject(color);
    return icon;
}

Rgb Foreground() { return g_lightTaskbar ? Rgb{ 0, 0, 0 } : Rgb{ 255, 255, 255 }; }

HICON IconFor(int pct, const std::wstring& levelText, bool charging, bool dim) {
    Rgb fg = Foreground();
    Rgb bar = charging                ? Rgb{ 0, 170, 255 }
            : (pct >= 0 && pct <= g_lowThreshold) ? Rgb{ 232, 32, 48 }
            : (pct >= 0 && pct <= 30)             ? Rgb{ 255, 150, 0 }
                                                  : Rgb{ 30, 190, 90 };
    Rgb text = (!charging && pct >= 0 && pct <= g_lowThreshold) ? Rgb{ 240, 50, 60 } : fg;
    std::wstring t = (pct < 0 && !levelText.empty()) ? levelText : (pct < 0 ? (charging ? L"+" : L"?") : std::to_wstring(pct));
    int barPct = pct >= 0 ? pct : (charging ? 100 : -1);
    return RenderIcon(t, barPct, text, bar, dim);
}

// ---- tray & notifications ---------------------------------------------------------------------

void CopyTip(wchar_t* dst, size_t cap, const std::wstring& s) {
    wcsncpy(dst, s.c_str(), cap - 1);
    dst[cap - 1] = 0;
}

int EffectivePercent(const TrayEntry& e) {
    if (e.st.percent >= 0) return e.st.percent;
    if (e.st.charging) return -1;  // don't display stale pre-charge % while on external power
    return e.lastPct;
}

std::wstring StatusText(const TrayEntry& e) {
    const auto& s = e.st;
    if (!s.connected) return L"выкл / не подключено";
    std::wstring t;
    if (!s.levelText.empty() && s.percent >= 0) t = s.levelText;
    else if (s.percent >= 0) t = std::to_wstring(s.percent) + L"%";
    else if (!s.levelText.empty()) t = s.levelText;
    else if (s.charging) t = L"зарядка";
    else if (e.lastPct >= 0) t = std::to_wstring(e.lastPct) + L"% (последн.)";
    else t = L"неизвестно";
    if (!s.detail.empty()) t += L" (" + s.detail + L")";
    if (s.charging && t != L"зарядка") t += L", зарядка";
    if (s.asleep) t += L", спит";
    return t;
}

void TrayCall(DWORD msg, UINT uid, HICON icon, const std::wstring& tip, const wchar_t* infoTitle = nullptr,
              const std::wstring& info = L"", DWORD infoFlags = NIIF_WARNING) {
    NOTIFYICONDATAW nid{ sizeof(nid) };
    nid.hWnd = g_hwnd;
    nid.uID = uid;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    nid.uCallbackMessage = WM_TRAY;
    nid.hIcon = icon;
    CopyTip(nid.szTip, ARRAYSIZE(nid.szTip), tip);
    if (infoTitle) {
        nid.uFlags |= NIF_INFO;
        CopyTip(nid.szInfoTitle, ARRAYSIZE(nid.szInfoTitle), infoTitle);
        CopyTip(nid.szInfo, ARRAYSIZE(nid.szInfo), info);
        nid.dwInfoFlags = infoFlags;
    }
    Shell_NotifyIconW(msg, &nid);
    if (msg == NIM_ADD) {
        nid.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &nid);
    }
}

void TrayDelete(UINT uid) {
    NOTIFYICONDATAW nid{ sizeof(nid) };
    nid.hWnd = g_hwnd;
    nid.uID = uid;
    Shell_NotifyIconW(NIM_DELETE, &nid);
}

void HideAlertIcon() {
    KillTimer(g_hwnd, TIMER_NOTIFY_HIDE);
    if (g_alertActive) {
        TrayDelete(ALERT_ICON_ID);
        g_alertActive = false;
    }
}

void ShowTransientNotification(const wchar_t* title, const std::wstring& msg, int pct, bool isFullCharge,
                               DWORD infoFlags) {
    if (g_alertIcon) {
        DestroyIcon(g_alertIcon);
        g_alertIcon = nullptr;
    }
    if (isFullCharge) {
        g_alertIcon = RenderIcon(L"100", 100, Rgb{ 58, 206, 118 }, Rgb{ 30, 190, 90 }, false);
    } else {
        g_alertIcon = RenderIcon(L"!", pct, Rgb{ 240, 50, 60 }, Rgb{ 232, 32, 48 }, false);
    }
    TrayCall(g_alertActive ? NIM_MODIFY : NIM_ADD, ALERT_ICON_ID, g_alertIcon, kAppName, title, msg, infoFlags);
    g_alertActive = true;
    SetTimer(g_hwnd, TIMER_NOTIFY_HIDE, 10000, nullptr);
}

void EvaluateBatteryAlerts(TrayEntry& e, int shown, std::wstring& outTitle, std::wstring& outInfo,
                           DWORD& outInfoFlags, bool& outIsFullCharge) {
    const auto& s = e.st;
    const std::wstring name = DisplayName(s);
    if (s.charging || shown > g_lowThreshold + 8) e.lowWarned = false;
    if (s.charging || shown > 18) e.critWarned = false;
    if (!s.charging) {
        e.sawChargingBelow100 = false;
        e.fullWarned = false;
    } else if (s.percent >= 0 && s.percent < 100) {
        e.sawChargingBelow100 = true;
        e.fullWarned = false;
    }

    if (!s.charging && s.percent >= 0) {
        if (s.percent <= 10 && g_lowThreshold > 10 && !e.critWarned) {
            e.critWarned = true;
            e.lowWarned = true;
            outInfoFlags = NIIF_WARNING;
            outIsFullCharge = false;
            outTitle = L"Критический разряд батареи";
            outInfo = name + L": осталось " + std::to_wstring(s.percent) + L"% — подключите зарядку!";
        } else if (s.percent <= g_lowThreshold && !e.lowWarned) {
            e.lowWarned = true;
            outInfoFlags = NIIF_WARNING;
            outIsFullCharge = false;
            outTitle = L"Низкий заряд батареи";
            outInfo = name + L": осталось " + std::to_wstring(s.percent) + L"%";
        }
    } else if (s.charging && s.percent == 100 && e.sawChargingBelow100 && !e.fullWarned && g_fullChargeNotify) {
        e.fullWarned = true;
        outInfoFlags = NIIF_INFO;
        outIsFullCharge = true;
        outTitle = L"Зарядка завершена";
        outInfo = name + L": 100% — можно отключить кабель";
    }
}

void UpdatePlaceholder() {
    if (g_useWidget) {
        if (g_placeholder) { TrayDelete(PLACEHOLDER_ID); g_placeholder = false; }
        return;
    }
    bool any = false;
    for (auto& [k, e] : g_entries) any |= e.added;
    if (!any && !g_placeholder) {
        if (!g_placeholderIcon) g_placeholderIcon = RenderIcon(L"-", -1, Foreground(), Foreground(), true);
        TrayCall(NIM_ADD, PLACEHOLDER_ID, g_placeholderIcon, L"Wireless Battery Pro\nНет активных устройств");
        g_placeholder = true;
    } else if (any && g_placeholder) {
        TrayDelete(PLACEHOLDER_ID);
        g_placeholder = false;
    }
}

void ApplyEntry(TrayEntry& e, bool allowNotify) {
    const auto& s = e.st;
    int shown = EffectivePercent(e);
    std::wstring infoTitle, info;
    DWORD infoFlags = NIIF_WARNING;
    bool isFullCharge = false;
    if (allowNotify && s.connected && !IsEntryHidden(e)) {
        EvaluateBatteryAlerts(e, shown, infoTitle, info, infoFlags, isFullCharge);
    }

    bool visible = s.connected && !g_useWidget && !IsEntryHidden(e) && !HasNoLiveTelemetry(e);
    if (!visible) {
        if (e.added) { TrayDelete(e.uid); e.added = false; }
        if (!infoTitle.empty() && g_useWidget) {
            ShowTransientNotification(infoTitle.c_str(), info, s.percent, isFullCharge, infoFlags);
        }
        return;
    }

    bool dim = !s.charging && s.percent < 0 && s.levelText.empty();
    std::wstring sig = std::to_wstring(shown) + L"|" + s.levelText + (s.charging ? L"c" : L"") +
                       (dim ? L"d" : L"") + (g_lightTaskbar ? L"l" : L"k") + L"|" + std::to_wstring(g_lowThreshold);
    if (sig != e.iconSig || !e.icon) {
        if (e.icon) DestroyIcon(e.icon);
        e.icon = IconFor(s.percent >= 0 ? s.percent : (s.levelText.empty() ? shown : -1), s.levelText, s.charging, dim);
        e.iconSig = sig;
    }
    BatteryStats stats = analytics::Compute(s.key, shown, s.charging);
    std::wstring tip = DisplayName(s) + L"\n" + StatusText(e);
    if (!stats.summaryText.empty()) tip += L"\n" + stats.summaryText;

    TrayCall(e.added ? NIM_MODIFY : NIM_ADD, e.uid, e.icon, tip,
             infoTitle.empty() ? nullptr : infoTitle.c_str(), info, infoFlags);
    e.added = true;
}

int KindOrder(DeviceKind k) {
    switch (k) {
        case DeviceKind::Headset:  return 0;
        case DeviceKind::Mouse:    return 1;
        case DeviceKind::Keyboard: return 2;
        case DeviceKind::Gamepad:  return 3;
        case DeviceKind::Phone:    return 4;
        default:                   return 5;
    }
}

std::vector<const TrayEntry*> SortedVisibleEntries() {
    std::vector<const TrayEntry*> list;
    for (auto& [k, e] : g_entries)
        if (e.st.connected && !IsEntryHidden(e)) list.push_back(&e);
    std::sort(list.begin(), list.end(), [](const TrayEntry* a, const TrayEntry* b) {
        int ka = KindOrder(a->st.kind), kb = KindOrder(b->st.kind);
        return ka != kb ? ka < kb : DisplayName(a->st) < DisplayName(b->st);
    });
    return list;
}

std::vector<FlyoutCard> BuildFlyoutCards() {
    std::vector<FlyoutCard> cards;
    for (const TrayEntry* e : SortedVisibleEntries()) {
        FlyoutCard c;
        c.key = e->st.key;
        c.name = DisplayName(e->st);
        c.via = e->st.via;
        c.kind = e->st.kind;
        c.percent = EffectivePercent(*e);
        c.levelText = e->st.levelText;
        c.detail = e->st.detail;
        c.charging = e->st.charging;
        c.asleep = e->st.asleep;
        c.low = !c.charging && c.percent >= 0 && c.percent <= g_lowThreshold;
        c.millivolts = e->st.millivolts;
        c.showBluetoothHint = (e->st.key.rfind(L"keychron:kbd:", 0) == 0 && e->st.via == L"USB-C кабель") ||
                              (e->st.key.rfind(L"actions:", 0) == 0 && c.percent < 0);
        BatteryStats stats = analytics::Compute(e->st.key, c.percent, c.charging);
        c.analyticsText = stats.summaryText;
        c.history = std::move(stats.history);
        cards.push_back(std::move(c));
    }
    return cards;
}

void UpdateWidget() {
    if (!g_useWidget) return;
    auto list = SortedVisibleEntries();
    std::vector<WidgetItem> items;
    std::wstring tip;
    for (auto* e : list) {
        if (HasNoLiveTelemetry(*e)) continue;
        WidgetItem it;
        it.kind = e->st.kind;
        it.percent = EffectivePercent(*e);
        if (!e->st.asleep && !e->st.levelText.empty()) it.text = e->st.levelText;
        it.charging = e->st.charging;
        it.dim = e->st.asleep || (!e->st.charging && e->st.percent < 0 && e->st.levelText.empty());
        it.low = !it.charging && it.percent >= 0 && it.percent <= g_lowThreshold;
        it.bluetooth = e->st.via == L"Bluetooth" || e->st.via == L"Bluetooth + USB-C";
        items.push_back(it);

        BatteryStats stats = analytics::Compute(e->st.key, it.percent, it.charging);
        if (!tip.empty()) tip += L"\n";
        tip += DisplayName(e->st) + L": " + StatusText(*e);
        if (!stats.summaryText.empty() && e->st.percent >= 0) tip += L" — " + stats.summaryText;
    }
    if (tip.empty()) tip = L"Wireless Battery Pro: нет активных устройств";
    widget::SetItems(items, tip);
}

void RefreshAllUi() {
    for (auto& [k, e] : g_entries) ApplyEntry(e, false);
    UpdatePlaceholder();
    UpdateWidget();
    flyout::Update(BuildFlyoutCards(), g_lightTaskbar, g_lowThreshold, g_lastPollTick);
}

void OnResults(std::vector<DeviceStatus>& results) {
    g_lastPollTick = GetTickCount64();
    std::map<std::wstring, bool> seen;
    for (auto& s : results) {
        auto& e = g_entries[s.key];
        if (!e.uid) e.uid = StableId(s.key);

        // Preserve grace period even when a receiver answers "not connected" while the mouse sleeps.
        if (!s.connected && s.graceSec > 0 && e.lastPct >= 0 &&
            GetTickCount64() - e.lastSeen < (ULONGLONG)s.graceSec * 1000) {
            e.st = s;
            e.st.connected = true;
            e.st.asleep = true;
            e.st.percent = -1;
            seen[s.key] = true;
            ApplyEntry(e, false);
            continue;
        }

        e.st = s;
        if (s.percent >= 0) {
            e.lastPct = s.percent;
            if (!s.asleep) analytics::Record(s.key, s.percent, s.charging);
        }
        e.lastSeen = GetTickCount64();
        seen[s.key] = true;
        ApplyEntry(e, true);
    }
    for (auto it = g_entries.begin(); it != g_entries.end();) {
        auto& e = it->second;
        bool inGrace = !seen.count(it->first) && e.st.graceSec > 0 && e.st.connected &&
                       GetTickCount64() - e.lastSeen < (ULONGLONG)e.st.graceSec * 1000;
        if (inGrace) {
            e.st.percent = -1;
            e.st.asleep = true;
            ApplyEntry(e, false);
        }
        if (!seen.count(it->first) && !inGrace) {
            if (it->second.added) TrayDelete(it->second.uid);
            if (it->second.icon) DestroyIcon(it->second.icon);
            it = g_entries.erase(it);
        } else {
            ++it;
        }
    }
    UpdatePlaceholder();
    UpdateWidget();
    flyout::Update(BuildFlyoutCards(), g_lightTaskbar, g_lowThreshold, g_lastPollTick);
}

void Reconcile() {
    bool alive = g_wantWidget && widget::Alive();
    if (g_wantWidget && !alive) alive = widget::Create(g_inst, g_hwnd, WM_WIDGET_CLICK, g_lightTaskbar);
    if (!g_wantWidget) widget::Destroy();
    bool changed = alive != g_useWidget;
    g_useWidget = alive;
    if (changed) {
        for (auto& [k, e] : g_entries) ApplyEntry(e, false);
        UpdatePlaceholder();
        UpdateWidget();
    } else if (g_useWidget) {
        widget::Reposition();
    }
}

void SetMode(bool useWidget) {
    g_wantWidget = useWidget;
    SaveBoolSetting(L"TaskbarWidget", useWidget);
    Reconcile();
}

void SetWidgetBackground(bool on) {
    g_widgetBackground = on;
    SaveBoolSetting(L"WidgetBackground", on);
    widget::SetBackground(on);
}

void SetWidgetBars(bool on) {
    g_widgetBars = on;
    SaveBoolSetting(L"WidgetBars", on);
    widget::SetShowBars(on);
}

void SetFullChargeNotify(bool on) {
    g_fullChargeNotify = on;
    SaveBoolSetting(L"FullChargeNotify", on);
}

void SetPollIntervalSec(DWORD sec) {
    g_pollIntervalMs.store(sec * 1000, std::memory_order_relaxed);
    SaveDwordSetting(L"PollIntervalSec", sec);
    SetEvent(g_refreshEvt);
}

void SetHideLastKnown(bool on) {
    g_hideLastKnown = on;
    SaveBoolSetting(L"HideLastKnownDevices", on);
    RefreshAllUi();
}

void SetShowUsbKeyboards(bool on) {
    g_showUsbKeyboards = on;
    SaveBoolSetting(L"ShowUsbKeyboards", on);
    SetEvent(g_refreshEvt);
}

void SetLowThreshold(int val) {
    g_lowThreshold = val;
    SaveDwordSetting(L"LowBatteryThreshold", (DWORD)val);
    for (auto& [k, e] : g_entries) {
        e.iconSig.clear();
        e.lowWarned = false;
    }
    RefreshAllUi();
}

void ReAddAll() {
    g_placeholder = false;
    g_alertActive = false;
    for (auto& [k, e] : g_entries) { e.added = false; ApplyEntry(e, false); }
    UpdatePlaceholder();
}

void RedrawAll() {
    if (g_placeholderIcon) {
        DestroyIcon(g_placeholderIcon);
        g_placeholderIcon = nullptr;
        if (g_placeholder) { TrayDelete(PLACEHOLDER_ID); g_placeholder = false; }
    }
    for (auto& [k, e] : g_entries) { e.iconSig.clear(); ApplyEntry(e, false); }
    UpdatePlaceholder();
}

void ToggleFlyoutAtCursor() {
    POINT pt{};
    GetCursorPos(&pt);
    flyout::Toggle(pt, BuildFlyoutCards(), g_lightTaskbar, g_lowThreshold, g_lastPollTick);
}

// ---- rename dialog & per-card menu ------------------------------------------------------------

struct RenameDlgState {
    bool done = false;
    bool accepted = false;
    bool reset = false;
    HWND edit = nullptr;
    HBRUSH bgBrush = nullptr;
    HBRUSH editBrush = nullptr;
    bool light = false;
    std::wstring result;
};

LRESULT CALLBACK RenameDlgProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<RenameDlgState*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    switch (msg) {
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSTATIC:
            if (st && !st->light) {
                SetTextColor((HDC)wp, RGB(240, 242, 246));
                SetBkColor((HDC)wp, RGB(30, 32, 38));
                return (LRESULT)st->bgBrush;
            }
            break;
        case WM_CTLCOLOREDIT:
            if (st && !st->light) {
                SetTextColor((HDC)wp, RGB(244, 245, 248));
                SetBkColor((HDC)wp, RGB(44, 47, 56));
                return (LRESULT)st->editBrush;
            }
            break;
        case WM_COMMAND: {
            WORD id = LOWORD(wp);
            if (!st) break;
            if (id == IDOK) {
                wchar_t buf[256] = {};
                GetWindowTextW(st->edit, buf, ARRAYSIZE(buf));
                st->result = TrimStr(buf);
                st->accepted = true;
                st->done = true;
                return 0;
            }
            if (id == IDRETRY) {
                st->result.clear();
                st->reset = true;
                st->accepted = true;
                st->done = true;
                return 0;
            }
            if (id == IDCANCEL) {
                st->done = true;
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            if (st) st->done = true;
            return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

bool ShowRenameDialog(HWND owner, const std::wstring& autoName, const std::wstring& currentName, std::wstring& outName) {
    static bool reg = false;
    const wchar_t* kCls = L"WirelessBatteryRenameDlg";
    if (!reg) {
        WNDCLASSEXW wc{ sizeof(wc) };
        wc.lpfnWndProc = RenameDlgProc;
        wc.hInstance = g_inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.lpszClassName = kCls;
        reg = RegisterClassExW(&wc) != 0;
    }

    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(mon, &mi);
    UINT dpi = GetDpiForSystem();
    auto px = [&](int v) { return MulDiv(v, (int)(dpi ? dpi : 96), 96); };

    int W = px(380), H = px(158);
    int X = (mi.rcWork.left + mi.rcWork.right - W) / 2;
    int Y = (mi.rcWork.top + mi.rcWork.bottom - H) / 2;

    RenameDlgState st;
    st.light = g_lightTaskbar;
    st.bgBrush = CreateSolidBrush(st.light ? RGB(244, 245, 248) : RGB(30, 32, 38));
    st.editBrush = CreateSolidBrush(st.light ? RGB(255, 255, 255) : RGB(44, 47, 56));

    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_TOPMOST, kCls, L"Переименовать устройство",
                               WS_POPUP | WS_CAPTION | WS_SYSMENU, X, Y, W, H, owner, nullptr, g_inst, nullptr);
    if (!dlg) {
        DeleteObject(st.bgBrush);
        DeleteObject(st.editBrush);
        return false;
    }
    SetWindowLongPtrW(dlg, GWLP_USERDATA, (LONG_PTR)&st);
    DWORD dark = st.light ? 0 : 1;
    DWORD corner = 2;
    DwmSetWindowAttribute(dlg, 20, &dark, sizeof(dark));
    DwmSetWindowAttribute(dlg, 33, &corner, sizeof(corner));

    HFONT font = CreateFontW(-px(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    RECT cli{};
    GetClientRect(dlg, &cli);
    int cw = cli.right - cli.left;
    int pad = px(14);

    std::wstring lblText = L"Имя по умолчанию: " + autoName;
    HWND lbl = CreateWindowExW(0, L"STATIC", lblText.c_str(), WS_CHILD | WS_VISIBLE | SS_LEFT | SS_PATHELLIPSIS,
                               pad, px(12), cw - pad * 2, px(18), dlg, nullptr, g_inst, nullptr);
    st.edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", currentName.c_str(),
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                              pad, px(36), cw - pad * 2, px(26), dlg, (HMENU)1001, g_inst, nullptr);
    int btnW = px(92), btnH = px(28), btnY = px(76);
    HWND bOk = CreateWindowExW(0, L"BUTTON", L"Сохранить", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                               cw - pad - btnW * 2 - px(8), btnY, btnW, btnH, dlg, (HMENU)IDOK, g_inst, nullptr);
    HWND bReset = CreateWindowExW(0, L"BUTTON", L"Сбросить", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                  pad, btnY, btnW, btnH, dlg, (HMENU)IDRETRY, g_inst, nullptr);
    HWND bCancel = CreateWindowExW(0, L"BUTTON", L"Отмена", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                   cw - pad - btnW, btnY, btnW, btnH, dlg, (HMENU)IDCANCEL, g_inst, nullptr);

    for (HWND c : { lbl, st.edit, bOk, bReset, bCancel }) {
        SendMessageW(c, WM_SETFONT, (WPARAM)font, TRUE);
    }

    ShowWindow(dlg, SW_SHOW);
    SetForegroundWindow(dlg);
    SetFocus(st.edit);
    SendMessageW(st.edit, EM_SETSEL, 0, -1);

    MSG m;
    while (!st.done && GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (IsDialogMessageW(dlg, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }

    DestroyWindow(dlg);
    DeleteObject(font);
    DeleteObject(st.bgBrush);
    DeleteObject(st.editBrush);

    if (!st.accepted) return false;
    outName = st.reset ? L"" : st.result;
    return true;
}

void RenameDeviceInteractive(const std::wstring& key) {
    auto it = g_entries.find(key);
    if (it == g_entries.end()) return;
    std::wstring outName;
    if (ShowRenameDialog(g_hwnd, it->second.st.name, DisplayName(it->second.st), outName)) {
        SaveCustomName(key, outName);
        RefreshAllUi();
    }
}

void ShowCardMenu(size_t cardIndex) {
    auto vis = SortedVisibleEntries();
    if (cardIndex >= vis.size()) return;
    const TrayEntry* e = vis[cardIndex];
    const std::wstring key = e->st.key;
    const std::wstring name = DisplayName(e->st);

    ApplyMenuTheme(g_lightTaskbar);
    HMENU m = CreatePopupMenu();
    enum { MC_RENAME = 1, MC_HIDE = 2, MC_COPY = 3, MC_IGNORE = 4 };
    std::wstring renameLabel = L"Переименовать «" + name + L"»...";
    AppendMenuW(m, MF_STRING, MC_RENAME, renameLabel.c_str());
    AppendMenuW(m, MF_STRING, MC_HIDE, L"Скрыть устройство");
    AppendMenuW(m, MF_STRING, MC_COPY, L"Копировать телеметрию");
    std::wstring vidPid;
    if (ExtractVidPidFromKey(key, vidPid)) {
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        std::wstring ignLabel = L"Игнорировать устройство (" + vidPid + L")";
        AppendMenuW(m, MF_STRING, MC_IGNORE, ignLabel.c_str());
    }

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(g_hwnd);
    UINT cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, pt.x, pt.y, 0, g_hwnd, nullptr);
    PostMessageW(g_hwnd, WM_NULL, 0, 0);
    DestroyMenu(m);

    if (cmd == MC_RENAME) {
        RenameDeviceInteractive(key);
    } else if (cmd == MC_HIDE) {
        g_hidden.insert(key);
        SaveHidden();
        RefreshAllUi();
    } else if (cmd == MC_COPY) {
        int pct = EffectivePercent(*e);
        BatteryStats stats = analytics::Compute(key, pct, e->st.charging);
        std::wstring clip = name + L" | " + StatusText(*e);
        if (e->st.millivolts > 0) clip += L" | " + std::to_wstring(e->st.millivolts) + L" mV";
        clip += L" | " + e->st.via;
        if (!stats.summaryText.empty()) clip += L" | " + stats.summaryText;
        clip += L" | " + key;
        CopyTextToClipboard(clip);
    } else if (cmd == MC_IGNORE && !vidPid.empty()) {
        std::wstring q = L"Добавить устройство " + vidPid + L" в список игнорируемых?\nОно больше не будет опрашиваться.";
        if (MessageBoxW(g_hwnd, q.c_str(), kAppName, MB_YESNO | MB_ICONQUESTION) == IDYES) {
            AppendIgnoredDevice(vidPid);
            SetEvent(g_refreshEvt);
        }
    }
}

void ShowMenu() {
    flyout::Hide();
    ApplyMenuTheme(g_lightTaskbar);
    HMENU m = CreatePopupMenu();
    std::vector<std::wstring> keys;
    if (g_entries.empty()) AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"Нет устройств с данными о батарее");
    else AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"Нажмите на устройство, чтобы скрыть или показать");
    for (auto& [k, e] : g_entries) {
        std::wstring line = DisplayName(e.st) + L":  " + StatusText(e) + L"   [" + e.st.via + L"]";
        AppendMenuW(m, MF_STRING | (IsHidden(k) ? 0 : MF_CHECKED), ID_DEVICE_FIRST + (UINT)keys.size(), line.c_str());
        keys.push_back(k);
    }
    if (!keys.empty()) {
        HMENU renMenu = CreatePopupMenu();
        for (size_t i = 0; i < keys.size(); i++) {
            const auto& e = g_entries[keys[i]];
            std::wstring label = DisplayName(e.st);
            if (g_customNames.count(keys[i])) label += L"  (" + e.st.name + L")";
            AppendMenuW(renMenu, MF_STRING, ID_RENAME_FIRST + (UINT)i, label.c_str());
        }
        AppendMenuW(m, MF_POPUP, (UINT_PTR)renMenu, L"Переименовать устройство");
    }
    AppendMenuW(m, MF_STRING | (g_hideLastKnown ? MF_CHECKED : 0), ID_HIDE_LAST_KNOWN, L"Скрывать спящие устройства");
    AppendMenuW(m, MF_STRING | (g_showUsbKeyboards ? MF_CHECKED : 0), ID_SHOW_USB_KBD,
                L"Показывать устройства без телеметрии % (USB / 2.4G)");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (g_wantWidget ? MF_CHECKED : 0), ID_MODE_WIDGET, L"Показывать на панели задач (значок + %)");
    AppendMenuW(m, MF_STRING | (!g_wantWidget ? MF_CHECKED : 0), ID_MODE_TRAY, L"Показывать иконками в трее");
    CheckMenuRadioItem(m, ID_MODE_WIDGET, ID_MODE_TRAY, g_wantWidget ? ID_MODE_WIDGET : ID_MODE_TRAY, MF_BYCOMMAND);
    UINT barsFlags = MF_STRING | (g_widgetBars ? MF_CHECKED : 0) | (g_wantWidget ? 0 : MF_GRAYED);
    AppendMenuW(m, barsFlags, ID_WIDGET_BARS, L"Индикатор заряда под текстом");
    UINT bgFlags = MF_STRING | (g_widgetBackground ? MF_CHECKED : 0) | (g_wantWidget ? 0 : MF_GRAYED);
    AppendMenuW(m, bgFlags, ID_WIDGET_BACKGROUND, L"Фон под текстом (для прозрачной панели задач)");

    HMENU threshMenu = CreatePopupMenu();
    AppendMenuW(threshMenu, MF_STRING | (g_lowThreshold == 25 ? MF_CHECKED : 0), ID_THRESH_25, L"25%");
    AppendMenuW(threshMenu, MF_STRING | (g_lowThreshold == 20 ? MF_CHECKED : 0), ID_THRESH_20, L"20% (рекомендуется)");
    AppendMenuW(threshMenu, MF_STRING | (g_lowThreshold == 15 ? MF_CHECKED : 0), ID_THRESH_15, L"15%");
    AppendMenuW(threshMenu, MF_STRING | (g_lowThreshold == 10 ? MF_CHECKED : 0), ID_THRESH_10, L"10%");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)threshMenu, L"Порог уведомления о разряде");
    AppendMenuW(m, MF_STRING | (g_fullChargeNotify ? MF_CHECKED : 0), ID_FULL_CHARGE_NOTIFY,
                L"Уведомлять о полном заряде (100%)");

    DWORD pollSec = g_pollIntervalMs.load(std::memory_order_relaxed) / 1000;
    HMENU pollMenu = CreatePopupMenu();
    AppendMenuW(pollMenu, MF_STRING | (pollSec == 15 ? MF_CHECKED : 0), ID_POLL_15, L"15 сек");
    AppendMenuW(pollMenu, MF_STRING | (pollSec == 30 ? MF_CHECKED : 0), ID_POLL_30, L"30 сек");
    AppendMenuW(pollMenu, MF_STRING | (pollSec == 60 ? MF_CHECKED : 0), ID_POLL_60, L"60 сек (рекомендуется)");
    AppendMenuW(pollMenu, MF_STRING | (pollSec == 120 ? MF_CHECKED : 0), ID_POLL_120, L"2 мин");
    AppendMenuW(pollMenu, MF_STRING | (pollSec == 300 ? MF_CHECKED : 0), ID_POLL_300, L"5 мин");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)pollMenu, L"Интервал обновления");

    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_OPEN_BT, L"Параметры Bluetooth...");
    AppendMenuW(m, MF_STRING, ID_REFRESH, L"Обновить сейчас");
    AppendMenuW(m, MF_STRING | (AutostartEnabled() ? MF_CHECKED : 0), ID_AUTOSTART, L"Запускать вместе с Windows");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_EXIT, L"Выход");

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(g_hwnd);
    UINT cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, pt.x, pt.y, 0, g_hwnd, nullptr);
    PostMessageW(g_hwnd, WM_NULL, 0, 0);
    DestroyMenu(m);
    switch (cmd) {
        case ID_REFRESH: SetEvent(g_refreshEvt); break;
        case ID_AUTOSTART: SetAutostart(!AutostartEnabled()); break;
        case ID_HIDE_LAST_KNOWN: SetHideLastKnown(!g_hideLastKnown); break;
        case ID_SHOW_USB_KBD: SetShowUsbKeyboards(!g_showUsbKeyboards); break;
        case ID_WIDGET_BARS: SetWidgetBars(!g_widgetBars); break;
        case ID_WIDGET_BACKGROUND: SetWidgetBackground(!g_widgetBackground); break;
        case ID_FULL_CHARGE_NOTIFY: SetFullChargeNotify(!g_fullChargeNotify); break;
        case ID_OPEN_BT: ShellExecuteW(nullptr, L"open", L"ms-settings:bluetooth", nullptr, nullptr, SW_SHOWNORMAL); break;
        case ID_MODE_WIDGET: SetMode(true); break;
        case ID_MODE_TRAY: SetMode(false); break;
        case ID_THRESH_25: SetLowThreshold(25); break;
        case ID_THRESH_20: SetLowThreshold(20); break;
        case ID_THRESH_15: SetLowThreshold(15); break;
        case ID_THRESH_10: SetLowThreshold(10); break;
        case ID_POLL_15: SetPollIntervalSec(15); break;
        case ID_POLL_30: SetPollIntervalSec(30); break;
        case ID_POLL_60: SetPollIntervalSec(60); break;
        case ID_POLL_120: SetPollIntervalSec(120); break;
        case ID_POLL_300: SetPollIntervalSec(300); break;
        case ID_EXIT: DestroyWindow(g_hwnd); break;
        default:
            if (cmd >= ID_DEVICE_FIRST && cmd < ID_DEVICE_FIRST + keys.size()) {
                const std::wstring& key = keys[cmd - ID_DEVICE_FIRST];
                if (!g_hidden.erase(key)) g_hidden.insert(key);
                SaveHidden();
                RefreshAllUi();
            } else if (cmd >= ID_RENAME_FIRST && cmd < ID_RENAME_FIRST + keys.size()) {
                RenameDeviceInteractive(keys[cmd - ID_RENAME_FIRST]);
            }
    }
}

// ---- worker thread ----------------------------------------------------------------------------

DWORD WINAPI Worker(LPVOID) {
    for (;;) {
        auto* v = new std::vector<DeviceStatus>(PollAllDevices());
        if (!PostMessageW(g_hwnd, WM_RESULTS, 0, (LPARAM)v)) delete v;
        HANDLE hs[2] = { g_stopEvt, g_refreshEvt };
        DWORD waitMs = g_pollIntervalMs.load(std::memory_order_relaxed);
        if (WaitForMultipleObjects(2, hs, FALSE, waitMs) == WAIT_OBJECT_0) return 0;
    }
}

void RefreshSoon(UINT ms) { SetTimer(g_hwnd, TIMER_DEBOUNCE, ms, nullptr); }

LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == g_taskbarCreatedMsg && msg != 0) {
        flyout::Hide();
        widget::Destroy();
        g_useWidget = false;
        ReAddAll();
        Reconcile();
        return 0;
    }
    switch (msg) {
        case WM_RESULTS: {
            auto* v = reinterpret_cast<std::vector<DeviceStatus>*>(lp);
            OnResults(*v);
            delete v;
            return 0;
        }
        case WM_TRAY:
            switch (LOWORD(lp)) {
                case WM_CONTEXTMENU:
                case WM_RBUTTONUP:
                    ShowMenu();
                    break;
                case NIN_SELECT:
                case NIN_KEYSELECT:
                case WM_LBUTTONUP:
                    ToggleFlyoutAtCursor();
                    break;
            }
            return 0;
        case WM_WIDGET_CLICK:
            if (wp == 1) ShowMenu();
            else ToggleFlyoutAtCursor();
            return 0;
        case WM_FLYOUT_ACTION:
            if (wp == flyout::kActionRefresh) SetEvent(g_refreshEvt);
            else if (wp == flyout::kActionSettings) ShowMenu();
            else if (wp == flyout::kActionCardMenu) ShowCardMenu((size_t)lp);
            return 0;
        case WM_ENDSESSION:
            if (wp) DestroyWindow(h);
            return 0;
        case WM_DEVICECHANGE:
            if (wp == DBT_DEVICEARRIVAL || wp == DBT_DEVICEREMOVECOMPLETE) RefreshSoon(2500);
            return TRUE;
        case WM_POWERBROADCAST:
            if (wp == PBT_APMRESUMEAUTOMATIC) RefreshSoon(5000);
            return TRUE;
        case WM_TIMER:
            if (wp == TIMER_DEBOUNCE) { KillTimer(h, TIMER_DEBOUNCE); SetEvent(g_refreshEvt); }
            if (wp == TIMER_WIDGET) {
                if (g_quitEvt && WaitForSingleObject(g_quitEvt, 0) == WAIT_OBJECT_0) {
                    DestroyWindow(h);
                    return 0;
                }
                Reconcile();
            }
            if (wp == TIMER_NOTIFY_HIDE) HideAlertIcon();
            return 0;
        case WM_SETTINGCHANGE:
            if (lp && !lstrcmpW((LPCWSTR)lp, L"ImmersiveColorSet")) {
                bool light = ReadLightTaskbar();
                if (light != g_lightTaskbar) {
                    g_lightTaskbar = light;
                    ApplyMenuTheme(light);
                    RedrawAll();
                    widget::SetLightTheme(light);
                    flyout::Update(BuildFlyoutCards(), light, g_lowThreshold, g_lastPollTick);
                }
            }
            return 0;
        case WM_DESTROY:
            KillTimer(h, TIMER_WIDGET);
            KillTimer(h, TIMER_NOTIFY_HIDE);
            flyout::Destroy();
            widget::Destroy();
            SetEvent(g_stopEvt);
            if (g_worker) WaitForSingleObject(g_worker, 5000);
            for (auto& [k, e] : g_entries) {
                if (e.added) TrayDelete(e.uid);
                if (e.icon) DestroyIcon(e.icon);
            }
            HideAlertIcon();
            if (g_alertIcon) DestroyIcon(g_alertIcon);
            if (g_placeholder) TrayDelete(PLACEHOLDER_ID);
            if (g_placeholderIcon) DestroyIcon(g_placeholderIcon);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

// ---- CLI output (--list, --dump, --json) ------------------------------------------------------

std::string JsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back((char)c);
                }
        }
    }
    return out;
}

const char* KindName(DeviceKind k) {
    switch (k) {
        case DeviceKind::Headset:  return "Headset";
        case DeviceKind::Mouse:    return "Mouse";
        case DeviceKind::Keyboard: return "Keyboard";
        case DeviceKind::Gamepad:  return "Gamepad";
        case DeviceKind::Phone:    return "Phone";
        default:                   return "Other";
    }
}

enum class CliMode { List, Dump, Json };

int RunCli(CliMode mode) {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!out || out == INVALID_HANDLE_VALUE) {
        if (AttachConsole(ATTACH_PARENT_PROCESS)) out = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    }
    auto writeUtf8 = [&](const std::string& u) {
        DWORD w;
        WriteFile(out, u.data(), (DWORD)u.size(), &w, nullptr);
    };
    auto writeW = [&](const std::wstring& s) { writeUtf8(WideToUtf8(s)); };

    if (mode == CliMode::Dump) {
        writeW(DumpHidCollections());
        return 0;
    }

    analytics::Init();
    LoadCustomNames();
    auto list = PollAllDevices();

    if (mode == CliMode::Json) {
        std::string json = "[\n";
        for (size_t i = 0; i < list.size(); i++) {
            const auto& s = list[i];
            BatteryStats st = analytics::Compute(s.key, s.percent, s.charging);
            char rateBuf[32];
            snprintf(rateBuf, sizeof(rateBuf), "%.2f", st.drainPerHour);
            json += "  {\n";
            json += "    \"key\": \"" + JsonEscape(WideToUtf8(s.key)) + "\",\n";
            json += "    \"name\": \"" + JsonEscape(WideToUtf8(DisplayName(s))) + "\",\n";
            json += "    \"kind\": \"" + std::string(KindName(s.kind)) + "\",\n";
            json += "    \"via\": \"" + JsonEscape(WideToUtf8(s.via)) + "\",\n";
            json += "    \"percent\": " + std::to_string(s.percent) + ",\n";
            json += "    \"levelText\": \"" + JsonEscape(WideToUtf8(s.levelText)) + "\",\n";
            json += "    \"charging\": " + std::string(s.charging ? "true" : "false") + ",\n";
            json += "    \"asleep\": " + std::string(s.asleep ? "true" : "false") + ",\n";
            json += "    \"connected\": " + std::string(s.connected ? "true" : "false") + ",\n";
            json += "    \"millivolts\": " + std::to_string(s.millivolts) + ",\n";
            json += "    \"detail\": \"" + JsonEscape(WideToUtf8(s.detail)) + "\",\n";
            json += "    \"drainPerHour\": " + std::string(rateBuf) + ",\n";
            json += "    \"estMinutesLeft\": " + std::to_string(st.estMinutesLeft) + "\n";
            json += (i + 1 < list.size()) ? "  },\n" : "  }\n";
        }
        json += "]\n";
        writeUtf8(json);
        return 0;
    }

    if (list.empty()) writeW(L"No devices with battery info found.\n");
    for (auto& s : list) {
        std::wstring line = DisplayName(s) + L"  [" + s.via + L"]  ";
        if (!s.connected) line += L"off / not connected";
        else if (s.asleep) line += L"asleep";
        else if (!s.levelText.empty()) line += s.levelText;
        else if (s.percent >= 0) line += std::to_wstring(s.percent) + L"%";
        else line += L"unknown";
        if (!s.detail.empty()) line += L" (" + s.detail + L")";
        if (s.charging) line += L", charging";
        if (s.millivolts) line += L", " + std::to_wstring(s.millivolts) + L" mV";
        writeW(line + L"   (" + s.key + L")\n");
    }
    return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdLine, int) {
    if (cmdLine && wcsstr(cmdLine, L"--list")) return RunCli(CliMode::List);
    if (cmdLine && wcsstr(cmdLine, L"--dump")) return RunCli(CliMode::Dump);
    if (cmdLine && wcsstr(cmdLine, L"--json")) return RunCli(CliMode::Json);
    if (cmdLine && wcsstr(cmdLine, L"--quit")) {
        if (HWND w = FindWindowW(L"WirelessBatteryWnd", nullptr)) PostMessageW(w, WM_CLOSE, 0, 0);
        if (HANDLE qe = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\WirelessBatteryQuit")) {
            SetEvent(qe);
            CloseHandle(qe);
        }
        for (int i = 0; i < 25; i++) {
            HANDLE m = OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\WirelessBatteryTray");
            if (!m) break;
            CloseHandle(m);
            Sleep(100);
        }
        return 0;
    }
    g_inst = inst;

    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\WirelessBatteryTray");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;

    analytics::Init();
    g_lightTaskbar = ReadLightTaskbar();
    ApplyMenuTheme(g_lightTaskbar);
    g_taskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.lpszClassName = L"WirelessBatteryWnd";
    RegisterClassExW(&wc);
    g_hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, kAppName, WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
    if (!g_hwnd) return 1;

    flyout::Init(inst, g_hwnd, WM_FLYOUT_ACTION);

    DEV_BROADCAST_DEVICEINTERFACE_W filter{ sizeof(filter) };
    filter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
    filter.dbcc_classguid = GUID_DEVINTERFACE_HID;
    HDEVNOTIFY notify = RegisterDeviceNotificationW(g_hwnd, &filter, DEVICE_NOTIFY_WINDOW_HANDLE);

    g_refreshEvt = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    g_stopEvt = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_quitEvt = CreateEventW(nullptr, TRUE, FALSE, L"Local\\WirelessBatteryQuit");
    if (g_quitEvt) ResetEvent(g_quitEvt);
    g_wantWidget = LoadBoolSetting(L"TaskbarWidget", true);
    g_hideLastKnown = LoadBoolSetting(L"HideLastKnownDevices", false);
    g_widgetBackground = LoadBoolSetting(L"WidgetBackground", false);
    g_widgetBars = LoadBoolSetting(L"WidgetBars", true);
    g_fullChargeNotify = LoadBoolSetting(L"FullChargeNotify", true);
    g_showUsbKeyboards = LoadBoolSetting(L"ShowUsbKeyboards", true);
    g_lowThreshold = LoadLowThreshold();
    g_pollIntervalMs.store(LoadPollIntervalSec() * 1000, std::memory_order_relaxed);
    widget::SetBackground(g_widgetBackground);
    widget::SetShowBars(g_widgetBars);
    LoadCustomNames();
    LoadHidden();
    Reconcile();
    UpdatePlaceholder();
    SetTimer(g_hwnd, TIMER_WIDGET, 1000, nullptr);
    g_worker = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    while (PeekMessageW(&m, nullptr, WM_RESULTS, WM_RESULTS, PM_REMOVE)) delete reinterpret_cast<std::vector<DeviceStatus>*>(m.lParam);
    if (notify) UnregisterDeviceNotification(notify);
    if (g_worker) CloseHandle(g_worker);
    if (g_quitEvt) CloseHandle(g_quitEvt);
    ReleaseMutex(mutex);
    return 0;
}
