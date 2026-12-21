#pragma once

#include <cstdint>
#include <random>

namespace exgw
{

struct EnhancedZone;

enum class DynamicWarState
{
    Disabled,
    Waiting,
    SelectingZone,
    WarAnnounced,
    LoadingBattle,
    BattleActive,
    Resolving,
    Cleanup,
};

struct DynamicWarInfo
{
    int zoneRuntimeIndex = -1;
    int zoneInfoIndex = -1;
    int attackerGang = -1;
    int defenderGang = -1;
    bool attackerWon = false;
    uint32_t announcedAt = 0;
    uint32_t unattendedDeadline = 0;
};

class DynamicWarManager
{
public:
    static DynamicWarManager& Get();

    void Initialize();
    void Process();
    void OnGameSessionChanged();

    DynamicWarState GetState() const { return m_state; }
    const DynamicWarInfo& GetWar() const { return m_war; }
    bool IsBusy() const;
    bool IsRealBattleActive() const;
    bool IsEnabled() const;

private:
    DynamicWarState m_state = DynamicWarState::Disabled;
    DynamicWarInfo m_war;
    uint32_t m_nextWait = 0;
    bool m_resolved = false;
    bool m_originalWarPauseLogged = false;
    bool m_hooksInstalled = false;

    std::mt19937 m_rng;

    void InstallCJWarStartHooks();
    void EnterWaiting(uint32_t delayMs);
    void EnterSelecting();
    void SelectWar();
    void UpdateAnnounced();
    void UpdateLoadingBattle();
    void UpdateBattleActive();
    void UpdateRealBattle();
    void UpdateResolving();
    void UpdateCleanup();
    void BeginResolving(bool attackerWon);
    void AbortUnstartedWar();
    void AbortRealBattle();

    bool RollAttackerWin();
    int ChooseAttacker(int defenderGang);
    bool IsOriginalCJWarActive() const;
    bool PlayerHasReachedWarZone() const;
    bool IsCandidateZone(const struct EnhancedZone& zone) const;
    float HorizontalDistanceToZone(const struct EnhancedZone& zone) const;
};

} // namespace exgw
