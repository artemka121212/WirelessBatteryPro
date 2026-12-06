#include "flyout.h"

#include <dwmapi.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

const wchar_t* kFlyoutClass = L"WirelessBatteryProFlyout";

constexpr DWORD kDwmUseImmersiveDarkMode = 20;
constexpr DWORD kDwmWindowCornerPreference = 33;
constexpr DWORD kDwmBorderColor = 34;
constexpr DWORD kDwmCornerRound = 2;
constexpr UINT_PTR TIMER_FRESHNESS = 1;

HINSTANCE g_inst = nullptr;
HWND g_notifyWnd = nullptr;
HWND g_hwnd = nullptr;
UINT g_actionMsg = 0;
bool g_light = false;
int g_lowThreshold = 20;
ULONGLONG g_closedAt = 0;
ULONGLONG g_lastPollTick = 0;
std::vector<FlyoutCard> g_cards;
std::vector<RECT> g_cardRects;

struct HitZone {
    RECT rc{};
    UINT action = 0;
};
std::vector<HitZone> g_hits;
int g_hoverZone = -1;

int DpiForWnd(HWND h) {
    UINT d = h ? GetDpiForWindow(h) : 0;
    if (!d) d = GetDpiForSystem();
    return d ? (int)d : 96;
}

int Px(int v, int dpi) { return MulDiv(v, dpi, 96); }

struct Rgb { int r, g, b; };

Rgb BlendColor(Rgb dst, Rgb src, int a) {
    int inv = 255 - a;
    return {
        (src.r * a + dst.r * inv) / 255,
        (src.g * a + dst.g * inv) / 255,
        (src.b * a + dst.b * inv) / 255,
    };
}

struct Surface {
    int w = 0, h = 0;
    std::vector<DWORD> px;  // opaque BGRA (alpha = 255 for crisp GDI ClearType text)
    Surface(int w_, int h_, Rgb bg) : w(w_), h(h_), px((size_t)w_ * h_) {
        DWORD col = 0xFF000000u | ((DWORD)bg.r << 16) | ((DWORD)bg.g << 8) | (DWORD)bg.b;
        std::fill(px.begin(), px.end(), col);
    }

    void BlendPixel(int x, int y, Rgb c, int a) {
        if (x < 0 || y < 0 || x >= w || y >= h || a <= 0) return;
        if (a >= 255) {
            px[y * w + x] = 0xFF000000u | ((DWORD)c.r << 16) | ((DWORD)c.g << 8) | (DWORD)c.b;
            return;
        }
        DWORD d = px[y * w + x];
        Rgb dst{ (int)((d >> 16) & 255), (int)((d >> 8) & 255), (int)(d & 255) };
        Rgb out = BlendColor(dst, c, a);
        px[y * w + x] = 0xFF000000u | ((DWORD)out.r << 16) | ((DWORD)out.g << 8) | (DWORD)out.b;
    }

    // Antialiased rounded rectangle via signed distance field.
    void FillRoundRect(int x0, int y0, int rw, int rh, int r, Rgb c, int alpha = 255) {
        if (rw <= 0 || rh <= 0) return;
        r = std::min(r, std::min(rw, rh) / 2);
        int x1 = std::min(w, x0 + rw + 1);
        int y1 = std::min(h, y0 + rh + 1);
        int sx = std::max(0, x0 - 1);
        int sy = std::max(0, y0 - 1);
        double cx0 = x0 + r, cy0 = y0 + r;
        double cx1 = x0 + rw - 1 - r, cy1 = y0 + rh - 1 - r;
        for (int y = sy; y < y1; y++) {
            for (int x = sx; x < x1; x++) {
                double dx = 0.0, dy = 0.0;
                if (x < cx0) dx = cx0 - x;
                else if (x > cx1) dx = x - cx1;
                if (y < cy0) dy = cy0 - y;
                else if (y > cy1) dy = y - cy1;
                double dist = std::sqrt(dx * dx + dy * dy) - (double)r;
                if (dist <= -0.5) {
                    BlendPixel(x, y, c, alpha);
                } else if (dist < 0.5) {
                    int cov = (int)((0.5 - dist) * alpha);
                    BlendPixel(x, y, c, cov);
                }
            }
        }
    }

