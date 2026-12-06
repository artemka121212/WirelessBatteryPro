#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include "devices.h"

struct FlyoutCard {
    std::wstring key;
    std::wstring name;
    std::wstring via;
    DeviceKind kind = DeviceKind::Other;
    int percent = -1;
    std::wstring levelText;
    std::wstring detail;
    std::wstring analyticsText;
    std::vector<int> history;
    bool charging = false;
    bool asleep = false;
    bool low = false;
    bool showBluetoothHint = false;
    int millivolts = 0;
};

namespace flyout {

constexpr UINT kActionRefresh = 1;
constexpr UINT kActionSettings = 2;
constexpr UINT kActionBluetooth = 3;
constexpr UINT kActionCardMenu = 4;

void Init(HINSTANCE inst, HWND notifyWnd, UINT actionMsg);
void Destroy();
bool Visible();
ULONGLONG LastClosedAt();
void Update(const std::vector<FlyoutCard>& cards, bool lightTheme, int lowThreshold, ULONGLONG lastPollTick = 0);
void Toggle(POINT anchorScreenPt, const std::vector<FlyoutCard>& cards, bool lightTheme, int lowThreshold, ULONGLONG lastPollTick = 0);
void Hide();

}  // namespace flyout
