// Unit tests for Wireless Battery Pro v2 upgrades:
//  1. Bluetooth HID container name resolution + BT+USB-C keyboard bridging
//  2. Generic wireless mouse receiver name cleanup
//  3. Analytics OLS regression, 100% plateau trimming, and charging ETA
#include "../src/analytics.h"
#include "../src/drivers/drivers.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <map>
#include <vector>

namespace {
std::map<std::pair<USHORT, USHORT>, std::wstring> g_prod;
std::map<std::pair<USHORT, USHORT>, std::wstring> g_mfg;
}

// Mock HID symbols required by drivers.
std::vector<HidColl> EnumHid() { return {}; }
bool HidDev::Open(const HidColl& c) { c_ = c; h_ = (HANDLE)1; overlapped_ = true; return true; }
bool HidDev::OpenReadOnly(const HidColl& c) { return Open(c); }
bool HidDev::OpenFeatureOnly(const HidColl& c) { c_ = c; h_ = (HANDLE)1; overlapped_ = false; return true; }
void HidDev::Close() { h_ = INVALID_HANDLE_VALUE; }
void HidDev::Flush() {}
bool HidDev::Write(const std::vector<BYTE>&, int) { return false; }
int HidDev::Read(std::vector<BYTE>&, int) { return -1; }
int HidDev::SetOutputAndRead(const std::vector<BYTE>&, std::vector<BYTE>&, int) { return -1; }
bool HidDev::SetFeature(const std::vector<BYTE>&) { return false; }
bool HidDev::GetFeature(BYTE, std::vector<BYTE>&) { return false; }
bool HidDev::GetInputReport(BYTE, std::vector<BYTE>&) { return false; }
std::wstring HidProduct(const HidColl& c) {
    auto it = g_prod.find({ c.vid, c.pid });
    return it != g_prod.end() ? it->second : L"";
}
std::wstring HidManufacturer(const HidColl& c) {
    auto it = g_mfg.find({ c.vid, c.pid });
    return it != g_mfg.end() ? it->second : L"";
}
std::wstring Hex4(USHORT v) {
    wchar_t b[8];
    swprintf(b, 8, L"%04X", v);
    return b;
}
int Clamp100(int v) { return v < 0 ? 0 : (v > 100 ? 100 : v); }
DeviceKind GuessKind(const std::wstring&) { return DeviceKind::Other; }
DeviceKind KindFromCollections(const std::vector<HidColl>&, USHORT, USHORT) { return DeviceKind::Other; }

static HidColl MakeColl(USHORT vid, USHORT pid, int iface, USHORT page, USHORT usage, USHORT inLen, USHORT outLen) {
    HidColl c;
    c.path = L"mock";
    c.vid = vid;
    c.pid = pid;
    c.iface = iface;
    c.caps.UsagePage = page;
    c.caps.Usage = usage;
    c.caps.InputReportByteLength = inLen;
    c.caps.OutputReportByteLength = outLen;
    return c;
}

int main() {
    SetEnvironmentVariableW(L"WB_TEST_MODE", L"1");

    // 1. Bluetooth HID container name resolution + BT/USB-C keyboard bridging
    {
        PollContext ctx;
        const std::wstring cid = L"{11111111-2222-3333-4444-555555555555}";
        ctx.btContainerNames[cid] = L"Keychron K-Series";

        DeviceStatus s;
        s.key = L"hid:05AC:024F";
        s.name = L"Wireless BT  Keyboard";
        s.via = L"HID";
        s.kind = DeviceKind::Keyboard;
        s.percent = 88;
        ApplyBluetoothContainerIdentity(s, cid, ctx.btContainerNames);
        assert(s.name == L"Keychron K-Series");
        assert(s.via == L"Bluetooth");
        assert(s.graceSec == 1800);

        g_prod[{ 0x05AC, 0x024F }] = L"Keychron K-Series";
        g_mfg[{ 0x05AC, 0x024F }] = L"Keychron";
        ctx.out.push_back(s);
        ctx.colls = { MakeColl(0x05AC, 0x024F, 0, 0x0001, 0x0006, 9, 2) };
        PollKeychronKeyboards(ctx);
        assert(ctx.out.size() == 1);
        assert(ctx.out[0].name == L"Keychron K-Series");
        assert(ctx.out[0].via == L"Bluetooth + USB-C");
        assert(ctx.out[0].charging);
        assert(ctx.out[0].percent == 88);
    }

    // 2. Kysona generic mouse name cleanup
    {
        assert(KysonaCleanName(L"2.4G Wireless Receiver", 0x3554, 0x1234) == L"Wireless Mouse");
        assert(KysonaCleanName(L"  2.4G  Wireless   Dongle ", 0x373B, 0x1111) == L"ATK Wireless Mouse");
        assert(KysonaCleanName(L"VXE NordicMouse 1K Dongle", 0x3554, 0xF58A) == L"VXE Dragonfly R1");
        assert(KysonaCleanName(L"Model X Wireless Receiver", 0x3554, 0x1234) == L"Model X");
        assert(KysonaCleanName(L"Gaming Mouse 2.4G", 0x3554, 0x1234) == L"Gaming Mouse");
    }

    // 3. Analytics OLS regression & plateau trimming
    {
        std::vector<std::pair<long long, int>> pts = {
            { 0, 100 },
            { 3600, 100 },
            { 7200, 100 },
            { 9000, 95 },
            { 10800, 90 },
            { 12600, 85 },
            { 14400, 80 },
        };
        BatteryStats st = analytics::ComputeFromSamples(pts, 14400, 80, false);
        assert(std::fabs(st.drainPerHour - 10.0) < 0.2);
        assert(st.estMinutesLeft == 480);
        assert(st.sessionMinutes == 120);

        std::vector<std::pair<long long, int>> shortPts = {
            { 1000, 90 },
            { 1300, 89 },
        };
        BatteryStats stShort = analytics::ComputeFromSamples(shortPts, 1300, 89, false);
        assert(stShort.drainPerHour == 0.0);
        assert(stShort.estMinutesLeft == -1);

        std::vector<std::pair<long long, int>> chgPts = {
            { 0, 40 },
            { 1800, 55 },
            { 3600, 70 },
        };
        BatteryStats stChg = analytics::ComputeFromSamples(chgPts, 3600, 70, true);
        assert(std::fabs(stChg.drainPerHour + 30.0) < 0.2);
        assert(stChg.estMinutesLeft == 60);
    }

    std::puts("Wireless Battery Pro v2 tests passed.");
    return 0;
}