    void StrokeRoundRect(int x0, int y0, int rw, int rh, int r, Rgb c, int alpha = 255) {
        if (rw <= 2 || rh <= 2) return;
        r = std::min(r, std::min(rw, rh) / 2);
        int x1 = std::min(w, x0 + rw + 1);
        int y1 = std::min(h, y0 + rh + 1);
        int sx = std::max(0, x0 - 1);
        int sy = std::max(0, y0 - 1);
        double cx0 = x0 + r, cy0 = y0 + r;
        double cx1 = x0 + rw - 1 - r, cy1 = y0 + rh - 1 - r;
        for (int y = sy; y < y1; y++) {
            for (int x = sx; x < x1; x++) {
                double dx = 0.0, dy = 0.0;
                if (x < cx0) dx = cx0 - x;
                else if (x > cx1) dx = x - cx1;
                if (y < cy0) dy = cy0 - y;
                else if (y > cy1) dy = y - cy1;
                double dist = std::fabs(std::sqrt(dx * dx + dy * dy) - (double)r);
                if (dist < 1.0) {
                    int cov = (int)((1.0 - dist) * alpha);
                    BlendPixel(x, y, c, cov);
                }
            }
        }
    }

    void DrawLineAA(double x0, double y0, double x1, double y1, Rgb c, double thickness, int alpha = 255) {
        int minX = std::max(0, (int)std::floor(std::min(x0, x1) - thickness - 1));
        int maxX = std::min(w - 1, (int)std::ceil(std::max(x0, x1) + thickness + 1));
        int minY = std::max(0, (int)std::floor(std::min(y0, y1) - thickness - 1));
        int maxY = std::min(h - 1, (int)std::ceil(std::max(y0, y1) + thickness + 1));
        double vx = x1 - x0, vy = y1 - y0;
        double len2 = vx * vx + vy * vy;
        for (int y = minY; y <= maxY; y++) {
            for (int x = minX; x <= maxX; x++) {
                double t = len2 > 0.0 ? ((x - x0) * vx + (y - y0) * vy) / len2 : 0.0;
                t = std::clamp(t, 0.0, 1.0);
                double px_ = x0 + t * vx, py_ = y0 + t * vy;
                double d = std::hypot(x - px_, y - py_);
                double edge = thickness * 0.5 + 0.6;
                if (d < edge) {
                    double cov = std::clamp((edge - d) / 1.1, 0.0, 1.0);
                    BlendPixel(x, y, c, (int)(cov * alpha));
                }
            }
        }
    }

    void FillCircleAA(double cx, double cy, double r, Rgb c, int alpha = 255) {
        int minX = std::max(0, (int)std::floor(cx - r - 1));
        int maxX = std::min(w - 1, (int)std::ceil(cx + r + 1));
        int minY = std::max(0, (int)std::floor(cy - r - 1));
        int maxY = std::min(h - 1, (int)std::ceil(cy + r + 1));
        for (int y = minY; y <= maxY; y++) {
            for (int x = minX; x <= maxX; x++) {
                double d = std::hypot(x - cx, y - cy);
                if (d <= r - 0.5) BlendPixel(x, y, c, alpha);
                else if (d < r + 0.5) BlendPixel(x, y, c, (int)((r + 0.5 - d) * alpha));
            }
        }
    }
};

wchar_t DeviceGlyph(DeviceKind k) {
    switch (k) {
        case DeviceKind::Headset:  return 0xE7F6;
        case DeviceKind::Mouse:    return 0xE962;
        case DeviceKind::Keyboard: return 0xE765;
        case DeviceKind::Gamepad:  return 0xE7FC;
        case DeviceKind::Phone:    return 0xE8EA;
        default:                   return 0xE772;
    }
}

std::wstring PrettyVia(const std::wstring& via) {
    if (via == L"2.4 GHz receiver") return L"2.4 GHz";
    if (via == L"USB cable") return L"USB-кабель";
    return via;
}

