#include "BattleManager.h"

#include "Config.h"
#include "Log.h"

#include "CCivilianPed.h"
#include "CIplStore.h"
#include "CColStore.h"
#include "CModelInfo.h"
#include "CPathFind.h"
#include "CPathNode.h"
#include "CPed.h"
#include "CPedIntelligence.h"
#include "CPools.h"
#include "CPopulation.h"
#include "CRadar.h"
#include "CStreaming.h"
#include "CTaskComplexKillPedOnFoot.h"
#include "CTaskManager.h"
#include "CTimer.h"
#include "CWaterLevel.h"
#include "CWeaponInfo.h"
#include "CWorld.h"
#include "common.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <limits>
#include <random>

#include "enums/ePedType.h"
#include "enums/eTaskType.h"
#include "enums/eWeaponType.h"

namespace exgw
{

namespace
{
constexpr uintptr_t kFindNodeClosestToCoors = 0x44F460;
constexpr uintptr_t kFindNthNodeClosestToCoors = 0x44F8C0;
constexpr uintptr_t kAreNodesLoadedForArea = 0x44DD10;
constexpr uint8_t kPathTypePed = 1;

using FindNodeClosestFn = void (__thiscall*)(
    CPathFind*, CNodeAddress*, CVector, uint8_t, float,
    uint16_t, int32_t, uint16_t, uint16_t, int32_t);
using FindNthNodeClosestFn = void (__thiscall*)(
    CPathFind*, CNodeAddress*, CVector, uint8_t, float,
    bool, bool, int32_t, bool, bool, CNodeAddress*);
using AreNodesLoadedForAreaFn = bool (__thiscall*)(CPathFind*, float, float, float, float);

bool IsValidAddress(const CNodeAddress& address)
{
    return address.Region != 0xFFFF && address.Index != 0xFFFF;
}

bool IsValidPedModel(int model)
{
    return model > 0 && model < 30000 && CModelInfo::IsPedModel(model);
}

float DistanceSquared(const CVector& a, const CVector& b)
{
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float dz = a.z - b.z;
    return dx * dx + dy * dy + dz * dz;
}
} // namespace

BattleManager& BattleManager::Get()
{
    static BattleManager instance;
    return instance;
}

CPed* BattleManager::GetPed(int handle) const
{
    if (handle < 0)
        return nullptr;
    return CPools::GetPed(handle);
}

void BattleManager::DrawRadarMarkers() const
{
    if (!ConfigManager::Get().showNpcBlips || m_state != State::Active)
        return;

    for (const auto& battlePed : m_peds)
    {
        if (battlePed.handle < 0 || battlePed.state != BattlePed::State::Alive)
            continue;

        CPed* ped = GetPed(battlePed.handle);
        if (!ped || !ped->IsAlive() || !IsPedInsideBattleZone(*ped, 5.0f))
            continue;

        const CVector position = ped->GetPosition();
        CVector2D radarPoint{};
        CRadar::TransformRealWorldPointToRadarSpace(
            radarPoint, CVector2D(position.x, position.y));
        CRadar::LimitRadarPoint(radarPoint);

        CVector2D screenPoint{};
        CRadar::TransformRadarPointToScreenSpace(screenPoint, radarPoint);

        const uint32_t colour = ConfigManager::Get().GetGangBlipColour(battlePed.gang);
        CRadar::ShowRadarTraceWithHeight(
            screenPoint.x, screenPoint.y, 1,
            static_cast<unsigned char>((colour >> 24) & 0xFFu),
            static_cast<unsigned char>((colour >> 16) & 0xFFu),
            static_cast<unsigned char>((colour >> 8) & 0xFFu),
            255,
            RADAR_TRACE_NORMAL);
    }
}

const char* BattleManager::SideName(int side)
{
    return side == 0 ? "attacker" : "defender";
}

void BattleManager::MakeAcquaintances(CPed* ped, int ownGang, int enemyGang)
{
    (void)ownGang;
    if (!ped)
        return;

    const uint32_t enemyBit = 1u << static_cast<uint32_t>(enemyGang + 7);
    const uint32_t playerBit = 1u << static_cast<uint32_t>(PED_TYPE_PLAYER1);

    // Per-ped relationships only. The global gang relationships must remain
    // untouched so original CJ gang wars keep their stock behaviour.
    ped->m_acquaintance.m_nHate |= enemyBit;
    ped->m_acquaintance.m_nDislike &= ~enemyBit;
    ped->m_acquaintance.m_nIgnore &= ~enemyBit;
    ped->m_acquaintance.m_nLike &= ~enemyBit;
    ped->m_acquaintance.m_nRespect &= ~enemyBit;

    // Keep the autonomous battle focused on the two NPC sides.
    ped->m_acquaintance.m_nHate &= ~playerBit;
    ped->m_acquaintance.m_nDislike &= ~playerBit;
    ped->m_acquaintance.m_nIgnore |= playerBit;
}

int BattleManager::ChooseGangModel(int gang)
{
    if (gang >= 0 && gang < kNumGangs)
    {
        // CGangs::ChooseGangPedModel uses the gang translation entries starting
        // at CPopulation::m_TranslationArray[18]. Each entry has one ped-group
        // ID per world zone. Select the group for the current zone and choose
        // uniformly from every model in that complete group, without requiring
        // the model to already be loaded.
        constexpr int kGangTranslationOffset = 18;
        constexpr int kPedGroupCount = 57;
        constexpr int kModelsPerGroup = 21;

        const tPedGroupTranslationData& translation =
            CPopulation::m_TranslationArray[kGangTranslationOffset + gang];
        const unsigned int worldZone =
            std::min(CPopulation::CurrentWorldZone, 2u);

        unsigned int groupId = translation.pedGroupId;
        if (worldZone == 1)
            groupId = static_cast<unsigned int>(translation.field_4);
        else if (worldZone == 2)
            groupId = static_cast<unsigned int>(translation.field_8);

        if (groupId < kPedGroupCount)
        {
            const int count = std::min<int>(
                CPopulation::m_nNumPedsInGroup[groupId], kModelsPerGroup);

            std::vector<int> models;
            for (int i = 0; i < count; ++i)
            {
                const int model = CPopulation::m_PedGroups[groupId][i];
                if (!IsValidPedModel(model))
                    continue;
                if (std::find(models.begin(), models.end(), model) == models.end())
                    models.push_back(model);
            }

            if (!models.empty())
            {
                std::uniform_int_distribution<size_t> distribution(0, models.size() - 1);
                return models[distribution(m_rng)];
            }
        }

        Log("WARNING gang %d has no usable ped-group models; using fallback", gang);
    }

    static const char* const fallbackNames[kNumGangs] = {
        "BALLAS1", "FAM1", "LSV1", "SFR1", "DNB1",
        "VMAFF1", "TRIADA", "VLA1", "VLA1", "VLA1"
    };

    int fallbackId = -1;
    if (gang >= 0 && gang < kNumGangs &&
        CModelInfo::GetModelInfo(fallbackNames[gang], &fallbackId) != nullptr &&
        IsValidPedModel(fallbackId))
    {
        return fallbackId;
    }

    Log("ERROR no valid ped model for gang %d", gang);
    return -1;
}

std::vector<int> BattleManager::BuildRandomWeaponPool() const
{
    std::vector<int> pool;
    const auto& configured = ConfigManager::Get().randomWeaponIDs;

    for (int weaponType : configured)
    {
        if (weaponType < 0 || weaponType >= MAX_WEAPON_INFOS)
        {
            Log("WARNING RandomWeaponIDs contains out-of-range weapon id=%d (valid 0-%d)",
                weaponType, MAX_WEAPON_INFOS - 1);
            continue;
        }
        if (weaponType == static_cast<int>(WEAPONTYPE_ARMOUR))
        {
            Log("WARNING RandomWeaponIDs weapon id=%d is armour; use RandomNPCArmorChance instead",
                weaponType);
            continue;
        }
        if (std::find(pool.begin(), pool.end(), weaponType) != pool.end())
            continue;

        CWeaponInfo* info = CWeaponInfo::GetWeaponInfo(
            static_cast<eWeaponType>(weaponType), WEAPSKILL_STD);
        if (!info ||
            (weaponType != static_cast<int>(WEAPONTYPE_UNARMED) && info->m_nModelId <= 0) ||
            info->m_nSlot < 0 || info->m_nSlot > 12)
        {
            Log("WARNING RandomWeaponIDs weapon id=%d has no usable weapon definition",
                weaponType);
            continue;
        }

        pool.push_back(weaponType);
    }

    return pool;
}

int BattleManager::ChooseWeapon(const std::vector<int>& pool)
{
    if (!ConfigManager::Get().randomNpcWeapons)
        return static_cast<int>(WEAPONTYPE_MICRO_UZI);

    if (pool.empty())
        return static_cast<int>(WEAPONTYPE_MICRO_UZI);

    std::uniform_int_distribution<size_t> distribution(0, pool.size() - 1);
    return pool[distribution(m_rng)];
}

bool BattleManager::ChooseSpecs()
{
    m_attackerSpecs.clear();
    m_defenderSpecs.clear();

    const auto& config = ConfigManager::Get();
    const std::vector<int> weaponPool = config.randomNpcWeapons
        ? BuildRandomWeaponPool()
        : std::vector<int>{};

    if (config.randomNpcWeapons)
    {
        if (weaponPool.empty())
        {
            Log("WARNING random NPC weapon pool is empty; falling back to Micro Uzi");
        }
        else
        {
            std::string idList;
            for (int weaponType : weaponPool)
            {
                if (!idList.empty())
                    idList += ',';
                idList += std::to_string(weaponType);
            }
            Log("Random NPC weapon pool: count=%zu ids=[%s]",
                weaponPool.size(), idList.c_str());
        }
    }

    const int armorChance = std::clamp(config.randomNPCArmorChance, 0, 100);
    std::uniform_int_distribution<int> armorDistribution(1, 100);

    const auto chooseFor = [this, &weaponPool, armorChance, &armorDistribution]
        (int gang, std::vector<SpawnSpec>& specs) {
        for (int i = 0; i < m_countPerSide; ++i)
        {
            const int model = ChooseGangModel(gang);
            if (model < 0)
                continue;

            const bool armor = armorChance > 0 &&
                armorDistribution(m_rng) <= armorChance;
            specs.push_back({ model, ChooseWeapon(weaponPool), armor });
        }
    };

    chooseFor(m_attackerGang, m_attackerSpecs);
    chooseFor(m_defenderGang, m_defenderSpecs);

    if (m_attackerSpecs.empty() || m_defenderSpecs.empty())
    {
        Log("ERROR could not choose NPC specs (attacker=%zu defender=%zu)",
            m_attackerSpecs.size(), m_defenderSpecs.size());
        return false;
    }

    Log("NPC specs chosen: attacker=%zu defender=%zu (requested per side=%d randomWeapons=%d "
        "weaponPool=%zu armorChance=%d%%)",
        m_attackerSpecs.size(), m_defenderSpecs.size(), m_countPerSide,
        config.randomNpcWeapons ? 1 : 0, weaponPool.size(), armorChance);
    return true;
}

bool BattleManager::RequestStreamingResources()
{
    auto requestModel = [this](int model) {
        if (model <= 0 || model >= 30000 || CModelInfo::GetModelInfo(model) == nullptr)
            return;
        if (std::find(m_requestedModels.begin(), m_requestedModels.end(), model) != m_requestedModels.end())
            return;
        m_requestedModels.push_back(model);
        CStreaming::RequestModel(model, 0);
    };

    for (const auto* specs : { &m_attackerSpecs, &m_defenderSpecs })
    {
        for (const auto& spec : *specs)
        {
            requestModel(spec.model);

            if (CWeaponInfo* info = CWeaponInfo::GetWeaponInfo(
                    static_cast<eWeaponType>(spec.weapon), WEAPSKILL_STD))
            {
                if (info->m_nModelId > 0)
                    requestModel(info->m_nModelId);
                if (info->m_nModelId2 > 0)
                    requestModel(info->m_nModelId2);
            }
        }
    }

    CStreaming::LoadAllRequestedModels(false);

    // Requests only. The checks happen in later frames; no scene teleport and
    // no repeated full-scene loading while the player is far away.
    CStreaming::LoadSceneCollision(&m_streamingPoint);
    CColStore::RequestCollision(m_streamingPoint, 0);
    CIplStore::RequestIpls(m_streamingPoint, 0);
    ThePaths.SetPathsNeededAtPosition(m_streamingPoint);
    ThePaths.UpdateStreaming(true);

    Log("Battle streaming started: zoneInfo=%d center=(%.1f,%.1f,%.1f) "
        "streamPoint=(%.1f,%.1f,%.1f) models=%zu",
        m_zoneInfoIndex, m_center.x, m_center.y, m_center.z,
        m_streamingPoint.x, m_streamingPoint.y, m_streamingPoint.z,
        m_requestedModels.size());
    return true;
}

bool BattleManager::AreStreamingResourcesReady() const
{
    for (int model : m_requestedModels)
    {
        if (!CStreaming::HasModelLoaded(model))
            return false;
    }

    if (!CColStore::HasCollisionLoaded(m_streamingPoint, 0))
        return false;

    // Do not hard-require CIplStore::HaveIplsLoaded here. Some valid open-world
    // areas (for example van Eden/IWD in the test save) consistently report
    // false while their collision and road nodes are fully loaded. Requiring
    // that flag made those zones time out and fall back to an unattended
    // ownership flip. The collision + path-node checks below are the actual
    // requirements for safe ped placement.
    return true;
}

bool BattleManager::ArePathNodesAvailable() const
{
    const auto function = reinterpret_cast<AreNodesLoadedForAreaFn>(kAreNodesLoadedForArea);
    const float radius = 300.0f;
    return function(&ThePaths,
        m_streamingPoint.x - radius, m_streamingPoint.x + radius,
        m_streamingPoint.y - radius, m_streamingPoint.y + radius);
}

void BattleManager::CollectSpawnPoints(std::vector<SpawnPoint>& points, int needed) const
{
    points.clear();
    if (needed <= 0)
        return;

    auto findNode = reinterpret_cast<FindNthNodeClosestFn>(kFindNthNodeClosestToCoors);

    const float width = static_cast<float>(m_x2 - m_x1);
    const float height = static_cast<float>(m_y2 - m_y1);
    const float centerZ = (static_cast<float>(m_z1) + static_cast<float>(m_z2)) * 0.5f + 2.0f;

    // Sample several points in the territory. This avoids using a single
    // center that may be over water, a mountain, or a building.
    const float fx[] = { 0.25f, 0.5f, 0.75f };
    const float fy[] = { 0.25f, 0.5f, 0.75f };

    const int maximumPoints = std::max(64, needed * 4);
    for (float yFraction : fy)
    {
        for (float xFraction : fx)
        {
            if (static_cast<int>(points.size()) >= maximumPoints)
                break;

            CVector around{
                static_cast<float>(m_x1) + width * xFraction,
                static_cast<float>(m_y1) + height * yFraction,
                centerZ
            };

            for (int nth = 0; nth < 12; ++nth)
            {
                CNodeAddress address;
                findNode(&ThePaths, &address, around, kPathTypePed, 600.0f,
                    false, false, nth, false, true, nullptr);
                if (!IsValidAddress(address))
                    break;

                CPathNode* node = ThePaths.GetPathNode(address);
                if (!node)
                    continue;

                const CVector nodePosition = node->GetNodeCoors();
                CVector groundPosition;
                if (!IsUsableSpawnPoint(nodePosition, groundPosition))
                    continue;

                bool duplicate = false;
                for (const auto& point : points)
                {
                    if (DistanceSquared(point.position, groundPosition) < 0.75f * 0.75f)
                    {
                        duplicate = true;
                        break;
                    }
                }
                if (duplicate)
                    continue;

                points.push_back({ groundPosition, static_cast<int>(address.Region), static_cast<int>(address.Index) });
                if (static_cast<int>(points.size()) >= maximumPoints)
                    break;
            }
        }
    }
}

bool BattleManager::IsUsableSpawnPoint(const CVector& nodePosition, CVector& outGroundPosition) const
{
    const EnhancedZone zoneSnapshot = [&] {
        EnhancedZone z;
        z.x1 = m_x1; z.y1 = m_y1; z.z1 = m_z1;
        z.x2 = m_x2; z.y2 = m_y2; z.z2 = m_z2;
        return z;
    }();

    if (nodePosition.x < zoneSnapshot.x1 + 1.0f || nodePosition.x > zoneSnapshot.x2 - 1.0f ||
        nodePosition.y < zoneSnapshot.y1 + 1.0f || nodePosition.y > zoneSnapshot.y2 - 1.0f)
    {
        return false;
    }

    // The node itself must be in the zone's vertical band too.
    if (nodePosition.z < zoneSnapshot.z1 - 8.0f || nodePosition.z > zoneSnapshot.z2 + 8.0f)
        return false;

    bool groundFound = false;
    CEntity* groundEntity = nullptr;
    const float groundZ = CWorld::FindGroundZFor3DCoord(
        nodePosition.x, nodePosition.y, nodePosition.z + 2.0f,
        &groundFound, &groundEntity);
    if (!groundFound || std::fabs(groundZ - nodePosition.z) > 8.0f)
        return false;

    float waterZ = 0.0f;
    if (CWaterLevel::GetWaterLevelNoWaves(nodePosition.x, nodePosition.y, groundZ + 1.0f, &waterZ) &&
        groundZ < waterZ - 0.5f)
    {
        return false;
    }

    const CVector groundPosition{ nodePosition.x, nodePosition.y, groundZ + 1.0f };
    if (!CColStore::HasCollisionLoaded(groundPosition, 0))
        return false;

    if (CPed* player = FindPlayerPed())
    {
        const CVector playerPos = player->GetPosition();
        const float dx = playerPos.x - groundPosition.x;
        const float dy = playerPos.y - groundPosition.y;
        if (dx * dx + dy * dy < 15.0f * 15.0f)
            return false;
    }

    outGroundPosition = groundPosition;
    return true;
}

bool BattleManager::GetDenseSpawnPosition(const CVector& nodePosition, int indexAtNode,
                                          CVector& outPosition) const
{
    if (indexAtNode <= 0)
    {
        outPosition = nodePosition;
        return true;
    }

    // Pack extra peds in a small golden-angle spiral around the shared node.
    static constexpr float kGoldenAngle = 2.399963229728653f;
    static constexpr float kMaxOffset = 4.0f;
    const float baseRadius = std::min(
        kMaxOffset, 0.65f * std::sqrt(static_cast<float>(indexAtNode)));

    for (int attempt = 0; attempt < 3; ++attempt)
    {
        const float radius = baseRadius * (1.0f - 0.18f * static_cast<float>(attempt));
        const float angle = static_cast<float>(indexAtNode) * kGoldenAngle +
            static_cast<float>(attempt) * 2.0943951f;
        const CVector candidate{
            nodePosition.x + std::cos(angle) * radius,
            nodePosition.y + std::sin(angle) * radius,
            nodePosition.z,
        };

        CVector groundPosition{};
        if (IsUsableSpawnPoint(candidate, groundPosition))
        {
            outPosition = groundPosition;
            return true;
        }
    }

    // The base node was already validated. Falling back here permits several
    // peds to share the exact same node, which is acceptable in this mode.
    outPosition = nodePosition;
    return true;
}

bool BattleManager::TrySpawn()
{
    const int attackersWanted = std::min<int>(m_countPerSide, m_attackerSpecs.size());
    const int defendersWanted = std::min<int>(m_countPerSide, m_defenderSpecs.size());
    if (attackersWanted <= 0 || defendersWanted <= 0)
        return false;

    const int desired = attackersWanted + defendersWanted;
    std::vector<SpawnPoint> points;
    CollectSpawnPoints(points, desired);

    if (points.size() < 2)
        return false;

    const float radius = std::clamp(
        ConfigManager::Get().battleSpawnClusterRadius, 5.0f, 200.0f);
    const float radiusSq = radius * radius;

    const auto distance2DSquared = [](const CVector& a, const CVector& b) {
        const float dx = a.x - b.x;
        const float dy = a.y - b.y;
        return dx * dx + dy * dy;
    };

    CPed* player = FindPlayerPed();
    const CVector playerPosition = player ? player->GetPosition() : CVector{};
    const bool hasPlayer = player != nullptr;

    // Prefer a local cluster with enough nodes to keep each node below the
    // configured crowding limit. Only if no such cluster exists do we fall
    // back to the nearest cluster and pack more NPCs per node.
    const int maxPerNode = std::clamp(ConfigManager::Get().maxNPCsPerNode, 1, 16);
    const int attackerNodesNeeded =
        (attackersWanted + maxPerNode - 1) / maxPerNode;
    const int defenderNodesNeeded =
        (defendersWanted + maxPerNode - 1) / maxPerNode;
    const int requiredNodesPerSide = std::max(attackerNodesNeeded, defenderNodesNeeded);
    const int requiredNodesTotal = requiredNodesPerSide * 2;

    int bestCenterIndex = -1;
    int bestLocalCount = 0;
    float bestPlayerDistanceSq = std::numeric_limits<float>::max();
    int fallbackCenterIndex = -1;
    int fallbackLocalCount = 0;
    float fallbackPlayerDistanceSq = std::numeric_limits<float>::max();

    for (size_t i = 0; i < points.size(); ++i)
    {
        int localCount = 0;
        for (const auto& other : points)
        {
            if (distance2DSquared(points[i].position, other.position) <= radiusSq)
                ++localCount;
        }

        if (localCount < 2)
            continue;

        const float playerDistanceSq = hasPlayer
            ? distance2DSquared(points[i].position, playerPosition)
            : 0.0f;

        if (localCount >= requiredNodesTotal &&
            (bestCenterIndex < 0 || playerDistanceSq < bestPlayerDistanceSq))
        {
            bestCenterIndex = static_cast<int>(i);
            bestLocalCount = localCount;
            bestPlayerDistanceSq = playerDistanceSq;
        }

        if (fallbackCenterIndex < 0 || playerDistanceSq < fallbackPlayerDistanceSq)
        {
            fallbackCenterIndex = static_cast<int>(i);
            fallbackLocalCount = localCount;
            fallbackPlayerDistanceSq = playerDistanceSq;
        }
    }

    if (bestCenterIndex < 0)
    {
        bestCenterIndex = fallbackCenterIndex;
        bestLocalCount = fallbackLocalCount;
        bestPlayerDistanceSq = fallbackPlayerDistanceSq;
    }

    if (bestCenterIndex < 0)
        return false;

    const CVector clusterCenter = points[bestCenterIndex].position;

    std::vector<SpawnPoint> localPoints;
    localPoints.reserve(bestLocalCount);
    for (const auto& point : points)
    {
        if (distance2DSquared(point.position, clusterCenter) <= radiusSq)
            localPoints.push_back(point);
    }

    std::sort(localPoints.begin(), localPoints.end(),
        [&](const SpawnPoint& a, const SpawnPoint& b) {
            return distance2DSquared(a.position, clusterCenter) <
                distance2DSquared(b.position, clusterCenter);
        });

    // Use enough nearby nodes to respect the per-node crowding limit. Extra
    // NPCs still share nodes when the area lacks enough nodes, but we no
    // longer force the whole battle onto as few as four nodes.
    size_t usedNodes = std::min(
        localPoints.size(), static_cast<size_t>(requiredNodesTotal));
    if (usedNodes < 2)
        return false;
    if ((usedNodes % 2) != 0)
        --usedNodes; // keep an equal number of nodes for both sides
    localPoints.resize(usedNodes);

    // Split the local nodes into two adjacent groups along a random axis.
    std::uniform_real_distribution<float> angleDistribution(0.0f, 6.28318530718f);
    const float angle = angleDistribution(m_rng);
    const float axisX = std::cos(angle);
    const float axisY = std::sin(angle);

    std::sort(localPoints.begin(), localPoints.end(),
        [axisX, axisY](const SpawnPoint& a, const SpawnPoint& b) {
            const float projectionA = a.position.x * axisX + a.position.y * axisY;
            const float projectionB = b.position.x * axisX + b.position.y * axisY;
            return projectionA < projectionB;
        });

    std::uniform_int_distribution<int> coin(0, 1);
    if (coin(m_rng) == 0)
        std::reverse(localPoints.begin(), localPoints.end());

    const int nodesPerSide = static_cast<int>(usedNodes / 2);
    std::vector<SpawnPoint> attackerPoints(localPoints.begin(),
        localPoints.begin() + nodesPerSide);
    std::vector<SpawnPoint> defenderPoints(localPoints.begin() + nodesPerSide,
        localPoints.end());

    if (attackerPoints.empty() || defenderPoints.empty())
        return false;

    // Every requested ped is spawned; extra peds share the small node set.
    const int attackersCount = attackersWanted;
    const int defendersCount = defendersWanted;

    CVector attackerCenter{};
    CVector defenderCenter{};
    for (const auto& point : attackerPoints)
    {
        attackerCenter.x += point.position.x;
        attackerCenter.y += point.position.y;
        attackerCenter.z += point.position.z;
    }
    attackerCenter.x /= static_cast<float>(attackerPoints.size());
    attackerCenter.y /= static_cast<float>(attackerPoints.size());
    attackerCenter.z /= static_cast<float>(attackerPoints.size());

    for (const auto& point : defenderPoints)
    {
        defenderCenter.x += point.position.x;
        defenderCenter.y += point.position.y;
        defenderCenter.z += point.position.z;
    }
    defenderCenter.x /= static_cast<float>(defenderPoints.size());
    defenderCenter.y /= static_cast<float>(defenderPoints.size());
    defenderCenter.z /= static_cast<float>(defenderPoints.size());

    const float groupDistance = std::sqrt(
        distance2DSquared(attackerCenter, defenderCenter));
    const float playerToClusterDistance = hasPlayer
        ? std::sqrt(distance2DSquared(playerPosition, clusterCenter))
        : -1.0f;

    Log("Spawn cluster selected: center=(%.1f,%.1f,%.1f) radius=%.1f localNodes=%d "
        "requiredNodes=%d usedNodes=%zu maxPerNode=%d attackers=%d defenders=%d "
        "groupCenterDistance=%.1f player=(%.2f,%.2f,%.2f) playerToCluster=%.1f",
        clusterCenter.x, clusterCenter.y, clusterCenter.z, radius,
        bestLocalCount, requiredNodesTotal, usedNodes, maxPerNode,
        attackersCount, defendersCount, groupDistance,
        playerPosition.x, playerPosition.y, playerPosition.z, playerToClusterDistance);

    for (int i = 0; i < attackersCount; ++i)
    {
        const SpawnPoint& base = attackerPoints[
            static_cast<size_t>(i) % attackerPoints.size()];
        const int indexAtNode = i / static_cast<int>(attackerPoints.size());
        CVector spawnPosition{};
        GetDenseSpawnPosition(base.position, indexAtNode, spawnPosition);
        SpawnPed(m_attackerGang, 0, m_attackerSpecs[i], spawnPosition);
    }
    for (int i = 0; i < defendersCount; ++i)
    {
        const SpawnPoint& base = defenderPoints[
            static_cast<size_t>(i) % defenderPoints.size()];
        const int indexAtNode = i / static_cast<int>(defenderPoints.size());
        CVector spawnPosition{};
        GetDenseSpawnPosition(base.position, indexAtNode, spawnPosition);
        SpawnPed(m_defenderGang, 1, m_defenderSpecs[i], spawnPosition);
    }

    const int attackerCount = CountLiving(0);
    const int defenderCount = CountLiving(1);
    if (attackerCount == 0 || defenderCount == 0)
    {
        Log("ERROR battle spawn failed: attackers=%d defenders=%d", attackerCount, defenderCount);
        for (auto& battlePed : m_peds)
            RemoveBattlePed(battlePed);
        m_peds.clear();
        m_failed = true;
        m_state = State::Finished;
        return false;
    }

    Log("NPC spawning completed: attackers=%d defenders=%d total=%zu",
        attackerCount, defenderCount, m_peds.size());
    if (attackerCount < attackersWanted || defenderCount < defendersWanted)
    {
        Log("WARNING NPC count below requested: attackers=%d/%d defenders=%d/%d "
            "(likely ped pool/allocation limit)",
            attackerCount, attackersWanted, defenderCount, defendersWanted);
    }
    return true;
}

void BattleManager::SpawnPed(int gang, int side, const SpawnSpec& spec, const CVector& position)
{
    if (!IsValidPedModel(spec.model))
        return;

    CPed* ped = new CCivilianPed(static_cast<ePedType>(gang + 7), static_cast<unsigned int>(spec.model));
    if (!ped)
    {
        Log("ERROR failed to allocate ped (gang=%d model=%d)", gang, spec.model);
        return;
    }

    const float heading = static_cast<float>(std::atan2(m_center.x - position.x, m_center.y - position.y));
    ped->SetPosition(position.x, position.y, position.z);
    ped->SetHeading(heading);
    ped->m_fHeadingCurrent = heading;
    ped->m_fHeadingGoal = heading;
    ped->SetCharCreatedBy(2); // PED_MISSION / SCM
    ped->m_fRemovalDistMultiplier = 4.0f;
    ped->GetMatrix().UpdateRW();

    CWorld::Add(ped);

    if (spec.armor)
        ped->m_fArmour = 100.0f;

    const uint32_t originalRespect = ped->m_acquaintance.m_nRespect;
    const uint32_t originalLike = ped->m_acquaintance.m_nLike;
    const uint32_t originalIgnore = ped->m_acquaintance.m_nIgnore;
    const uint32_t originalDislike = ped->m_acquaintance.m_nDislike;
    const uint32_t originalHate = ped->m_acquaintance.m_nHate;

    MakeAcquaintances(ped, gang, side == 0 ? m_defenderGang : m_attackerGang);

    if (spec.weapon != 0)
    {
        ped->GiveWeapon(static_cast<eWeaponType>(spec.weapon), 5000, false);
        ped->SetCurrentWeapon(static_cast<eWeaponType>(spec.weapon));
    }

    const int handle = CPools::GetPedRef(ped);
    if (handle < 0)
    {
        Log("ERROR ped has no pool reference; removing (gang=%d model=%d)", gang, spec.model);
        CPopulation::RemovePed(ped);
        return;
    }

    BattlePed battlePed;
    battlePed.handle = handle;
    battlePed.gang = gang;
    battlePed.side = side;
    battlePed.weapon = spec.weapon;
    battlePed.originalRespect = originalRespect;
    battlePed.originalLike = originalLike;
    battlePed.originalIgnore = originalIgnore;
    battlePed.originalDislike = originalDislike;
    battlePed.originalHate = originalHate;
    m_peds.push_back(battlePed);

    Log("Spawned %s NPC: gang=%d model=%d weapon=%d armor=%d position=(%.1f,%.1f,%.1f) handle=%d",
        SideName(side), gang, spec.model, spec.weapon, spec.armor ? 1 : 0,
        position.x, position.y, position.z, handle);
}

void BattleManager::RemoveBattlePed(BattlePed& ped)
{
    if (CPed* gamePed = GetPed(ped.handle))
    {
        ClearAttackTask(gamePed);
        CPopulation::RemovePed(gamePed);
    }

    ped.handle = -1;
    ped.targetHandle = -1;
    ped.state = BattlePed::State::Removed;
}

bool BattleManager::ClearAttackTask(CPed* ped)
{
    if (!ped)
        return false;

    bool cleared = false;
    if (ped->m_pIntelligence)
    {
        auto& taskManager = ped->m_pIntelligence->m_TaskMgr;
        if (taskManager.FindTaskByType(
                TASK_PRIMARY_PRIMARY, TASK_COMPLEX_KILL_PED_ON_FOOT))
        {
            // SetTask(nullptr, ...) is supported by the game task manager and
            // removes the old task. Do this before any battle ped is released
            // to the normal population manager, because the kill task stores
            // its target as a raw CPed pointer.
            taskManager.SetTask(nullptr, TASK_PRIMARY_PRIMARY, true);
            cleared = true;
        }
    }

    // Drop any lock-on reference left by the combat task.
    ped->m_pTargetedObject = nullptr;
    return cleared;
}

bool BattleManager::SetTarget(int side, CPed* source, CPed* target)
{
    (void)side;
    if (!source || !target || !source->m_pIntelligence)
        return false;

    auto* task = new CTaskComplexKillPedOnFoot(target, -1, 0, 0, 0, 2);
    if (!task)
    {
        Log("WARNING failed to allocate kill task (sourceHandle=%d targetHandle=%d)",
            CPools::GetPedRef(source), CPools::GetPedRef(target));
        ClearAttackTask(source);
        return false;
    }

    source->m_pIntelligence->m_TaskMgr.SetTask(task, TASK_PRIMARY_PRIMARY, true);
    return true;
}

void BattleManager::AssignTarget(BattlePed& ped, bool force)
{
    CPed* source = GetPed(ped.handle);
    if (!source || !source->IsAlive())
    {
        ped.targetHandle = -1;
        return;
    }

    const CVector sourcePosition = source->GetPosition();
    CPed* best = nullptr;
    int bestHandle = -1;
    float bestDistance = std::numeric_limits<float>::max();

    for (const auto& candidate : m_peds)
    {
        if (candidate.side == ped.side ||
            candidate.handle < 0 ||
            candidate.state != BattlePed::State::Alive)
        {
            continue;
        }

        CPed* target = GetPed(candidate.handle);
        if (!target || !target->IsAlive() || !IsPedInsideBattleZone(*target, 5.0f))
            continue;

        const CVector targetPosition = target->GetPosition();
        const float dx = targetPosition.x - sourcePosition.x;
        const float dy = targetPosition.y - sourcePosition.y;
        const float dz = targetPosition.z - sourcePosition.z;
        const float distance = dx * dx + dy * dy + dz * dz;
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = target;
            bestHandle = candidate.handle;
        }
    }

