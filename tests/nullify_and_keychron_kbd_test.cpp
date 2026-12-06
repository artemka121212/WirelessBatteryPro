// Exercise Nullify N1 (PollMiscMice / PollAjazz) and Keychron K5 SE (PollKeychronKeyboards)
// with simulated HID/BT state; no hardware or real registry access.
#include "../src/drivers/drivers.h"

#include <cassert>
#include <cstdio>
#include <map>
#include <vector>

namespace {

std::vector<BYTE> g_nextRead;
std::vector<std::vector<BYTE>> g_writes;
std::map<std::pair<USHORT, USHORT>, std::wstring> g_prod;
std::map<std::pair<USHORT, USHORT>, std::wstring> g_mfg;

HidColl MakeColl(USHORT vid, USHORT pid, int iface, USHORT page, USHORT usage, USHORT inLen, USHORT outLen) {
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

}  // namespace

// Mock HID transport symbols used by misc_mice.cpp and keychron_kbd.cpp.
std::vector<HidColl> EnumHid() { return {}; }
bool HidDev::Open(const HidColl& c) { c_ = c; h_ = (HANDLE)1; overlapped_ = true; return true; }
bool HidDev::OpenReadOnly(const HidColl& c) { return Open(c); }
bool HidDev::OpenFeatureOnly(const HidColl& c) { c_ = c; h_ = (HANDLE)1; overlapped_ = false; return true; }
void HidDev::Close() { h_ = INVALID_HANDLE_VALUE; }
void HidDev::Flush() {}
bool HidDev::Write(const std::vector<BYTE>& data, int) { g_writes.push_back(data); return true; }
int HidDev::Read(std::vector<BYTE>& buf, int) {
    if (g_nextRead.empty()) return -1;
    buf = g_nextRead;
    g_nextRead.clear();
    return (int)buf.size();
}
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

int main() {
    SetEnvironmentVariableW(L"WB_TEST_MODE", L"1");

    // 1. Live packet from Nullify N1 receiver (249A:5C2F):
    //    00-10-00-01-0B-54-33-31-35-85-01-15-01-00-0E-01-...-98
    //    (HidDev::Read strips leading 0x00 report id -> r[0]=0x10, r[4..7]="T315", r[12]=0, r[13]=0x0E=14%, r[14]=1, r[31]=0x98)
    {
        g_prod.clear();
        g_mfg.clear();
        g_writes.clear();
        g_prod[{ 0x249A, 0x5C2F }] = L"Wireless-Receiver";
        g_nextRead = {
            0x10, 0x00, 0x01, 0x0B, 'T', '3', '1', '5', 0x85, 0x01, 0x15, 0x01, 0x00, 0x0E, 0x01, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x98
        };
        PollContext ctx;
        ctx.colls = { MakeColl(0x249A, 0x5C2F, 2, 0xFF01, 0x0010, 33, 33) };
        PollMiscMice(ctx);
        assert(ctx.out.size() == 1);
        assert(ctx.out[0].name == L"Nullify N1");
        assert(ctx.out[0].percent == 14);
        assert(!ctx.out[0].charging);
        assert(ctx.out[0].connected);
        assert(ctx.out[0].graceSec == 1800);
        assert(ctx.IsClaimed(0x249A, 0x5C2F));
    }

    // 1b. Nullify N1 on dock/charger (r[12]=1, r[13]=100, r[14]=1 -> suppress fake 100%, checksum 0xEF).
    {
        g_prod.clear();
        g_mfg.clear();
        g_writes.clear();
        g_prod[{ 0x249A, 0x5C2F }] = L"Wireless-Receiver";
        g_nextRead = {
            0x10, 0x00, 0x01, 0x0B, 'T', '3', '1', '5', 0x85, 0x01, 0x15, 0x01, 0x01, 0x64, 0x01, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xEF
        };
        PollContext ctx;
        ctx.colls = { MakeColl(0x249A, 0x5C2F, 2, 0xFF01, 0x0010, 33, 33) };
        PollMiscMice(ctx);
        assert(ctx.out.size() == 1);
        assert(ctx.out[0].charging);
        assert(ctx.out[0].percent == -1);
        assert(ctx.out[0].connected);
        assert(!ctx.out[0].asleep);
        assert(!ctx.out[0].detail.empty());
    }

    // 1c. Nullify N1 asleep with dongle-cached battery (r[12]=0, r[13]=4, r[14]=0 -> 4% asleep, checksum 0x8D).
    {
        g_prod.clear();
        g_mfg.clear();
        g_writes.clear();
        g_prod[{ 0x249A, 0x5C2F }] = L"Wireless-Receiver";
        g_nextRead = {
            0x10, 0x00, 0x01, 0x0B, 'T', '3', '1', '5', 0x85, 0x01, 0x15, 0x01, 0x00, 0x04, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x8D
        };
        PollContext ctx;
        ctx.colls = { MakeColl(0x249A, 0x5C2F, 2, 0xFF01, 0x0010, 33, 33) };
        PollMiscMice(ctx);
        assert(ctx.out.size() == 1);
        assert(ctx.out[0].connected);
        assert(ctx.out[0].asleep);
        assert(ctx.out[0].percent == 4);
        assert(!ctx.out[0].charging);
    }

    // 2. Keychron K5 SE (05AC:024F) on USB-C cable without cached BT value -> shows USB charging.
    {
        g_prod.clear();
        g_mfg.clear();
        g_prod[{ 0x05AC, 0x024F }] = L"Keychron K5 SE";
        g_mfg[{ 0x05AC, 0x024F }] = L"Keychron";
        PollContext ctx;
        ctx.colls = {
            MakeColl(0x05AC, 0x024F, 0, 0x0001, 0x0006, 9, 2),
            MakeColl(0x05AC, 0x024F, 1, 0x0001, 0x0002, 5, 0)  // mousekeys collection too!
        };
        PollKeychronKeyboards(ctx);
        assert(ctx.out.size() == 1);
        assert(ctx.out[0].name == L"Keychron K5 SE");
        assert(ctx.out[0].kind == DeviceKind::Keyboard);
        assert(ctx.out[0].charging);
        assert(ctx.out[0].levelText == L"USB");
        assert(ctx.IsClaimed(0x05AC, 0x024F));
    }

    // 3. Keychron K5 SE simultaneously on Bluetooth (82%) + USB-C cable -> bridged into ONE entry with charging=true & 82%.
    {
        g_prod.clear();
        g_mfg.clear();
        g_prod[{ 0x05AC, 0x024F }] = L"Keychron K5 SE";
        g_mfg[{ 0x05AC, 0x024F }] = L"Keychron";
        PollContext ctx;
        DeviceStatus bt;
        bt.key = L"bt:{1234}";
        bt.name = L"Keychron K5 SE";
        bt.via = L"Bluetooth";
        bt.kind = DeviceKind::Other;  // simulate KindFromCollections getting confused by mousekeys 0x02
        bt.percent = 82;
        ctx.out.push_back(bt);
        ctx.colls = { MakeColl(0x05AC, 0x024F, 0, 0x0001, 0x0006, 9, 2) };
        PollKeychronKeyboards(ctx);
        assert(ctx.out.size() == 1);
        assert(ctx.out[0].kind == DeviceKind::Keyboard);
        assert(ctx.out[0].percent == 82);
        assert(ctx.out[0].charging);
        assert(ctx.out[0].via == L"Bluetooth + USB-C");
        assert(ctx.IsClaimed(0x05AC, 0x024F));
    }

    // 4. Keychron K5 SE switched back to pure USB-C after BT session -> recalls cached 82% + charging=true.
    {
        PollContext ctx;
        ctx.colls = { MakeColl(0x05AC, 0x024F, 0, 0x0001, 0x0006, 9, 2) };
        PollKeychronKeyboards(ctx);
        assert(ctx.out.size() == 1);
        assert(ctx.out[0].percent == 82);
        assert(ctx.out[0].charging);
        assert(ctx.out[0].via == L"USB-C кабель");
    }

    // 5. Dark Project HS5 (10D6:B011) dongle alone -> "Dark Project HS5", percent == -1, levelText == "2.4G".
    {
        g_prod.clear();
        g_mfg.clear();
        g_prod[{ 0x10D6, 0xB011 }] = L"HS5";
        g_mfg[{ 0x10D6, 0xB011 }] = L"Actions";
        PollContext ctx;
        ctx.colls = { MakeColl(0x10D6, 0xB011, 0, 0xFF90, 0x0001, 64, 64) };
        PollActionsHeadset(ctx);
        assert(ctx.out.size() == 1);
        assert(ctx.out[0].name == L"Dark Project HS5");
        assert(ctx.out[0].kind == DeviceKind::Headset);
        assert(ctx.out[0].percent == -1);
        assert(ctx.out[0].levelText == L"2.4G");
        assert(ctx.IsClaimed(0x10D6, 0xB011));
    }

    // 6. Dark Project HS5 simultaneously on Bluetooth (75%) + 2.4 GHz dongle -> merged into ONE entry.
    {
        g_prod.clear();
        g_mfg.clear();
        g_prod[{ 0x10D6, 0xB011 }] = L"HS5";
        PollContext ctx;
        DeviceStatus bt;
        bt.key = L"bt:{hs5}";
        bt.name = L"HS5";
        bt.via = L"Bluetooth";
        bt.kind = DeviceKind::Headset;
        bt.percent = 75;
        ctx.out.push_back(bt);
        ctx.colls = { MakeColl(0x10D6, 0xB011, 0, 0xFF90, 0x0001, 64, 64) };
        PollActionsHeadset(ctx);
        assert(ctx.out.size() == 1);
        assert(ctx.out[0].name == L"Dark Project HS5");
        assert(ctx.out[0].percent == 75);
        assert(ctx.out[0].via == L"2.4 GHz + Bluetooth");
        assert(ctx.IsClaimed(0x10D6, 0xB011));
    }

    std::puts("Nullify N1, Keychron K5 SE, and Dark Project HS5 tests passed.");
    return 0;
}