HFONT MakeFont(int px, int weight, const wchar_t* face, const wchar_t* fallback) {
    for (const wchar_t* f : { face, fallback }) {
        HFONT h = CreateFontW(-px, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH, f);
        HDC dc = CreateCompatibleDC(nullptr);
        HGDIOBJ o = SelectObject(dc, h);
        wchar_t got[LF_FACESIZE] = {};
        GetTextFaceW(dc, LF_FACESIZE, got);
        SelectObject(dc, o);
        DeleteDC(dc);
        if (!_wcsicmp(got, f) || f == fallback) return h;
        DeleteObject(h);
    }
    return nullptr;
}

std::wstring FormatFreshness(ULONGLONG lastPollTick) {
    if (lastPollTick == 0) return L"Ожидание опроса...";
    ULONGLONG now = GetTickCount64();
    ULONGLONG sec = now >= lastPollTick ? (now - lastPollTick) / 1000 : 0;
    if (sec < 5) return L"Обновлено только что";
    if (sec < 60) return L"Обновлено " + std::to_wstring(sec) + L" с назад";
    return L"Обновлено " + std::to_wstring(sec / 60) + L" мин назад";
}

int CardHeightPx(const FlyoutCard& c, int dpi) {
    bool hasSub = !c.analyticsText.empty() || !c.detail.empty() || c.history.size() >= 2 || c.showBluetoothHint;
    return Px(hasSub ? 86 : 70, dpi);
}

SIZE CalcWindowSize(int dpi) {
    int w = Px(372, dpi);
    int pad = Px(14, dpi);
    int headerH = Px(52, dpi);
    int footerH = Px(30, dpi);
    int gap = Px(8, dpi);
    int bodyH = 0;
    if (g_cards.empty()) {
        bodyH = Px(74, dpi);
    } else {
        for (size_t i = 0; i < g_cards.size(); i++) {
            bodyH += CardHeightPx(g_cards[i], dpi);
            if (i + 1 < g_cards.size()) bodyH += gap;
        }
    }
    int h = pad + headerH + bodyH + Px(10, dpi) + footerH + Px(6, dpi);
    return { w, h };
}

void ApplyDwmStyle() {
    if (!g_hwnd) return;
    DWORD dark = g_light ? 0 : 1;
    DWORD corner = kDwmCornerRound;
    COLORREF border = g_light ? RGB(215, 218, 226) : RGB(58, 61, 70);
    DwmSetWindowAttribute(g_hwnd, kDwmUseImmersiveDarkMode, &dark, sizeof(dark));
    DwmSetWindowAttribute(g_hwnd, kDwmWindowCornerPreference, &corner, sizeof(corner));
    DwmSetWindowAttribute(g_hwnd, kDwmBorderColor, &border, sizeof(border));
}

void PositionNearPoint(POINT anchor, SIZE sz) {
    HMONITOR mon = MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(mon, &mi);
    int dpi = DpiForWnd(g_hwnd);
    int margin = Px(10, dpi);
    int minX = (int)mi.rcWork.left + margin;
    int maxX = std::max(minX, (int)mi.rcWork.right - (int)sz.cx - margin);
    int x = std::clamp((int)(anchor.x - sz.cx / 2), minX, maxX);

    int minY = (int)mi.rcWork.top + margin;
    int maxY = std::max(minY, (int)mi.rcWork.bottom - (int)sz.cy - margin);
    int y = maxY;
    // If taskbar is at the top of this monitor, anchor just below work top.
    if (anchor.y < (mi.rcMonitor.top + mi.rcMonitor.bottom) / 2 && mi.rcWork.top > mi.rcMonitor.top) {
        y = minY;
    }
    y = std::clamp(y, minY, maxY);
    SetWindowPos(g_hwnd, HWND_TOPMOST, x, y, sz.cx, sz.cy, SWP_NOACTIVATE);
}