    if (!best)
    {
        ClearAttackTask(source);
        ped.targetHandle = -1;
        return;
    }

    const int oldTarget = ped.targetHandle;
    if (force || oldTarget != bestHandle)
    {
        if (SetTarget(ped.side, source, best))
            ped.targetHandle = bestHandle;
        else
            ped.targetHandle = -1;
        ped.nextTaskCheck = CTimer::m_snTimeInMilliseconds + 2000;
    }
}

bool BattleManager::IsBattlePedInCombat(int handle) const
{
    if (handle < 0)
        return false;

    for (const auto& ped : m_peds)
    {
        if (ped.handle == handle)
            return ped.state == BattlePed::State::Alive;
    }
    return false;
}

void BattleManager::UpdateCombat()
{
    const uint32_t now = CTimer::m_snTimeInMilliseconds;

    for (auto& ped : m_peds)
    {
        CPed* gamePed = GetPed(ped.handle);
        if (!gamePed)
        {
            if (ped.handle >= 0)
            {
                ped.handle = -1;
                ped.targetHandle = -1;
                ped.state = BattlePed::State::Removed;
            }
            continue;
        }

        // A dead or escaped NPC remains in the world (mission-created) until
        // battle cleanup, but it must not participate in combat or be selected
        // as a target again.
        if (ped.state != BattlePed::State::Alive)
            continue;

        if (!gamePed->IsAlive())
        {
            ped.state = BattlePed::State::Dead;
            ClearAttackTask(gamePed);
            ped.targetHandle = -1;
            Log("%s NPC died: handle=%d side=%d", SideName(ped.side), ped.handle, ped.side);
            continue;
        }

        if (!IsPedInsideBattleZone(*gamePed, 5.0f))
        {
            ped.state = BattlePed::State::RemovedFromCombat;
            ClearAttackTask(gamePed);
            ped.targetHandle = -1;
            Log("%s NPC left the war zone: handle=%d side=%d (deferred cleanup)",
                SideName(ped.side), ped.handle, ped.side);
            continue;
        }

        CPed* target = GetPed(ped.targetHandle);
        const bool targetValid = target && IsBattlePedInCombat(ped.targetHandle) &&
            target->IsAlive() && IsPedInsideBattleZone(*target, 5.0f);

        if (!targetValid)
        {
            AssignTarget(ped);
        }
        else if (now >= ped.nextTaskCheck)
        {
            CTask* task = gamePed->m_pIntelligence
                ? gamePed->m_pIntelligence->m_TaskMgr.FindTaskByType(
                    TASK_PRIMARY_PRIMARY, TASK_COMPLEX_KILL_PED_ON_FOOT)
                : nullptr;
            if (!task)
                AssignTarget(ped, true);
            ped.nextTaskCheck = now + 2000;
        }
    }

    const int attackers = CountLiving(0);
    const int defenders = CountLiving(1);
    if (attackers == 0 || defenders == 0)
    {
        const bool attackerWon = attackers > 0 && defenders == 0;
        FinishBattle(attackerWon);
        return;
    }

    if (m_battleTimeLimitSeconds > 0 && m_battleDeadline != 0 && now >= m_battleDeadline)
    {
        // Count-based resolution: more surviving NPCs wins. A tie keeps the
        // territory with the defender, matching the existing both-sides-lost
        // rule.
        const bool attackerWon = attackers > defenders;
        Log("Battle time limit reached: limit=%ds attackers=%d defenders=%d winner=%d",
            m_battleTimeLimitSeconds, attackers, defenders, attackerWon ? m_attackerGang : m_defenderGang);
        FinishBattle(attackerWon);
    }
}

