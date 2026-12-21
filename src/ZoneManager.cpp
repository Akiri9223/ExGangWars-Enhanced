#include "ZoneManager.h"

#include "Config.h"
#include "Log.h"
#include "OriginalWar.h"

#include "CTimer.h"
#include "enums/eGangID.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace exgw
{

namespace
{
std::string ReadZoneLabel(const char* value, size_t maxLength = 8)
{
    size_t length = 0;
    while (length < maxLength && value[length] != '\0')
        ++length;

    std::string result(value, length);
    while (!result.empty() && (result.back() == ' ' || result.back() == '\t'))
        result.pop_back();
    while (!result.empty() && (result.front() == ' ' || result.front() == '\t'))
        result.erase(result.begin());
    return result;
}

std::string UpperAscii(std::string value)
{
    for (char& ch : value)
        ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return value;
}

int16_t ZoneValue(int value)
{
    return static_cast<int16_t>(value);
}

// The 53 standard Los Santos CJ-war territories plus the four Varrios Los
// Aztecas mission areas in El Corona/Little Mexico (which can be temporarily
// GSF-controlled during the story). The remaining 12 native GangStrength zones
// are the San Fierro Rifa/Triads/Da Nang areas. Those 12 keep their native gang
// data, but are only included by Enhanced (and by the CJ-war hooks) when
// explicitly listed in [EnhancedZones].
bool IsVanillaCJWarZoneLabel(const std::string& label)
{
    static constexpr std::array<std::string_view, 57> kVanillaCJWarZones = {
        "CHC1A", "CHC1B", "CHC2A", "CHC2B", "CHC3", "CHC4A", "CHC4B",
        "EBE1", "EBE2A", "EBE2B", "EBE3C",
        "ELS1A", "ELS1B", "ELS2", "ELS3A", "ELS3B", "ELS4",
        "GAN1", "GAN2",
        "GLN1", "GLN2A",
        "IWD1", "IWD2", "IWD3A", "IWD3B", "IWD4", "IWD5",
        "JEF1A", "JEF1B", "JEF2", "JEF3B", "JEF3C",
        "LFL1A", "LFL1B",
        "LIND1A", "LIND1B", "LIND2A", "LIND2B", "LIND3",
        "ELCO1", "ELCO2", "LMEX1A", "LMEX1B",
        "PLS",
        "SMB1", "SMB2",
        "SUN1", "SUN3A", "SUN3B", "SUN3C", "SUN4",
        "VERO1", "VERO2", "VERO3", "VERO4A", "VERO4B",
        "VIN2",
    };

    const std::string_view view(label);
    return std::any_of(kVanillaCJWarZones.begin(), kVanillaCJWarZones.end(),
        [view](std::string_view zone) { return zone == view; });
}
} // namespace

ZoneManager& ZoneManager::Get()
{
    static ZoneManager instance;
    return instance;
}

uint64_t ZoneManager::ComputeFingerprint() const
{
    uint64_t hash = 1469598103934665603ull;
    auto mix = [&hash](const void* data, size_t size) {
        const auto* bytes = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < size; ++i)
        {
            hash ^= bytes[i];
            hash *= 1099511628211ull;
        }
    };

    const int capacity = GetZoneArrayCapacity();
    const int16_t navCount = static_cast<int16_t>(
        std::clamp<int>(TotalNavigationZones, 0, capacity));
    const int16_t infoCount = static_cast<int16_t>(
        std::clamp<int>(TotalZoneInfos, 0, capacity));
    mix(&navCount, sizeof(navCount));
    mix(&infoCount, sizeof(infoCount));

    for (int i = 0; i < navCount; ++i)
    {
        const RawZone& zone = NavigationZones[i];
        mix(zone.infoLabel, sizeof(zone.infoLabel));
        mix(zone.textLabel, sizeof(zone.textLabel));
        mix(&zone.x1, sizeof(zone.x1));
        mix(&zone.x2, sizeof(zone.x2));
        mix(&zone.y1, sizeof(zone.y1));
        mix(&zone.y2, sizeof(zone.y2));
        mix(&zone.z1, sizeof(zone.z1));
        mix(&zone.z2, sizeof(zone.z2));
        mix(&zone.zoneInfoIndex, sizeof(zone.zoneInfoIndex));
        mix(&zone.type, sizeof(zone.type));
    }
    return hash;
}