void PaintFlyout(HDC outDc) {
    RECT rc;
    GetClientRect(g_hwnd, &rc);
    int W = rc.right - rc.left;
    int H = rc.bottom - rc.top;
    if (W <= 0 || H <= 0) return;

    int dpi = DpiForWnd(g_hwnd);
    g_hits.clear();
    g_cardRects.clear();

    Rgb bg = g_light ? Rgb{ 244, 245, 248 } : Rgb{ 28, 29, 34 };
    Rgb cardBg = g_light ? Rgb{ 255, 255, 255 } : Rgb{ 38, 40, 48 };
    Rgb cardBorder = g_light ? Rgb{ 226, 229, 236 } : Rgb{ 56, 59, 70 };
    Rgb textMain = g_light ? Rgb{ 24, 26, 31 } : Rgb{ 244, 245, 248 };
    Rgb textMuted = g_light ? Rgb{ 102, 108, 122 } : Rgb{ 156, 162, 176 };
    Rgb btnBg = g_light ? Rgb{ 230, 233, 240 } : Rgb{ 50, 53, 64 };
    Rgb btnHover = g_light ? Rgb{ 216, 220, 230 } : Rgb{ 66, 70, 84 };
    Rgb trackBg = g_light ? Rgb{ 230, 233, 239 } : Rgb{ 58, 61, 74 };

    Rgb colGreen = g_light ? Rgb{ 22, 152, 74 } : Rgb{ 58, 206, 118 };
    Rgb colAmber = g_light ? Rgb{ 204, 118, 0 } : Rgb{ 255, 176, 58 };
    Rgb colRed = g_light ? Rgb{ 208, 38, 48 } : Rgb{ 255, 92, 98 };
    Rgb colCyan = g_light ? Rgb{ 0, 116, 204 } : Rgb{ 82, 198, 255 };

    Surface cv(W, H, bg);

    int pad = Px(14, dpi);
    int headerH = Px(52, dpi);
    int gap = Px(8, dpi);

    // Header buttons geometry (calculated up front so hover highlights are drawn first).
    int btnSz = Px(28, dpi);
    int btnY = pad + (Px(34, dpi) - btnSz) / 2;
    RECT rcSettings{ W - pad - btnSz, btnY, W - pad, btnY + btnSz };
    RECT rcRefresh{ rcSettings.left - Px(6, dpi) - btnSz, btnY, rcSettings.left - Px(6, dpi), btnY + btnSz };

    g_hits.push_back({ rcRefresh, flyout::kActionRefresh });
    g_hits.push_back({ rcSettings, flyout::kActionSettings });

    cv.FillRoundRect(rcRefresh.left, rcRefresh.top, btnSz, btnSz, Px(6, dpi), g_hoverZone == 0 ? btnHover : btnBg);
    cv.FillRoundRect(rcSettings.left, rcSettings.top, btnSz, btnSz, Px(6, dpi), g_hoverZone == 1 ? btnHover : btnBg);

    struct TextOp {
        RECT rc{};
        std::wstring text;
        HFONT font = nullptr;
        COLORREF color = 0;
        UINT flags = 0;
    };
    std::vector<TextOp> textOps;

    HFONT fTitle = MakeFont(Px(15, dpi), FW_SEMIBOLD, L"Segoe UI Variable Text", L"Segoe UI");
    HFONT fName = MakeFont(Px(14, dpi), FW_SEMIBOLD, L"Segoe UI Variable Text", L"Segoe UI");
    HFONT fSub = MakeFont(Px(11, dpi), FW_NORMAL, L"Segoe UI Variable Text", L"Segoe UI");
    HFONT fPct = MakeFont(Px(15, dpi), FW_BOLD, L"Segoe UI Variable Text", L"Segoe UI");
    HFONT fIcon = MakeFont(Px(16, dpi), FW_NORMAL, L"Segoe Fluent Icons", L"Segoe MDL2 Assets");
    HFONT fSmallIcon = MakeFont(Px(13, dpi), FW_NORMAL, L"Segoe Fluent Icons", L"Segoe MDL2 Assets");

    auto toColorRef = [](Rgb c) -> COLORREF { return RGB(c.r, c.g, c.b); };

    // Header title, freshness subtitle & icons
    textOps.push_back({ { pad, pad, rcRefresh.left - Px(8, dpi), pad + Px(22, dpi) },
                        L"Wireless Battery Pro", fTitle, toColorRef(textMain), DT_LEFT | DT_VCENTER | DT_SINGLELINE });
    textOps.push_back({ { pad, pad + Px(22, dpi), rcRefresh.left - Px(8, dpi), pad + Px(38, dpi) },
                        FormatFreshness(g_lastPollTick), fSub, toColorRef(textMuted), DT_LEFT | DT_VCENTER | DT_SINGLELINE });
    textOps.push_back({ rcRefresh, std::wstring(1, 0xE72C), fSmallIcon, toColorRef(textMain), DT_CENTER | DT_VCENTER | DT_SINGLELINE });
    textOps.push_back({ rcSettings, std::wstring(1, 0xE713), fSmallIcon, toColorRef(textMain), DT_CENTER | DT_VCENTER | DT_SINGLELINE });

    int y = pad + headerH;
    if (g_cards.empty()) {
        int ch = Px(74, dpi);
        cv.FillRoundRect(pad, y, W - pad * 2, ch, Px(8, dpi), cardBg);
        cv.StrokeRoundRect(pad, y, W - pad * 2, ch, Px(8, dpi), cardBorder);
        textOps.push_back({ { pad + Px(14, dpi), y + Px(14, dpi), W - pad * 2, y + Px(38, dpi) },
                            L"Нет активных устройств", fName, toColorRef(textMain), DT_LEFT | DT_SINGLELINE });
        textOps.push_back({ { pad + Px(14, dpi), y + Px(38, dpi), W - pad * 2, y + Px(60, dpi) },
                            L"Подключите беспроводную мышь, клавиатуру или гарнитуру", fSub, toColorRef(textMuted), DT_LEFT | DT_SINGLELINE });
        y += ch;
    } else {
        for (size_t i = 0; i < g_cards.size(); i++) {
            const auto& c = g_cards[i];
            int ch = CardHeightPx(c, dpi);
            int cardX = pad;
            int cardW = W - pad * 2;
            g_cardRects.push_back({ cardX, y, cardX + cardW, y + ch });
            cv.FillRoundRect(cardX, y, cardW, ch, Px(8, dpi), cardBg);
            cv.StrokeRoundRect(cardX, y, cardW, ch, Px(8, dpi), cardBorder);

            Rgb accent = c.charging ? colCyan : (c.low ? colRed : (c.percent >= 0 && c.percent <= 30 ? colAmber : colGreen));
            if (c.percent < 0 && !c.charging) accent = textMuted;
            if (c.low || c.charging) {
                cv.FillRoundRect(cardX + Px(4, dpi), y + Px(10, dpi), Px(3, dpi), ch - Px(20, dpi), Px(2, dpi), accent,
                                 c.asleep ? 120 : 220);
            }

            // Left icon badge
            int badgeSz = Px(34, dpi);
            int badgeX = cardX + Px(12, dpi);
            int badgeY = y + Px(12, dpi);
            Rgb badgeBg = BlendColor(cardBg, accent, g_light ? 30 : 42);
            cv.FillRoundRect(badgeX, badgeY, badgeSz, badgeSz, Px(8, dpi), badgeBg);
            textOps.push_back({ { badgeX, badgeY, badgeX + badgeSz, badgeY + badgeSz },
                                std::wstring(1, DeviceGlyph(c.kind)), fIcon, toColorRef(accent), DT_CENTER | DT_VCENTER | DT_SINGLELINE });

            int infoX = badgeX + badgeSz + Px(10, dpi);
            int rightEdge = cardX + cardW - Px(12, dpi);
            int pctW = Px(74, dpi);

            // Right status value
            std::wstring valStr;
            bool noTelemetry = (c.key.rfind(L"actions:", 0) == 0 && c.percent < 0);
            if (noTelemetry) valStr = L"Нет %";
            else if (c.asleep && c.percent >= 0) valStr = std::to_wstring(c.percent) + L"%";
            else if (c.percent >= 0) valStr = std::to_wstring(c.percent) + L"%" + (c.charging ? L" ⚡" : L"");
            else if (!c.levelText.empty()) valStr = c.levelText + (c.charging ? L" ⚡" : L"");
            else if (c.charging) valStr = L"Заряд ⚡";
            else valStr = L"?";

            Rgb valColor = (c.asleep || noTelemetry) ? textMuted : (c.charging ? colCyan : (c.low ? colRed : textMain));
            textOps.push_back({ { rightEdge - pctW, y + Px(10, dpi), rightEdge, y + Px(30, dpi) },
                                valStr, fPct, toColorRef(valColor), DT_RIGHT | DT_VCENTER | DT_SINGLELINE });

            // Name & Connection line
            textOps.push_back({ { infoX, y + Px(10, dpi), rightEdge - pctW - Px(6, dpi), y + Px(29, dpi) },
                                c.name, fName, toColorRef(textMain), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS });

            std::wstring subTop = PrettyVia(c.via);
            if (c.asleep) subTop += L" • сон";
            if (c.millivolts > 0) subTop += L" • " + std::to_wstring(c.millivolts) + L" мВ";
            textOps.push_back({ { infoX, y + Px(29, dpi), rightEdge, y + Px(45, dpi) },
                                subTop, fSub, toColorRef(textMuted), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS });

            // Progress bar
            int barX = infoX;
            int barY = y + Px(51, dpi);
            int barW = rightEdge - barX;
            int barH = Px(5, dpi);
            cv.FillRoundRect(barX, barY, barW, barH, Px(3, dpi), trackBg);
            int barPct = c.percent >= 0 ? c.percent : (c.charging ? 100 : 0);
            if (barPct > 0) {
                int fillW = std::max(Px(6, dpi), barW * std::clamp(barPct, 0, 100) / 100);
                cv.FillRoundRect(barX, barY, fillW, barH, Px(3, dpi), accent, c.asleep ? 140 : 255);
            }

            // Bottom analytics / detail / sparkline / Bluetooth button
            if (ch >= Px(80, dpi)) {
                int botY = y + Px(61, dpi);
                int botH = Px(18, dpi);
                int rightSlotW = 0;

                if (c.showBluetoothHint) {
                    int btW = Px(86, dpi);
                    RECT btRc{ rightEdge - btW, botY - Px(1, dpi), rightEdge, botY + botH + Px(1, dpi) };
                    int zoneIdx = (int)g_hits.size();
                    g_hits.push_back({ btRc, flyout::kActionBluetooth });
                    Rgb pillBg = g_hoverZone == zoneIdx ? btnHover : btnBg;
                    cv.FillRoundRect(btRc.left, btRc.top, btW, btRc.bottom - btRc.top, Px(5, dpi), pillBg);
                    textOps.push_back({ btRc, L"Bluetooth ↗", fSub, toColorRef(colCyan), DT_CENTER | DT_VCENTER | DT_SINGLELINE });
                    rightSlotW = btW + Px(8, dpi);
                } else if (c.history.size() >= 2) {
                    int spW = Px(68, dpi);
                    int spH = Px(14, dpi);
                    int spX = rightEdge - spW;
                    int spY = botY + Px(2, dpi);
                    int minV = *std::min_element(c.history.begin(), c.history.end());
                    int maxV = *std::max_element(c.history.begin(), c.history.end());
                    if (maxV - minV < 10) {
                        minV = std::max(0, minV - 5);
                        maxV = std::min(100, minV + 10);
                    }
                    double span = (double)std::max(1, maxV - minV);
                    size_t n = c.history.size();
                    std::vector<double> sx(n), sy(n);
                    for (size_t j = 0; j < n; j++) {
                        sx[j] = spX + (double)j * spW / (double)(n - 1);
                        sy[j] = spY + spH - ((c.history[j] - minV) / span) * spH;
                    }
                    for (size_t j = 1; j < n; j++) {
                        double x0 = sx[j - 1], y0 = sy[j - 1];
                        double x1 = sx[j], y1 = sy[j];
                        int ix0 = std::max(spX, (int)std::ceil(x0));
                        int ix1 = std::min(spX + spW - 1, (int)std::floor(x1));
                        for (int x = ix0; x <= ix1; x++) {
                            double t = (x1 > x0) ? std::clamp((x - x0) / (x1 - x0), 0.0, 1.0) : 0.0;
                            double yc = y0 + t * (y1 - y0);
                            int yTop = std::max(spY, (int)std::ceil(yc));
                            for (int yy = yTop; yy <= spY + spH; yy++) {
                                double frac = 1.0 - (double)(yy - yTop) / (double)std::max(1, spY + spH - yTop + 1);
                                int a = std::clamp((int)(4 + 50 * frac), 4, 54);
                                cv.BlendPixel(x, yy, accent, a);
                            }
                        }
                    }
                    for (size_t j = 1; j < n; j++) {
                        cv.DrawLineAA(sx[j - 1], sy[j - 1], sx[j], sy[j], accent, Px(2, dpi) * 0.75, 225);
                    }
                    cv.FillCircleAA(sx[n - 1], sy[n - 1], std::max(2.0, Px(3, dpi) * 0.8), accent, 255);
                    rightSlotW = spW + Px(8, dpi);
                }

                std::wstring note = !c.analyticsText.empty() ? c.analyticsText : c.detail;
                if (!note.empty()) {
                    textOps.push_back({ { infoX, botY, rightEdge - rightSlotW, botY + botH },
                                        note, fSub, toColorRef(textMuted), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS });
                }
            }

            y += ch;
            if (i + 1 < g_cards.size()) y += gap;
        }
    }

    // Footer
    int footY = y + Px(8, dpi);
    textOps.push_back({ { pad, footY, W - pad - Px(72, dpi), footY + Px(22, dpi) },
                        L"ПКМ по карточке — действия  •  F5 — обновить", fSub, toColorRef(textMuted), DT_LEFT | DT_VCENTER | DT_SINGLELINE });
    std::wstring threshStr = L"Порог: " + std::to_wstring(g_lowThreshold) + L"%";
    textOps.push_back({ { W - pad - Px(72, dpi), footY, W - pad, footY + Px(22, dpi) },
                        threshStr, fSub, toColorRef(textMuted), DT_RIGHT | DT_VCENTER | DT_SINGLELINE });

    // Blit pixel buffer to DIB, draw ClearType text on top, then BitBlt to window DC.
    HDC mem = CreateCompatibleDC(outDc);
    BITMAPINFO bi{};
    bi.bmiHeader = { sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB };
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    memcpy(bits, cv.px.data(), (size_t)W * H * 4);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    SetBkMode(mem, TRANSPARENT);

    for (auto& op : textOps) {
        if (!op.font || op.text.empty()) continue;
        HGDIOBJ oldF = SelectObject(mem, op.font);
        SetTextColor(mem, op.color);
        RECT tr = op.rc;
        DrawTextW(mem, op.text.c_str(), (int)op.text.size(), &tr, op.flags | DT_NOPREFIX);
        SelectObject(mem, oldF);
    }

    BitBlt(outDc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);

    DeleteObject(fTitle);
    DeleteObject(fName);
    DeleteObject(fSub);
    DeleteObject(fPct);
    DeleteObject(fIcon);
    DeleteObject(fSmallIcon);
}