int BattleManager::CountLiving(int side) const
{
    int count = 0;
    for (const auto& battlePed : m_peds)
    {
        if (battlePed.side != side ||
            battlePed.handle < 0 ||
            battlePed.state != BattlePed::State::Alive)
        {
            continue;
        }

        if (CPed* ped = GetPed(battlePed.handle))
        {
            if (ped->IsAlive() && IsPedInsideBattleZone(*ped, 5.0f))
                ++count;
        }
    }
    return count;
}

bool BattleManager::IsInsideBattleZone(const CVector& position, float tolerance) const
{
    return position.x >= static_cast<float>(m_x1) - tolerance &&
           position.x <= static_cast<float>(m_x2) + tolerance &&
           position.y >= static_cast<float>(m_y1) - tolerance &&
           position.y <= static_cast<float>(m_y2) + tolerance &&
           position.z >= static_cast<float>(m_z1) - tolerance &&
           position.z <= static_cast<float>(m_z2) + tolerance;
}

bool BattleManager::IsPedInsideBattleZone(const CPed& ped, float tolerance) const
{
    return IsInsideBattleZone(ped.GetPosition(), tolerance);
}

void BattleManager::FinishBattle(bool attackerWon)
{
    if (m_state == State::Finished)
        return;

    m_attackerWon = attackerWon;
    m_state = State::Finished;
    Log("Battle finished: %s won (attacker=%d defender=%d)",
        attackerWon ? "attacker" : "defender",
        CountLiving(0), CountLiving(1));
}