bool ZoneManager::Scan(const char* reason, bool force)
{
    RefreshZoneArrayPointers();
    const int zoneCapacity = GetZoneArrayCapacity();

    if (TotalNavigationZones <= 0 || NavigationZones == nullptr ||
        TotalZoneInfos < 0 || ZoneInfos == nullptr)
    {
        return false;
    }

    Log("Zone arrays resolved: navigation=%p zoneinfo=%p capacity=%d",
        static_cast<void*>(NavigationZones), static_cast<void*>(ZoneInfos), zoneCapacity);

    const uint64_t fingerprint = ComputeFingerprint();
    if (!force && m_ready && fingerprint == m_lastFingerprint)
    {
        m_pendingRescan = false;
        return false;
    }

    Log("Zone scan started (%s, navigation=%d, zoneinfo=%d, mapzones=%d, capacity=%d)",
        reason ? reason : "unspecified", TotalNavigationZones, TotalZoneInfos, TotalMapZones,
        zoneCapacity);

    bool modified = false;
    BuildZones(modified);
    m_lastFingerprint = ComputeFingerprint();
    m_pendingRescan = false;
    m_ready = true;
    ++m_generation;

    LogSummary();

    if (OriginalWar::IsInstallSupported() &&
        (modified || (force && !OriginalWar::IsCJWarActive())))
    {
        OriginalWar::RefreshMapColours();
        OriginalWar::RefreshTerritoryStats();
    }

    return true;
}

void ZoneManager::RequestRescan(const char* reason)
{
    m_pendingRescan = true;
    m_pendingReason = reason ? reason : "unspecified";
}