int HitTest(POINT pt) {
    for (size_t i = 0; i < g_hits.size(); i++) {
        if (PtInRect(&g_hits[i].rc, pt)) return (int)i;
    }
    return -1;
}

LRESULT CALLBACK FlyoutProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            PaintFlyout(dc);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            POINT pt{ (short)LOWORD(lp), (short)HIWORD(lp) };
            int idx = HitTest(pt);
            if (idx != g_hoverZone) {
                g_hoverZone = idx;
                InvalidateRect(h, nullptr, FALSE);
            }
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, h, 0 };
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_MOUSELEAVE:
            if (g_hoverZone != -1) {
                g_hoverZone = -1;
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, g_hoverZone >= 0 ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_LBUTTONUP: {
            POINT pt{ (short)LOWORD(lp), (short)HIWORD(lp) };
            int idx = HitTest(pt);
            if (idx >= 0) {
                UINT act = g_hits[idx].action;
                if (act == flyout::kActionBluetooth) {
                    ShellExecuteW(nullptr, L"open", L"ms-settings:bluetooth", nullptr, nullptr, SW_SHOWNORMAL);
                    flyout::Hide();
                } else if (act == flyout::kActionSettings) {
                    flyout::Hide();
                    PostMessageW(g_notifyWnd, g_actionMsg, act, 0);
                } else {
                    PostMessageW(g_notifyWnd, g_actionMsg, act, 0);
                }
            }
            return 0;
        }
        case WM_RBUTTONUP: {
            POINT pt{ (short)LOWORD(lp), (short)HIWORD(lp) };
            for (size_t i = 0; i < g_cardRects.size(); i++) {
                if (PtInRect(&g_cardRects[i], pt)) {
                    flyout::Hide();
                    PostMessageW(g_notifyWnd, g_actionMsg, flyout::kActionCardMenu, (LPARAM)i);
                    return 0;
                }
            }
            flyout::Hide();
            PostMessageW(g_notifyWnd, g_actionMsg, flyout::kActionSettings, 0);
            return 0;
        }
        case WM_TIMER:
            if (wp == TIMER_FRESHNESS && IsWindowVisible(h)) {
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            break;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) {
                flyout::Hide();
                return 0;
            }
            if (wp == VK_F5) {
                PostMessageW(g_notifyWnd, g_actionMsg, flyout::kActionRefresh, 0);
                return 0;
            }
            break;
        case WM_DESTROY:
            KillTimer(h, TIMER_FRESHNESS);
            break;
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) {
                g_closedAt = GetTickCount64();
                flyout::Hide();
                return 0;
            }
            break;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

}  // namespace