bool BattleManager::Begin(const EnhancedZone& zone, int attackerGang, int defenderGang, int countPerSide)
{
    if (m_state != State::Idle)
        Stop(true);

    m_state = State::Loading;
    m_failed = false;
    m_attackerWon = false;
    m_zoneRuntimeIndex = zone.runtimeIndex;
    m_zoneInfoIndex = zone.zoneInfoIndex;
    m_attackerGang = attackerGang;
    m_defenderGang = defenderGang;
    // No hard upper bound: NPCCountPerSide is honored exactly as configured.
    // The lower bound prevents an empty battle configuration.
    m_countPerSide = std::max(1, countPerSide);
    m_battleTimeLimitSeconds = ConfigManager::Get().battleTimeLimitSeconds;
    m_battleDeadline = 0;

    m_x1 = zone.x1; m_y1 = zone.y1; m_z1 = zone.z1;
    m_x2 = zone.x2; m_y2 = zone.y2; m_z2 = zone.z2;
    m_center = CVector{
        (static_cast<float>(m_x1) + static_cast<float>(m_x2)) * 0.5f,
        (static_cast<float>(m_y1) + static_cast<float>(m_y2)) * 0.5f,
        (static_cast<float>(m_z1) + static_cast<float>(m_z2)) * 0.5f,
    };

    // Load collision and path nodes at the point inside the target territory
    // nearest to the player, rather than at the potentially distant bounding
    // box center. This keeps proximity-triggered battles streamed reliably.
    m_streamingPoint = m_center;
    if (CPed* player = FindPlayerPed())
    {
        const CVector position = player->GetPosition();
        m_streamingPoint.x = std::clamp(position.x,
            static_cast<float>(m_x1), static_cast<float>(m_x2));
        m_streamingPoint.y = std::clamp(position.y,
            static_cast<float>(m_y1), static_cast<float>(m_y2));
        m_streamingPoint.z = std::clamp(position.z,
            static_cast<float>(m_z1), static_cast<float>(m_z2));
    }

    m_peds.clear();
    m_requestedModels.clear();
    m_resourcesReady = false;
    m_loadingStartTime = CTimer::m_snTimeInMilliseconds;
    m_nextLoadAttempt = m_loadingStartTime;
    m_nextCombatUpdate = 0;
    m_lastProgressLog = 0;

    m_rng.seed(static_cast<uint32_t>(GetTickCount()) ^
        (static_cast<uint32_t>(m_zoneRuntimeIndex) << 16) ^
        static_cast<uint32_t>(m_loadingStartTime));

    if (!ChooseSpecs())
    {
        m_failed = true;
        m_state = State::Finished;
        return false;
    }

    RequestStreamingResources();
    Log("Battle loading requested: label=%s zoneInfo=%d attacker=%d defender=%d npcPerSide=%d",
        zone.label.c_str(), m_zoneInfoIndex, m_attackerGang, m_defenderGang, m_countPerSide);
    return true;
}