void ZoneManager::BuildZones(bool& modified)
{
    m_zones.clear();
    m_byStableId.clear();
    m_labelUseCount.clear();
    m_labelOrdinal.clear();
    m_knownInfoIndexes.clear();
    m_enabledInfoIndexes.clear();

    const int capacity = GetZoneArrayCapacity();
    const int navCount = std::clamp<int>(TotalNavigationZones, 0, capacity);
    const int infoCount = std::clamp<int>(TotalZoneInfos, 0, capacity);

    struct PendingZone
    {
        int runtimeIndex = -1;
        std::string label;
        std::string textLabel;
        std::string baseId;
    };

    std::vector<PendingZone> pending;
    std::unordered_map<int, int> infoUseCount;

    for (int i = 1; i < navCount; ++i)
    {
        const RawZone& zone = NavigationZones[i];
        if (zone.type > 1)
            continue;

        const std::string label = ReadZoneLabel(zone.infoLabel);
        const std::string textLabel = ReadZoneLabel(zone.textLabel);
        std::string baseId = label.empty() ? textLabel : label;
        if (baseId.empty())
            continue;

        baseId = UpperAscii(baseId);
        pending.push_back({ i, label, textLabel, baseId });
        ++m_labelUseCount[baseId];
        infoUseCount[zone.zoneInfoIndex]++;
    }

    for (const auto& item : pending)
    {
        EnhancedZone zone;
        zone.runtimeIndex = item.runtimeIndex;
        zone.label = item.label;
        zone.textLabel = item.textLabel;
        zone.zoneInfoIndex = NavigationZones[item.runtimeIndex].zoneInfoIndex;

        const int totalWithBase = m_labelUseCount[item.baseId];
        const int ordinal = ++m_labelOrdinal[item.baseId];
        zone.stableId = MakeStableId(item.baseId, ordinal, totalWithBase);

        const int16_t originalInfoIndex = zone.zoneInfoIndex;
        if (originalInfoIndex < 0 || originalInfoIndex >= infoCount)
        {
            Log("ERROR zone[%d] label=%s text=%s has invalid ZoneInfo index %d",
                zone.runtimeIndex, zone.label.c_str(), zone.textLabel.c_str(), zone.zoneInfoIndex);
            m_zones.push_back(std::move(zone));
            continue;
        }

        const auto& config = ConfigManager::Get();
        const bool whitelisted = config.IsZoneWhitelisted(zone.label, zone.textLabel, zone.stableId);
        // Only the vanilla 53 CJ-war territories are automatically part of the
        // original group. San Fierro / Aztecas ambient-gang zones need INI.
        const bool originalGangTerritory = IsVanillaCJWarZoneLabel(zone.label);
        zone.isOriginalGangTerritory = originalGangTerritory;

        bool enabled = whitelisted || (originalGangTerritory && config.enableOriginalGangZones);
        if (enabled)
        {
            const bool shared = infoUseCount[originalInfoIndex] > 1;
            zone.infoUnique = EnsureUniqueZoneInfo(zone, shared);
            if (zone.infoUnique)
            {
                zone.isGangTerritory = true;
                InitializeOwnership(zone, modified);
                ApplyConfiguredStrength(zone, modified);
            }
            else
            {
                zone.isGangTerritory = false;
                zone.initialized = ZoneInfos[zone.zoneInfoIndex].HasAnyGangStrength();
                if (zone.initialized)
                {
                    zone.ownerGang = FindOwner(ZoneInfos[zone.zoneInfoIndex]);
                    if (zone.ownerGang >= 0)
                        zone.gangStrength = ZoneInfos[zone.zoneInfoIndex].gangStrength[zone.ownerGang];
                }
            }
        }

        // Read bounds after possible info changes. Zone indices do not move.
        const RawZone& raw = NavigationZones[item.runtimeIndex];
        zone.x1 = raw.x1;
        zone.y1 = raw.y1;
        zone.z1 = raw.z1;
        zone.x2 = raw.x2;
        zone.y2 = raw.y2;
        zone.z2 = raw.z2;

        m_byStableId[zone.stableId] = static_cast<int>(m_zones.size());
        m_zones.push_back(std::move(zone));

        const EnhancedZone& stored = m_zones.back();
        m_knownInfoIndexes.insert(stored.zoneInfoIndex);
        if (stored.isGangTerritory)
            m_enabledInfoIndexes.insert(stored.zoneInfoIndex);
    }
}

std::string ZoneManager::MakeStableId(const std::string& base, int ordinal, int totalWithBase) const
{
    if (totalWithBase <= 1)
        return base;
    return base + "#" + std::to_string(ordinal);
}

bool ZoneManager::EnsureUniqueZoneInfo(EnhancedZone& zone, bool originalInfoShared)
{
    if (!originalInfoShared)
    {
        zone.infoUnique = true;
        return true;
    }

    const int oldInfoIndex = zone.zoneInfoIndex;
    const int capacity = GetZoneArrayCapacity();
    if (oldInfoIndex < 0 || oldInfoIndex >= capacity)
        return false;

    if (TotalZoneInfos >= capacity)
    {
        Log("WARNING zone[%d] label=%s text=%s shares ZoneInfo %d and the %d-slot ZoneInfo array is full; "
            "the zone is excluded from Enhanced wars to avoid corrupting another territory",
            zone.runtimeIndex, zone.label.c_str(), zone.textLabel.c_str(), oldInfoIndex, capacity);
        return false;
    }

    const int newInfoIndex = TotalZoneInfos;
    ZoneInfos[newInfoIndex] = ZoneInfos[oldInfoIndex];
    TotalZoneInfos = static_cast<int16_t>(TotalZoneInfos + 1);
    NavigationZones[zone.runtimeIndex].zoneInfoIndex = static_cast<uint16_t>(newInfoIndex);
    zone.zoneInfoIndex = newInfoIndex;

    Log("ZoneInfo de-shared: zone[%d] %s (%s) moved from ZoneInfo %d to independent ZoneInfo %d",
        zone.runtimeIndex, zone.label.c_str(), zone.textLabel.c_str(), oldInfoIndex, newInfoIndex);
    return true;
}