namespace flyout {

void Init(HINSTANCE inst, HWND notifyWnd, UINT actionMsg) {
    g_inst = inst;
    g_notifyWnd = notifyWnd;
    g_actionMsg = actionMsg;

    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{ sizeof(wc) };
        wc.lpfnWndProc = FlyoutProc;
        wc.hInstance = inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kFlyoutClass;
        reg = RegisterClassExW(&wc) != 0;
    }
}

void Destroy() {
    if (g_hwnd) {
        DestroyWindow(g_hwnd);
        g_hwnd = nullptr;
    }
}

bool Visible() {
    return g_hwnd && IsWindowVisible(g_hwnd);
}

ULONGLONG LastClosedAt() {
    return g_closedAt;
}

void Hide() {
    if (g_hwnd) KillTimer(g_hwnd, TIMER_FRESHNESS);
    if (g_hwnd && IsWindowVisible(g_hwnd)) {
        ShowWindow(g_hwnd, SW_HIDE);
        g_hoverZone = -1;
    }
}

void Update(const std::vector<FlyoutCard>& cards, bool lightTheme, int lowThreshold, ULONGLONG lastPollTick) {
    g_cards = cards;
    if (lastPollTick != 0) g_lastPollTick = lastPollTick;
    bool themeChanged = (g_light != lightTheme);
    g_light = lightTheme;
    g_lowThreshold = lowThreshold;
    if (!g_hwnd || !IsWindowVisible(g_hwnd)) return;
    if (themeChanged) ApplyDwmStyle();
    RECT rc;
    GetWindowRect(g_hwnd, &rc);
    POINT anchor{ (rc.left + rc.right) / 2, rc.bottom };
    SIZE sz = CalcWindowSize(DpiForWnd(g_hwnd));
    PositionNearPoint(anchor, sz);
    InvalidateRect(g_hwnd, nullptr, FALSE);
}

