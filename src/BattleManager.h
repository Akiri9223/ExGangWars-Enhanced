#pragma once

#include <cstdint>
#include <random>
#include <string>
#include <vector>

#include "ZoneManager.h"

class CPed;

namespace exgw
{

class BattleManager
{
public:
    enum class State
    {
        Idle,
        Loading,
        Active,
        Finished,
    };

    static BattleManager& Get();

    bool Begin(const EnhancedZone& zone, int attackerGang, int defenderGang, int countPerSide);
    void Update();
    void Stop(bool releaseToGame);
    void Release();
    void ResetForGameSession();

    State GetState() const { return m_state; }
    bool IsLoading() const { return m_state == State::Loading; }
    bool IsActive() const { return m_state == State::Active; }
    bool IsFinished() const { return m_state == State::Finished; }
    bool Failed() const { return m_failed; }
    bool AttackerWon() const { return m_attackerWon; }

    int ZoneRuntimeIndex() const { return m_zoneRuntimeIndex; }
    int ZoneInfoIndex() const { return m_zoneInfoIndex; }

    // Draws battle NPC markers directly on the minimap / pause-menu map.
    // This deliberately does not use CRadar's finite trace/blip pool.
    void DrawRadarMarkers() const;

private:
    struct SpawnSpec
    {
        int model = -1;
        int weapon = 0;
        bool armor = false;
    };

    struct BattlePed
    {
        enum class State
        {
            Alive,
            Dead,
            RemovedFromCombat,
            CleanupPending,
            Removed,
        };

        int handle = -1;
        int gang = -1;
        int side = 0; // 0 = attacker, 1 = defender
        int weapon = 0;
        int targetHandle = -1;
        State state = State::Alive;
        uint32_t nextTaskCheck = 0;

        // Saved before this mod changes per-ped relationships. Restored when
        // the ped is handed back to the game's normal population management.
        uint32_t originalRespect = 0;
        uint32_t originalLike = 0;
        uint32_t originalIgnore = 0;
        uint32_t originalDislike = 0;
        uint32_t originalHate = 0;
    };

    struct SpawnPoint
    {
        CVector position{};
        int nodeArea = -1;
        int nodeIndex = -1;
    };

    State m_state = State::Idle;
    bool m_failed = false;
    bool m_attackerWon = false;

    int m_zoneRuntimeIndex = -1;
    int m_zoneInfoIndex = -1;
    int m_attackerGang = -1;
    int m_defenderGang = -1;
    int m_countPerSide = 0;

    int m_x1 = 0, m_y1 = 0, m_z1 = 0;
    int m_x2 = 0, m_y2 = 0, m_z2 = 0;
    CVector m_center{};
    CVector m_streamingPoint{};

    std::vector<SpawnSpec> m_attackerSpecs;
    std::vector<SpawnSpec> m_defenderSpecs;
    std::vector<BattlePed> m_peds;
    std::vector<int> m_requestedModels;

    uint32_t m_loadingStartTime = 0;
    uint32_t m_nextLoadAttempt = 0;
    uint32_t m_nextCombatUpdate = 0;
    uint32_t m_lastProgressLog = 0;
    uint32_t m_battleDeadline = 0;
    int m_battleTimeLimitSeconds = 0;
    bool m_resourcesReady = false;

    std::mt19937 m_rng;

    bool ChooseSpecs();
    int ChooseGangModel(int gang);
    std::vector<int> BuildRandomWeaponPool() const;
    int ChooseWeapon(const std::vector<int>& pool);
    bool RequestStreamingResources();
    bool AreStreamingResourcesReady() const;
    bool ArePathNodesAvailable() const;
    bool TrySpawn();
    void CollectSpawnPoints(std::vector<SpawnPoint>& points, int needed) const;
    bool IsUsableSpawnPoint(const CVector& nodePosition, CVector& outGroundPosition) const;
    bool GetDenseSpawnPosition(const CVector& nodePosition, int indexAtNode,
                               CVector& outPosition) const;
    bool IsInsideBattleZone(const CVector& position, float tolerance) const;
    bool IsPedInsideBattleZone(const CPed& ped, float tolerance) const;

    void ClearBattleState();
    void SpawnPed(int gang, int side, const SpawnSpec& spec, const CVector& position);
    void RemoveBattlePed(BattlePed& ped);
    bool ClearAttackTask(CPed* ped);
    void UpdateCombat();
    void AssignTarget(BattlePed& ped, bool force = false);
    bool SetTarget(int side, CPed* source, CPed* target);
    bool IsBattlePedInCombat(int handle) const;
    int CountLiving(int side) const;
    void FinishBattle(bool attackerWon);

    CPed* GetPed(int handle) const;
    static void MakeAcquaintances(CPed* ped, int ownGang, int enemyGang);
    static const char* SideName(int side);
};

} // namespace exgw