int ZoneManager::FindOwner(const RawZoneInfo& info) const
{
    int owner = -1;
    int best = -1;
    for (int gang = 0; gang < kNumGangs; ++gang)
    {
        if (info.gangStrength[gang] > best)
        {
            best = info.gangStrength[gang];
            owner = gang;
        }
    }
    return owner;
}

void ZoneManager::InitializeOwnership(EnhancedZone& zone, bool& modified)
{
    RawZoneInfo& info = ZoneInfos[zone.zoneInfoIndex];
    zone.initialized = info.HasAnyGangStrength();

    if (!zone.initialized)
    {
        const auto& config = ConfigManager::Get();
        int strength = config.GetZoneStrength(zone.label, zone.textLabel, zone.stableId, 100);
        strength = std::clamp(strength, 1, 255);

        for (auto& density : info.gangStrength)
            density = 0;
        info.gangStrength[GANG_GROVE] = static_cast<uint8_t>(strength);

        zone.ownerGang = GANG_GROVE;
        zone.gangStrength = strength;
        zone.initialized = true;
        modified = true;

        Log("Territory initialized: runtime=%d label=%s text=%s ZoneInfo=%d owner=GROVE(%d) strength=%d",
            zone.runtimeIndex, zone.label.c_str(), zone.textLabel.c_str(),
            zone.zoneInfoIndex, GANG_GROVE, strength);
        return;
    }

    zone.ownerGang = FindOwner(info);
    if (zone.ownerGang >= 0)
        zone.gangStrength = info.gangStrength[zone.ownerGang];

    // A territory that already has data came from a save (or from the map
    // mod). Ownership is never reset to Grove here.
    Log("Territory restored: runtime=%d label=%s text=%s ZoneInfo=%d owner=%d strength=%d",
        zone.runtimeIndex, zone.label.c_str(), zone.textLabel.c_str(),
        zone.zoneInfoIndex, zone.ownerGang, zone.gangStrength);
}

void ZoneManager::ApplyConfiguredStrength(EnhancedZone& zone, bool& modified)
{
    if (!zone.isGangTerritory || zone.ownerGang < 0)
        return;

    const auto& config = ConfigManager::Get();
    const int configured = config.GetZoneStrength(zone.label, zone.textLabel, zone.stableId, -1);
    if (configured < 0)
        return;

    RawZoneInfo& info = ZoneInfos[zone.zoneInfoIndex];
    int nonZero = 0;
    int onlyGang = -1;
    for (int gang = 0; gang < kNumGangs; ++gang)
    {
        if (info.gangStrength[gang] != 0)
        {
            ++nonZero;
            onlyGang = gang;
        }
    }

    if (nonZero > 1)
    {
        // Do not collapse original multi-gang influence just because an
        // optional strength entry exists. A dynamic war will normalize it
        // when ownership actually changes.
        Log("WARNING zone[%d] %s has %d gangs with influence; configured strength %d is not applied "
            "until the territory changes owner",
            zone.runtimeIndex, zone.label.c_str(), nonZero, configured);
        return;
    }

    if (onlyGang >= 0 && info.gangStrength[onlyGang] != static_cast<uint8_t>(configured))
    {
        info.gangStrength[onlyGang] = static_cast<uint8_t>(std::clamp(configured, 1, 255));
        zone.ownerGang = onlyGang;
        zone.gangStrength = info.gangStrength[onlyGang];
        modified = true;
        Log("ZoneStrength applied: runtime=%d label=%s owner=%d strength=%d",
            zone.runtimeIndex, zone.label.c_str(), zone.ownerGang, zone.gangStrength);
    }
}