void Toggle(POINT anchorScreenPt, const std::vector<FlyoutCard>& cards, bool lightTheme, int lowThreshold, ULONGLONG lastPollTick) {
    if (Visible()) {
        Hide();
        return;
    }
    if (GetTickCount64() - g_closedAt < 250) {
        return;
    }
    g_cards = cards;
    if (lastPollTick != 0) g_lastPollTick = lastPollTick;
    g_light = lightTheme;
    g_lowThreshold = lowThreshold;
    g_hoverZone = -1;

    if (!g_hwnd) {
        g_hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kFlyoutClass, L"Wireless Battery Pro",
                                 WS_POPUP | WS_CLIPCHILDREN, 0, 0, 100, 100, g_notifyWnd, nullptr, g_inst, nullptr);
        if (!g_hwnd) return;
    }
    ApplyDwmStyle();
    SIZE sz = CalcWindowSize(DpiForWnd(g_hwnd));
    PositionNearPoint(anchorScreenPt, sz);
    ShowWindow(g_hwnd, SW_SHOW);
    SetTimer(g_hwnd, TIMER_FRESHNESS, 1000, nullptr);
    SetForegroundWindow(g_hwnd);
    InvalidateRect(g_hwnd, nullptr, FALSE);
}

}  // namespace flyout
