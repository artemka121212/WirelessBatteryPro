#include "analytics.h"
#include "platform_compat.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <deque>
#include <map>

namespace {

struct Sample {
    long long ts = 0;
    int pct = 0;
    bool charging = false;
};

constexpr size_t kMaxStoredSamples = 2000;
constexpr size_t kCompactionThreshold = 2500;
constexpr size_t kMaxPerDeviceMemory = 128;
constexpr long long kMinSampleIntervalSec = 300;  // 5 min
constexpr long long kSessionGapSec = 2700;        // 45 min PC sleep / device off breaks session
constexpr long long kSessionWindowSec = 6 * 3600; // max 6 h lookback per session

SRWLOCK g_mu = SRWLOCK_INIT;
struct SrwAutoLock {
    SRWLOCK& lock;
    explicit SrwAutoLock(SRWLOCK& l) : lock(l) { AcquireSRWLockExclusive(&lock); }
    ~SrwAutoLock() { ReleaseSRWLockExclusive(&lock); }
    SrwAutoLock(const SrwAutoLock&) = delete;
    SrwAutoLock& operator=(const SrwAutoLock&) = delete;
};
bool g_inited = false;
std::wstring g_filePath;
size_t g_fileLineCount = 0;
std::map<std::wstring, std::deque<Sample>> g_history;

std::wstring SanitizeKey(const std::wstring& key) {
    std::wstring out = key;
    for (wchar_t& ch : out) {
        if (ch == L'\t' || ch == L'\r' || ch == L'\n') ch = L'_';
    }
    return out;
}

std::wstring ExeDir() {
    wchar_t buf[MAX_PATH] = {};
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (!n || n >= MAX_PATH) return L".";
    std::wstring s(buf, n);
    size_t pos = s.find_last_of(L"\\/");
    return pos == std::wstring::npos ? L"." : s.substr(0, pos);
}

void EnsureDataDir(const std::wstring& dir) {
    CreateDirectoryW(dir.c_str(), nullptr);
}

void RewriteHistoryFileLocked() {
    if (g_filePath.empty()) return;
    struct Row {
        long long ts;
        std::wstring key;
        int pct;
        bool charging;
    };
    std::vector<Row> rows;
    for (const auto& [k, dq] : g_history) {
        for (const auto& s : dq) rows.push_back({ s.ts, k, s.pct, s.charging });
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.ts < b.ts; });
    if (rows.size() > kMaxStoredSamples) {
        rows.erase(rows.begin(), rows.begin() + (rows.size() - kMaxStoredSamples));
    }
    std::wstring tmpPath = g_filePath + L".tmp";
    FILE* f = _wfopen(tmpPath.c_str(), L"wb");
    if (!f) return;
    for (const auto& r : rows) {
        std::string line = std::to_string(r.ts) + "\t" + WideToUtf8(r.key) + "\t" +
                           std::to_string(r.pct) + "\t" + (r.charging ? "1" : "0") + "\n";
        fwrite(line.data(), 1, line.size(), f);
    }
    fclose(f);
    MoveFileExW(tmpPath.c_str(), g_filePath.c_str(), MOVEFILE_REPLACE_EXISTING);
    g_fileLineCount = rows.size();
}

void LoadHistoryLocked() {
    FILE* f = _wfopen(g_filePath.c_str(), L"rb");
    if (!f) return;
    std::vector<std::pair<std::wstring, Sample>> loaded;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        long long ts = 0;
        char keyBuf[256] = {};
        int pct = -1, chg = 0;
        if (sscanf(line, "%lld\t%255[^\t]\t%d\t%d", &ts, keyBuf, &pct, &chg) == 4) {
            if (pct >= 0 && pct <= 100 && ts > 0) {
                loaded.push_back({ Utf8ToWide(keyBuf), Sample{ ts, pct, chg != 0 } });
            }
        }
    }
    fclose(f);
    if (loaded.size() > kMaxStoredSamples) {
        loaded.erase(loaded.begin(), loaded.begin() + (loaded.size() - kMaxStoredSamples));
    }
    g_history.clear();
    for (const auto& item : loaded) {
        auto& dq = g_history[item.first];
        dq.push_back(item.second);
        while (dq.size() > kMaxPerDeviceMemory) dq.pop_front();
    }
    g_fileLineCount = loaded.size();
}