bool ZoneManager::IsPointInsideZone(const EnhancedZone& zone, const CVector& point, float tolerance) const
{
    return point.x >= static_cast<float>(zone.x1) - tolerance &&
           point.x <= static_cast<float>(zone.x2) + tolerance &&
           point.y >= static_cast<float>(zone.y1) - tolerance &&
           point.y <= static_cast<float>(zone.y2) + tolerance &&
           point.z >= static_cast<float>(zone.z1) - tolerance &&
           point.z <= static_cast<float>(zone.z2) + tolerance;
}

int ZoneManager::FindZoneAtPosition(const CVector& position) const
{
    int bestIndex = -1;
    float bestArea = std::numeric_limits<float>::max();

    for (size_t i = 0; i < m_zones.size(); ++i)
    {
        const auto& zone = m_zones[i];
        if (!IsPointInsideZone(zone, position))
            continue;

        const float width = static_cast<float>(zone.x2 - zone.x1);
        const float height = static_cast<float>(zone.y2 - zone.y1);
        const float area = width * height;
        if (area < bestArea)
        {
            bestArea = area;
            bestIndex = static_cast<int>(i);
        }
    }
    return bestIndex;
}

EnhancedZone* ZoneManager::GetByRuntimeIndex(int runtimeIndex)
{
    const int index = MapRuntimeToVectorIndex(runtimeIndex);
    return index >= 0 ? &m_zones[index] : nullptr;
}

const EnhancedZone* ZoneManager::GetByRuntimeIndex(int runtimeIndex) const
{
    const int index = MapRuntimeToVectorIndex(runtimeIndex);
    return index >= 0 ? &m_zones[index] : nullptr;
}

int ZoneManager::MapRuntimeToVectorIndex(int runtimeIndex) const
{
    if (runtimeIndex < 0)
        return -1;
    for (size_t i = 0; i < m_zones.size(); ++i)
    {
        if (m_zones[i].runtimeIndex == runtimeIndex)
            return static_cast<int>(i);
    }
    return -1;
}

EnhancedZone* ZoneManager::GetByZoneInfoIndex(int zoneInfoIndex)
{
    for (auto& zone : m_zones)
    {
        if (zone.zoneInfoIndex == zoneInfoIndex)
            return &zone;
    }
    return nullptr;
}

bool ZoneManager::IsKnownInfoIndex(int infoIndex) const
{
    return m_knownInfoIndexes.contains(infoIndex);
}

bool ZoneManager::IsEnabledInfoIndex(int infoIndex) const
{
    return m_enabledInfoIndexes.contains(infoIndex);
}

bool ZoneManager::SetZoneOwner(int runtimeIndex, int newOwnerGang, int strength, bool refreshColors)
{
    EnhancedZone* zone = GetByRuntimeIndex(runtimeIndex);
    if (!zone || !zone->isGangTerritory || !zone->infoUnique)
        return false;
    if (newOwnerGang < 0 || newOwnerGang >= kNumGangs)
        return false;

    RawZoneInfo& info = ZoneInfos[zone->zoneInfoIndex];

    int finalStrength = strength;
    if (finalStrength <= 0)
        finalStrength = zone->gangStrength;
    if (finalStrength <= 0)
        finalStrength = ConfigManager::Get().GetZoneStrength(
            zone->label, zone->textLabel, zone->stableId, 100);
    finalStrength = std::clamp(finalStrength, 1, 255);

    const int oldOwner = zone->ownerGang;
    for (auto& density : info.gangStrength)
        density = 0;
    info.gangStrength[newOwnerGang] = static_cast<uint8_t>(finalStrength);

    zone->ownerGang = newOwnerGang;
    zone->gangStrength = finalStrength;
    zone->initialized = true;

    Log("Territory ownership updated: runtime=%d label=%s ZoneInfo=%d %d -> %d strength=%d",
        zone->runtimeIndex, zone->label.c_str(), zone->zoneInfoIndex,
        oldOwner, newOwnerGang, finalStrength);

    if (OriginalWar::IsInstallSupported())
    {
        OriginalWar::RefreshTerritoryStats();
        if (refreshColors)
            OriginalWar::RefreshMapColours();
    }

    return true;
}

