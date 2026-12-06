// Keychron keyboards (including Keychron K5 SE reusing Apple VID:PID 05AC:024F as well as
// Keychron 3434/362D keyboards):
//  * Over Bluetooth, Windows exposes 0-100% battery via PollBluetooth (and PollGenericHid).
//    We fix device kind if BT HID mousekeys (usage 0x02) confused KindFromCollections, and cache
//    the latest Bluetooth reading in HKCU\Software\WirelessBattery\KeychronBtCache.
//  * Over USB-C cable, stock Sonix SN32F248B (05AC:024F) firmware provides power/charging without
//    exposing battery ADC over USB HID. If Bluetooth is simultaneously connected, we bridge
//    charging=true onto the Bluetooth entry without duplicating it; if only USB-C is connected,
//    we show the active USB-C charging status (plus recent cached BT % if fresh < 12h, or "USB").
// Strictly read-only: never sends vendor writes to 05AC:024F.
#include "drivers.h"

#include <cstdio>
#include <ctime>
#include <cwctype>
#include <map>

namespace {

const wchar_t* kSettingsKey = L"Software\\WirelessBattery";
const wchar_t* kCacheKey = L"Software\\WirelessBattery\\KeychronBtCache";
constexpr ULONGLONG kCacheMaxAgeSec = 12 * 3600;

bool IsTestMode() {
    wchar_t buf[8];
    return GetEnvironmentVariableW(L"WB_TEST_MODE", buf, 8) > 0;
}

std::map<std::wstring, std::pair<int, long long>>& TestCache() {
    static std::map<std::wstring, std::pair<int, long long>> m;
    return m;
}

bool ContainsI(const std::wstring& hay, const wchar_t* needle) {
    std::wstring h = hay, n = needle;
    for (auto& ch : h) ch = towlower(ch);
    for (auto& ch : n) ch = towlower(ch);
    return h.find(n) != std::wstring::npos;
}

std::wstring NormalizeKeychronName(const std::wstring& s) {
    std::wstring out;
    for (wchar_t ch : s) {
        if (iswalnum(ch)) out.push_back((wchar_t)towlower(ch));
    }
    return out;
}

bool ShowUsbKeyboardsEnabled() {
    if (IsTestMode()) return true;
    DWORD v = 1, sz = sizeof(v);
    RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, L"ShowUsbKeyboards", RRF_RT_REG_DWORD, nullptr, &v, &sz);
    return v != 0;
}

void SaveBtCache(const std::wstring& normName, int pct, long long nowEpoch) {
    if (normName.empty() || pct < 0 || pct > 100) return;
    if (IsTestMode()) {
        TestCache()[normName] = { pct, nowEpoch };
        return;
    }
    HKEY k = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kCacheKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return;
    wchar_t buf[64];
    swprintf(buf, 64, L"%d,%lld", pct, nowEpoch);
    RegSetValueExW(k, normName.c_str(), 0, REG_SZ, (const BYTE*)buf, (DWORD)((wcslen(buf) + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
}

bool LoadBtCache(const std::wstring& normName, long long nowEpoch, int& outPct) {
    if (normName.empty()) return false;
    if (IsTestMode()) {
        auto it = TestCache().find(normName);
        if (it == TestCache().end()) return false;
        if (it->second.first < 0 || it->second.first > 100 || nowEpoch < it->second.second ||
            (ULONGLONG)(nowEpoch - it->second.second) > kCacheMaxAgeSec)
            return false;
        outPct = it->second.first;
        return true;
    }
    wchar_t buf[64] = {};
    DWORD sz = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, kCacheKey, normName.c_str(), RRF_RT_REG_SZ, nullptr, buf, &sz) != ERROR_SUCCESS)
        return false;
    int pct = -1;
    long long ts = 0;
    if (swscanf(buf, L"%d,%lld", &pct, &ts) != 2) return false;
    if (pct < 0 || pct > 100 || nowEpoch < ts || (ULONGLONG)(nowEpoch - ts) > kCacheMaxAgeSec) return false;
    outPct = pct;
    return true;
}

bool IsKeychronKeyboardProduct(const std::wstring& mfg, const std::wstring& prod) {
    if (!ContainsI(mfg, L"keychron") && !ContainsI(prod, L"keychron")) return false;
    if (ContainsI(prod, L"link") || ContainsI(prod, L"receiver") || ContainsI(prod, L"dongle") ||
        ContainsI(prod, L"mouse") || ContainsI(prod, L"nape"))
        return false;
    return true;
}

}  // namespace

