#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "CVector.h"
#include "GameTypes.h"

namespace exgw
{

struct EnhancedZone
{
    int runtimeIndex = -1;
    int zoneInfoIndex = -1;
    std::string label;
    std::string textLabel;
    std::string stableId;

    bool isGangTerritory = false;
    bool isOriginalGangTerritory = false;
    bool initialized = false;
    bool infoUnique = true;
    bool dynamicWarActive = false;

    int ownerGang = -1;
    int gangStrength = 0;

    int x1 = 0, y1 = 0, z1 = 0;
    int x2 = 0, y2 = 0, z2 = 0;
};

class ZoneManager
{
public:
    static ZoneManager& Get();

    // Scans all navigation zones and rebuilds the adjacency cache. Returns true
    // if the scan changed anything in memory or in the game's zone arrays.
    bool Scan(const char* reason, bool force = false);
    void RequestRescan(const char* reason);

    bool IsReady() const { return m_ready; }
    bool IsRescanPending() const { return m_pendingRescan; }
    const std::string& PendingReason() const { return m_pendingReason; }
    int Generation() const { return m_generation; }
    const std::vector<EnhancedZone>& Zones() const { return m_zones; }
    std::vector<EnhancedZone>& ZonesMutable() { return m_zones; }

    EnhancedZone* GetByRuntimeIndex(int runtimeIndex);
    const EnhancedZone* GetByRuntimeIndex(int runtimeIndex) const;
    EnhancedZone* GetByZoneInfoIndex(int zoneInfoIndex);

    // Used by the original CJ-war hooks: only known navigation-zone info
    // indices can be classified, and only Enhanced-enabled zones may take
    // part in CJ wars. Unknown/map-only infos are handled by the caller.
    bool IsKnownInfoIndex(int infoIndex) const;
    bool IsEnabledInfoIndex(int infoIndex) const;

    bool SetZoneOwner(int runtimeIndex, int newOwnerGang, int strength = 0, bool refreshColors = true);
    void SyncOwnershipFromEngine();
    int FindZoneAtPosition(const CVector& position) const;
    bool IsPointInsideZone(const EnhancedZone& zone, const CVector& point, float tolerance = 0.0f) const;

    int GetValidDynamicCandidateCount() const;
    int GetEnhancedTerritoryCount() const;

private:
    std::vector<EnhancedZone> m_zones;
    std::unordered_map<std::string, int> m_byStableId;
    std::unordered_map<std::string, int> m_labelUseCount;
    std::unordered_map<std::string, int> m_labelOrdinal;
    std::unordered_set<int> m_knownInfoIndexes;
    std::unordered_set<int> m_enabledInfoIndexes;

    bool m_ready = false;
    bool m_pendingRescan = false;
    int m_generation = 0;
    uint64_t m_lastFingerprint = 0;
    std::string m_pendingReason;

    int MapRuntimeToVectorIndex(int runtimeIndex) const;
    uint64_t ComputeFingerprint() const;
    void BuildZones(bool& modified);
    bool EnsureUniqueZoneInfo(EnhancedZone& zone, bool originalInfoShared);
    int FindOwner(const RawZoneInfo& info) const;
    void InitializeOwnership(EnhancedZone& zone, bool& modified);
    void ApplyConfiguredStrength(EnhancedZone& zone, bool& modified);
    std::string MakeStableId(const std::string& base, int ordinal, int totalWithBase) const;
    void LogSummary() const;
};

} // namespace exgw