void ZoneManager::SyncOwnershipFromEngine()
{
    if (!m_ready)
        return;

    // Original CJ wars and some map scripts can change ZoneInfo densities
    // directly. Refresh our cached owner/strength without rebuilding the
    // adjacency cache. This is what lets CJ wars and Enhanced wars share the
    // same final ownership data.
    for (auto& zone : m_zones)
    {
        if (!zone.isGangTerritory || !zone.infoUnique)
            continue;
        if (zone.zoneInfoIndex < 0 || zone.zoneInfoIndex >= TotalZoneInfos)
            continue;

        const RawZoneInfo& info = ZoneInfos[zone.zoneInfoIndex];
        const bool initialized = info.HasAnyGangStrength();
        const int owner = initialized ? FindOwner(info) : -1;
        const int strength = owner >= 0 ? info.gangStrength[owner] : 0;

        if (owner != zone.ownerGang || strength != zone.gangStrength || initialized != zone.initialized)
        {
            Log("Ownership synchronized from game data: runtime=%d label=%s ZoneInfo=%d oldOwner=%d "
                "newOwner=%d oldStrength=%d newStrength=%d",
                zone.runtimeIndex, zone.label.c_str(), zone.zoneInfoIndex,
                zone.ownerGang, owner, zone.gangStrength, strength);

            zone.initialized = initialized;
            zone.ownerGang = owner;
            zone.gangStrength = strength;
        }
    }
}

int ZoneManager::GetEnhancedTerritoryCount() const
{
    int count = 0;
    for (const auto& zone : m_zones)
    {
        if (zone.isGangTerritory)
            ++count;
    }
    return count;
}

int ZoneManager::GetValidDynamicCandidateCount() const
{
    int count = 0;
    for (const auto& zone : m_zones)
    {
        if (zone.isGangTerritory && zone.infoUnique && zone.ownerGang >= 0 &&
            ConfigManager::Get().IsGangAllowedAsDynamicParticipant(zone.ownerGang))
        {
            ++count;
        }
    }
    return count;
}

void ZoneManager::LogSummary() const
{
    int originalCount = 0;
    int enhancedCount = 0;
    for (const auto& zone : m_zones)
    {
        if (zone.isOriginalGangTerritory)
            ++originalCount;
        if (zone.isGangTerritory)
            ++enhancedCount;
    }

    Log("Zone scan completed: navigation=%d, mapped=%zu, vanillaCJWar=%d, enhancedTerritories=%d, "
        "zoneinfos=%d",
        TotalNavigationZones, m_zones.size(), originalCount, enhancedCount, TotalZoneInfos);

    if (!ConfigManager::Get().logZoneDetails)
        return;

    for (const auto& zone : m_zones)
    {
        Log("Zone[%d] id=%s label=%s text=%s info=%d type=%d bounds=(%d,%d,%d)-(%d,%d,%d) "
            "original=%d enhanced=%d owner=%d strength=%d nodeInfoUnique=%d",
            zone.runtimeIndex, zone.stableId.c_str(), zone.label.c_str(), zone.textLabel.c_str(),
            zone.zoneInfoIndex, NavigationZones[zone.runtimeIndex].type,
            zone.x1, zone.y1, zone.z1, zone.x2, zone.y2, zone.z2,
            zone.isOriginalGangTerritory ? 1 : 0, zone.isGangTerritory ? 1 : 0,
            zone.ownerGang, zone.gangStrength, zone.infoUnique ? 1 : 0);
    }
}

} // namespace exgw