void PollKeychronKeyboards(PollContext& ctx) {
    const long long nowEpoch = (long long)std::time(nullptr);

    // 1. Normalize kind & persist Bluetooth Keychron keyboard battery percentages to cache.
    for (auto& s : ctx.out) {
        if (!ContainsI(s.name, L"keychron")) continue;
        if (ContainsI(s.name, L"mouse") || ContainsI(s.name, L"nape")) continue;
        s.kind = DeviceKind::Keyboard;
        if (s.percent >= 0 && s.via == L"Bluetooth") {
            SaveBtCache(NormalizeKeychronName(s.name), s.percent, nowEpoch);
        }
    }

    // 2. Inspect unclaimed USB HID devices matching Keychron keyboards (05AC, 3434, 362D).
    for (USHORT vendor : { (USHORT)0x05AC, (USHORT)0x3434, (USHORT)0x362D }) {
        for (auto [vid, pid] : ctx.Products(vendor)) {
            auto kbdColls = ctx.Find(vid, pid, [](const HidColl& c) { return c.page() == 0x01 && c.usage() == 0x06; });
            if (kbdColls.empty()) continue;

            std::wstring prod, mfg;
            for (const HidColl* c : kbdColls) {
                if (prod.empty()) prod = HidProduct(*c);
                if (mfg.empty()) mfg = HidManufacturer(*c);
                if (!prod.empty() && !mfg.empty()) break;
            }
            if (prod.empty() || mfg.empty()) {
                for (const HidColl* c : ctx.Find(vid, pid, [](const HidColl&) { return true; })) {
                    if (prod.empty()) prod = HidProduct(*c);
                    if (mfg.empty()) mfg = HidManufacturer(*c);
                    if (!prod.empty() && !mfg.empty()) break;
                }
            }
            if (!IsKeychronKeyboardProduct(mfg, prod)) continue;

            std::wstring norm = NormalizeKeychronName(prod);

            // Check if the same keyboard is already present over Bluetooth; if so, mark it charging.
            bool bridged = false;
            for (auto& existing : ctx.out) {
                if (existing.kind != DeviceKind::Keyboard) continue;
                std::wstring exNorm = NormalizeKeychronName(existing.name);
                if ((!norm.empty() && exNorm == norm) || (norm.empty() && ContainsI(existing.name, L"keychron"))) {
                    existing.charging = true;
                    if (existing.via == L"Bluetooth") existing.via = L"Bluetooth + USB-C";
                    if (existing.detail.empty()) existing.detail = L"Питание и зарядка по USB-C";
                    ctx.Claim(vid, pid);
                    bridged = true;
                    break;
                }
            }
            if (bridged) continue;

            if (!ShowUsbKeyboardsEnabled()) {
                ctx.Claim(vid, pid);
                continue;
            }

            DeviceStatus s;
            s.key = L"keychron:kbd:" + (norm.empty() ? Hex4(vid) + L":" + Hex4(pid) : norm);
            s.name = prod.empty() ? L"Keychron Keyboard" : prod;
            s.kind = DeviceKind::Keyboard;
            s.via = L"USB-C кабель";
            s.charging = true;
            s.connected = true;

            int cachedPct = -1;
            if (LoadBtCache(norm, nowEpoch, cachedPct)) {
                s.percent = cachedPct;
                s.detail = L"Зарядка по USB-C (последний BT-заряд; точный % в BT-режиме)";
            } else {
                s.percent = -1;
                s.levelText = L"USB";
                s.detail = L"Питание и зарядка по USB-C • Для точного % переключите в BT";
            }
            ctx.Add(s, vid, pid);
        }
    }
}
