#pragma once
#include <string>
#include <utility>
#include <vector>

struct BatteryStats {
    double drainPerHour = 0.0;   // > 0 discharging, < 0 charging, 0 insufficient data
    int estMinutesLeft = -1;     // minutes to 0% (discharge) or 100% (charge), -1 if unknown
    int samplesCount = 0;
    int sessionMinutes = 0;
    std::vector<int> history;    // up to 24 recent percentage points for sparkline
    std::wstring summaryText;    // human-readable Russian summary
};

namespace analytics {
void Init();
void Record(const std::wstring& key, int percent, bool charging);
BatteryStats Compute(const std::wstring& key, int currentPct, bool charging);
BatteryStats ComputeFromSamples(const std::vector<std::pair<long long, int>>& sessionPts, long long nowTs,
                                int currentPct, bool charging);
}