void BattleManager::Update()
{
    if (m_state == State::Loading)
    {
        const uint32_t now = CTimer::m_snTimeInMilliseconds;

        if (now - m_loadingStartTime > 30000u)
        {
            if (!m_failed)
            {
                m_failed = true;
                m_state = State::Finished;
                Log("ERROR battle load timeout: zoneInfo=%d modelsLoaded=%d collision=%d ipl=%d paths=%d",
                    m_zoneInfoIndex,
                    [this] {
                        for (int model : m_requestedModels)
                            if (!CStreaming::HasModelLoaded(model)) return 0;
                        return 1;
                    }(),
                    CColStore::HasCollisionLoaded(m_streamingPoint, 0) ? 1 : 0,
                    CIplStore::HaveIplsLoaded(m_streamingPoint, 0) ? 1 : 0,
                    ArePathNodesAvailable() ? 1 : 0);
            }
            return;
        }

        if (now >= m_nextLoadAttempt)
        {
            m_nextLoadAttempt = now + 500;
            CStreaming::LoadAllRequestedModels(false);
            ThePaths.UpdateStreaming(false);

            if (now - m_lastProgressLog > 3000u)
            {
                m_lastProgressLog = now;
                Log("Battle loading: modelsReady=%d collision=%d ipl=%d paths=%d",
                    [this] {
                        for (int model : m_requestedModels)
                            if (!CStreaming::HasModelLoaded(model)) return 0;
                        return 1;
                    }(),
                    CColStore::HasCollisionLoaded(m_streamingPoint, 0) ? 1 : 0,
                    CIplStore::HaveIplsLoaded(m_streamingPoint, 0) ? 1 : 0,
                    ArePathNodesAvailable() ? 1 : 0);
            }

            if (!m_resourcesReady)
            {
                if (AreStreamingResourcesReady() && ArePathNodesAvailable())
                {
                    m_resourcesReady = true;
                    Log("Battle streaming resources ready");
                }
                else
                {
                    return;
                }
            }

            if (TrySpawn())
            {
                m_state = State::Active;
                m_nextCombatUpdate = now;
                m_nextLoadAttempt = now + 500;
                if (m_battleTimeLimitSeconds > 0)
                {
                    m_battleDeadline = now +
                        static_cast<uint32_t>(m_battleTimeLimitSeconds) * 1000u;
                }
                Log("Battle activation complete: attackers=%d defenders=%d timeLimit=%ds",
                    CountLiving(0), CountLiving(1), m_battleTimeLimitSeconds);
            }
        }
        return;
    }

    if (m_state == State::Active)
    {
        const uint32_t now = CTimer::m_snTimeInMilliseconds;
        if (now < m_nextCombatUpdate)
            return;

        m_nextCombatUpdate = now + 500;
        UpdateCombat();
        if (m_state == State::Active && (CountLiving(0) == 0 || CountLiving(1) == 0))
            FinishBattle(CountLiving(0) > 0 && CountLiving(1) == 0);
    }
}

