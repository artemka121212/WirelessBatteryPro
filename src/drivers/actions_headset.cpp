// Actions Semiconductor wireless headsets (e.g. Dark Project HS5 on VID 10D6:B011).
// Runs after PollBluetooth and PollGenericHid:
//  * The 2.4 GHz Actions USB dongle does not transmit battery telemetry over USB HID.
//  * However, Dark Project HS5 supports simultaneous 2.4 GHz + Bluetooth 5.3: if also connected
//    via Bluetooth, PollBluetooth reads its battery % via HFP and we bridge both into one entry
//    ("2.4 GHz + Bluetooth") while caching the last Bluetooth % for up to 6 hours.
// Strictly read-only: never sends vendor writes to 10D6:B011.
#include "drivers.h"

#include <cstdio>
#include <ctime>
#include <cwctype>
#include <map>

namespace {

const wchar_t* kSettingsKey = L"Software\\WirelessBattery";
const wchar_t* kCacheKey = L"Software\\WirelessBattery\\HeadsetBtCache";
constexpr ULONGLONG kCacheMaxAgeSec = 6 * 3600;
const wchar_t* kCacheSlot = L"darkprojecths5";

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

bool ShowNoTelemetryDevices() {
    if (IsTestMode()) return true;
    DWORD v = 1, sz = sizeof(v);
    RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, L"ShowUsbKeyboards", RRF_RT_REG_DWORD, nullptr, &v, &sz);
    return v != 0;
}

void SaveBtCache(int pct, long long nowEpoch) {
    if (pct < 0 || pct > 100) return;
    if (IsTestMode()) {
        TestCache()[kCacheSlot] = { pct, nowEpoch };
        return;
    }
    HKEY k = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kCacheKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return;
    wchar_t buf[64];
    swprintf(buf, 64, L"%d,%lld", pct, nowEpoch);
    RegSetValueExW(k, kCacheSlot, 0, REG_SZ, (const BYTE*)buf, (DWORD)((wcslen(buf) + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
}

bool LoadBtCache(long long nowEpoch, int& outPct) {
    if (IsTestMode()) {
        auto it = TestCache().find(kCacheSlot);
        if (it == TestCache().end()) return false;
        if (it->second.first < 0 || it->second.first > 100 || nowEpoch < it->second.second ||
            (ULONGLONG)(nowEpoch - it->second.second) > kCacheMaxAgeSec)
            return false;
        outPct = it->second.first;
        return true;
    }
    wchar_t buf[64] = {};
    DWORD sz = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, kCacheKey, kCacheSlot, RRF_RT_REG_SZ, nullptr, buf, &sz) != ERROR_SUCCESS)
        return false;
    int pct = -1;
    long long ts = 0;
    if (swscanf(buf, L"%d,%lld", &pct, &ts) != 2) return false;
    if (pct < 0 || pct > 100 || nowEpoch < ts || (ULONGLONG)(nowEpoch - ts) > kCacheMaxAgeSec) return false;
    outPct = pct;
    return true;
}

std::wstring FriendlyHeadsetName(const std::wstring& prod) {
    if (prod.empty() || _wcsicmp(prod.c_str(), L"HS5") == 0) return L"Dark Project HS5";
    return prod;
}

}  // namespace

void PollActionsHeadset(PollContext& ctx) {
    const long long nowEpoch = (long long)std::time(nullptr);
    auto products = ctx.Products(0x10D6);

    // 1. Check if Dark Project HS5 is already reported via Bluetooth and bridge with 2.4 GHz dongle.
    for (auto& existing : ctx.out) {
        if (!ContainsI(existing.name, L"HS5") && !ContainsI(existing.name, L"Dark Project")) continue;
        existing.kind = DeviceKind::Headset;
        if (_wcsicmp(existing.name.c_str(), L"HS5") == 0) existing.name = L"Dark Project HS5";
        if (existing.percent >= 0 && existing.via == L"Bluetooth") {
            SaveBtCache(existing.percent, nowEpoch);
        }
        if (!products.empty()) {
            existing.via = L"2.4 GHz + Bluetooth";
            existing.detail = L"Звук без задержки по 2.4 GHz • заряд по Bluetooth";
            for (auto [vid, pid] : products) ctx.Claim(vid, pid);
            return;
        }
    }

    if (products.empty()) return;

    if (!ShowNoTelemetryDevices()) {
        for (auto [vid, pid] : products) ctx.Claim(vid, pid);
        return;
    }

    // 2. Only the 2.4 GHz USB dongle is active (no live Bluetooth link right now).
    for (auto [vid, pid] : products) {
        auto all = ctx.Find(vid, pid, [](const HidColl&) { return true; });
        if (all.empty()) continue;
        std::wstring prod;
        for (const HidColl* c : all) {
            prod = HidProduct(*c);
            if (!prod.empty()) break;
        }

        DeviceStatus s;
        s.key = L"actions:" + Hex4(vid) + L":" + Hex4(pid);
        s.name = FriendlyHeadsetName(prod);
        s.kind = DeviceKind::Headset;
        s.connected = true;

        int cachedPct = -1;
        if (LoadBtCache(nowEpoch, cachedPct)) {
            s.percent = cachedPct;
            s.via = L"2.4 GHz (кэш BT)";
            s.asleep = true;
            s.detail = L"Последний заряд по Bluetooth • Включите BT для обновления";
        } else {
            s.percent = -1;
            s.levelText = L"2.4G";
            s.via = L"2.4 GHz донгл";
            s.detail = L"Донгл 2.4 ГГц не отдаёт % • Подключите также по Bluetooth";
        }
        ctx.Add(s, vid, pid);
        break;
    }
}