std::wstring FormatDurationRu(int minutes) {
    if (minutes < 1) return L"< 1 мин";
    if (minutes < 60) return L"~" + std::to_wstring(minutes) + L" мин";
    int hours = minutes / 60;
    int mins = minutes % 60;
    if (hours >= 48) {
        int days = hours / 24;
        int remH = hours % 24;
        return remH > 0 ? (L"~" + std::to_wstring(days) + L" д " + std::to_wstring(remH) + L" ч")
                        : (L"~" + std::to_wstring(days) + L" д");
    }
    if (mins == 0) return L"~" + std::to_wstring(hours) + L" ч";
    return L"~" + std::to_wstring(hours) + L" ч " + std::to_wstring(mins) + L" мин";
}

std::wstring FormatRate1(double v) {
    wchar_t buf[32];
    swprintf(buf, 32, L"%.1f", v);
    return buf;
}

}  // namespace

namespace analytics {

void Init() {
    SrwAutoLock lk(g_mu);
    if (g_inited) return;
    std::wstring dataDir = ExeDir() + L"\\data";
    EnsureDataDir(dataDir);
    g_filePath = dataDir + L"\\battery_history.tsv";
    LoadHistoryLocked();
    g_inited = true;
}

void Record(const std::wstring& key, int percent, bool charging) {
    if (percent < 0 || percent > 100 || key.empty()) return;
    SrwAutoLock lk(g_mu);
    if (!g_inited) {
        std::wstring dataDir = ExeDir() + L"\\data";
        EnsureDataDir(dataDir);
        g_filePath = dataDir + L"\\battery_history.tsv";
        LoadHistoryLocked();
        g_inited = true;
    }
    std::wstring sk = SanitizeKey(key);
    long long now = (long long)std::time(nullptr);
    auto& dq = g_history[sk];
    if (!dq.empty()) {
        const Sample& last = dq.back();
        if (last.pct == percent && last.charging == charging && (now - last.ts) < kMinSampleIntervalSec) {
            return;
        }
    }
    Sample s{ now, percent, charging };
    dq.push_back(s);
    while (dq.size() > kMaxPerDeviceMemory) dq.pop_front();

    if (!g_filePath.empty()) {
        FILE* f = _wfopen(g_filePath.c_str(), L"ab");
        if (f) {
            std::string line = std::to_string(s.ts) + "\t" + WideToUtf8(sk) + "\t" +
                               std::to_string(s.pct) + "\t" + (s.charging ? "1" : "0") + "\n";
            fwrite(line.data(), 1, line.size(), f);
            fclose(f);
            g_fileLineCount++;
        }
        if (g_fileLineCount >= kCompactionThreshold) {
            RewriteHistoryFileLocked();
        }
    }
}

BatteryStats ComputeFromSamples(const std::vector<std::pair<long long, int>>& sessionPts, long long nowTs,
                                int currentPct, bool charging) {
    BatteryStats bs;
    if (sessionPts.empty() || currentPct < 0 || currentPct > 100) return bs;

    size_t startIdx = 0;
    if (!charging && currentPct < 100) {
        while (startIdx + 1 < sessionPts.size() && sessionPts[startIdx].second == 100 &&
               sessionPts[startIdx + 1].second == 100) {
            startIdx++;
        }
    }

    const long long startTs = sessionPts[startIdx].first;
    const int startPct = sessionPts[startIdx].second;
    const long long dtSec = std::max(0LL, nowTs - startTs);
    bs.samplesCount = (int)(sessionPts.size() - startIdx);
    bs.sessionMinutes = (int)(dtSec / 60);

    // Compute OLS linear regression slope (%/hour) over active session points.
    size_t n = sessionPts.size() - startIdx;
    double slope = 0.0;
    double varT = 0.0;
    if (n >= 3) {
        double sumT = 0.0, sumP = 0.0;
        for (size_t i = startIdx; i < sessionPts.size(); i++) {
            double t = (double)(sessionPts[i].first - startTs) / 3600.0;
            sumT += t;
            sumP += (double)sessionPts[i].second;
        }
        double meanT = sumT / (double)n;
        double meanP = sumP / (double)n;
        double covTP = 0.0;
        for (size_t i = startIdx; i < sessionPts.size(); i++) {
            double dt = ((double)(sessionPts[i].first - startTs) / 3600.0) - meanT;
            double dp_ = (double)sessionPts[i].second - meanP;
            varT += dt * dt;
            covTP += dt * dp_;
        }
        if (varT > 1e-9) slope = covTP / varT;
    }

    if (!charging) {
        int dp = startPct - currentPct;
        if ((dtSec >= 600 && dp >= 1) || (dtSec >= 300 && dp >= 2)) {
            double endpointRate = (double)dp * 3600.0 / (double)dtSec;
            double rate = (n >= 3 && varT > 1e-9 && slope < -0.05) ? (-slope) : endpointRate;
            rate = std::clamp(rate, 0.1, 100.0);
            bs.drainPerHour = rate;
            bs.estMinutesLeft = (int)std::lround(((double)currentPct / rate) * 60.0);
            bs.summaryText = L"Разряд ~" + FormatRate1(rate) + L"%/ч • " + FormatDurationRu(bs.estMinutesLeft);
        } else if (dtSec >= 600 && dp <= 0) {
            bs.summaryText = L"Расход стабилен (" + FormatDurationRu(bs.sessionMinutes) + L")";
        } else {
            bs.summaryText = L"Сбор статистики разряда...";
        }
    } else {
        if (currentPct >= 100) {
            bs.summaryText = L"Полностью заряжено (100%)";
        } else {
            int gain = currentPct - startPct;
            if (dtSec >= 180 && gain >= 1) {
                double endpointRate = (double)gain * 3600.0 / (double)dtSec;
                double rate = (n >= 3 && varT > 1e-9 && slope > 0.1) ? slope : endpointRate;
                rate = std::clamp(rate, 0.5, 300.0);
                bs.drainPerHour = -rate;
                bs.estMinutesLeft = (int)std::lround(((double)(100 - currentPct) / rate) * 60.0);
                bs.summaryText = L"Зарядка ~" + FormatRate1(rate) + L"%/ч • " + FormatDurationRu(bs.estMinutesLeft) + L" до 100%";
            } else {
                bs.summaryText = L"Идёт зарядка • расчёт времени...";
            }
        }
    }

    return bs;
}

BatteryStats Compute(const std::wstring& key, int currentPct, bool charging) {
    BatteryStats bs;
    if (key.empty() || currentPct < 0 || currentPct > 100) {
        return bs;
    }

    SrwAutoLock lk(g_mu);
    std::wstring sk = SanitizeKey(key);
    auto it = g_history.find(sk);
    std::vector<Sample> samples;
    if (it != g_history.end()) {
        samples.assign(it->second.begin(), it->second.end());
    }
    long long now = (long long)std::time(nullptr);
    if (samples.empty() || samples.back().pct != currentPct || samples.back().charging != charging) {
        samples.push_back({ now, currentPct, charging });
    }

    // Build up to 24 recent points for sparkline.
    std::vector<int> history;
    size_t startHist = samples.size() > 24 ? samples.size() - 24 : 0;
    for (size_t i = startHist; i < samples.size(); i++) {
        history.push_back(samples[i].pct);
    }

    // Walk backward to find the start of the current continuous session.
    size_t sessionIdx = samples.size() - 1;
    while (sessionIdx > 0) {
        const Sample& cur = samples[sessionIdx];
        const Sample& prev = samples[sessionIdx - 1];
        if (prev.charging != charging) break;
        if (cur.ts - prev.ts > kSessionGapSec) break;
        if (now - prev.ts > kSessionWindowSec) break;
        // If discharging, a sudden jump upward (>2%) indicates an untracked recharge.
        if (!charging && cur.pct > prev.pct + 2) break;
        // If charging, a significant drop (>2%) indicates an untracked discharge.
        if (charging && cur.pct + 2 < prev.pct) break;
        sessionIdx--;
    }

    std::vector<std::pair<long long, int>> sessionPts;
    sessionPts.reserve(samples.size() - sessionIdx);
    for (size_t i = sessionIdx; i < samples.size(); i++) {
        sessionPts.push_back({ samples[i].ts, samples[i].pct });
    }

    bs = ComputeFromSamples(sessionPts, now, currentPct, charging);
    bs.samplesCount = (int)samples.size();
    bs.history = std::move(history);
    return bs;
}

}  // namespace analytics