void BattleManager::ClearBattleState()
{
    m_peds.clear();
    m_attackerSpecs.clear();
    m_defenderSpecs.clear();
    m_requestedModels.clear();
    m_state = State::Idle;
    m_failed = false;
    m_attackerWon = false;
    m_zoneRuntimeIndex = -1;
    m_zoneInfoIndex = -1;
    m_attackerGang = -1;
    m_defenderGang = -1;
    m_countPerSide = 0;
    m_battleTimeLimitSeconds = 0;
    m_battleDeadline = 0;
}

void BattleManager::Stop(bool releaseToGame)
{
    if (releaseToGame)
    {
        // Do not immediately delete battle peds here. Kill tasks store their
        // target as a raw CPed pointer, so deleting a ped while other battle
        // peds still target it can leave dangling pointers. Release the peds to
        // the game after clearing combat references instead.
        Release();
        return;
    }

    for (auto& ped : m_peds)
    {
        ped.handle = -1;
        ped.targetHandle = -1;
        ped.state = BattlePed::State::Removed;
    }

    ClearBattleState();
}

void BattleManager::Release()
{
    int livingReleased = 0;
    int deadReleased = 0;
    int alreadyGone = 0;
    int clearedTasks = 0;

    // Pass 1: remove every mod-assigned kill task and all lock-on references
    // before any ped is made deletable by the game population manager. The
    // kill task stores a raw target CPed pointer.
    for (auto& battlePed : m_peds)
    {
        if (CPed* ped = GetPed(battlePed.handle))
        {
            if (ClearAttackTask(ped))
                ++clearedTasks;
        }

        battlePed.targetHandle = -1;
        battlePed.state = BattlePed::State::CleanupPending;
    }

    // Pass 2: only now restore initial relationships and hand the peds back to
    // the game's normal population/removal system.
    for (auto& battlePed : m_peds)
    {
        CPed* ped = GetPed(battlePed.handle);
        if (!ped)
        {
            ++alreadyGone;
            battlePed.handle = -1;
            battlePed.state = BattlePed::State::Removed;
            continue;
        }

        // Restore the per-ped relationships that existed before this mod
        // changed them. Global gang relationships were never modified.
        ped->m_acquaintance.m_nRespect = battlePed.originalRespect;
        ped->m_acquaintance.m_nLike = battlePed.originalLike;
        ped->m_acquaintance.m_nIgnore = battlePed.originalIgnore;
        ped->m_acquaintance.m_nDislike = battlePed.originalDislike;
        ped->m_acquaintance.m_nHate = battlePed.originalHate;

        // PED_GAME (1) makes CPed::CanBeDeleted() true. CPopulation::ManagePed
        // can now fade/remove the ped using the normal streaming distances.
        // The battle's enlarged removal distance is also reset.
        ped->m_fRemovalDistMultiplier = 1.0f;
        ped->SetCharCreatedBy(1);

        if (ped->IsAlive())
            ++livingReleased;
        else
            ++deadReleased;

        battlePed.handle = -1;
        battlePed.state = BattlePed::State::Removed;
    }

    if (!m_peds.empty())
    {
        Log("Released %d living and %d dead NPCs to normal population control "
            "(blips cleared, killTasksCleared=%d, alreadyGone=%d)",
            livingReleased, deadReleased, clearedTasks, alreadyGone);
    }

    ClearBattleState();
}

void BattleManager::ResetForGameSession()
{
    Stop(false);
}

} // namespace exgw
