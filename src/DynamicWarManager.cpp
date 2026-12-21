#include "DynamicWarManager.h"

#include "BattleManager.h"
#include "Config.h"
#include "Log.h"
#include "OriginalWar.h"
#include "ZoneManager.h"

#include "CHud.h"
#include "CPed.h"
#include "CTimer.h"
#include "common.h"

#include "enums/eTaskType.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "safetyhook.hpp"

namespace exgw
{

namespace
{
safetyhook::InlineHook* g_startOffensiveHook = nullptr;
safetyhook::InlineHook* g_startDefensiveHook = nullptr;
uint32_t g_lastBlockedStartLog = 0;

void LogBlockedCJStart()
{
    const uint32_t now = CTimer::m_snTimeInMilliseconds;
    if (now - g_lastBlockedStartLog > 2000u)
    {
        g_lastBlockedStartLog = now;
        Log("Blocked original CJ war start while an Enhanced real battle is active");
    }
}

void ShowWarNotification(const EnhancedZone& zone, const char* event)
{
    if (!ConfigManager::Get().showWarNotifications)
        return;

    std::string zoneDisplay = zone.label;
    if (!zone.textLabel.empty() && zone.textLabel != zone.label)
        zoneDisplay += " (" + zone.textLabel + ")";

    char message[320] = {};
    std::snprintf(message, sizeof(message), "Gang war %s in zone %s",
        event, zoneDisplay.c_str());

    // The standard GTA SA help message is the top-left black box. The game
    // copies this text, so the temporary buffer is safe.
    CHud::SetHelpMessage(message, true, false, false);
    Log("War notification: %s", message);
}

void __cdecl HookedStartOffensiveGangWar()
{
    if (OriginalWar::IsNewCJWarBlocked())
    {
        LogBlockedCJStart();
        return;
    }
    if (g_startOffensiveHook)
        g_startOffensiveHook->unsafe_ccall();
}

void __cdecl HookedStartDefensiveGangWar()
{
    if (OriginalWar::IsNewCJWarBlocked())
    {
        LogBlockedCJStart();
        return;
    }
    if (g_startDefensiveHook)
        g_startDefensiveHook->unsafe_ccall();
}
} // namespace

DynamicWarManager& DynamicWarManager::Get()
{
    static DynamicWarManager instance;
    return instance;
}

bool DynamicWarManager::IsEnabled() const
{
    return ConfigManager::Get().dynamicWarEnabled;
}

bool DynamicWarManager::IsBusy() const
{
    return m_state != DynamicWarState::Disabled && m_state != DynamicWarState::Waiting;
}

bool DynamicWarManager::IsRealBattleActive() const
{
    return m_state == DynamicWarState::LoadingBattle || m_state == DynamicWarState::BattleActive;
}

bool DynamicWarManager::IsOriginalCJWarActive() const
{
    return OriginalWar::IsCJWarActive();
}

void DynamicWarManager::InstallCJWarStartHooks()
{
    if (m_hooksInstalled)
        return;

    auto offensive = safetyhook::InlineHook::create(
        reinterpret_cast<void*>(static_cast<uintptr_t>(0x446050)),
        reinterpret_cast<void*>(&HookedStartOffensiveGangWar));
    if (!offensive)
    {
        Log("WARNING failed to install StartOffensiveGangWar hook (error=%d)",
            static_cast<int>(offensive.error().type));
    }
    else
    {
        g_startOffensiveHook = new safetyhook::InlineHook(std::move(*offensive));
    }

    auto defensive = safetyhook::InlineHook::create(
        reinterpret_cast<void*>(static_cast<uintptr_t>(0x444300)),
        reinterpret_cast<void*>(&HookedStartDefensiveGangWar));
    if (!defensive)
    {
        Log("WARNING failed to install StartDefensiveGangWar hook (error=%d)",
            static_cast<int>(defensive.error().type));
    }
    else
    {
        g_startDefensiveHook = new safetyhook::InlineHook(std::move(*defensive));
    }

    m_hooksInstalled = true;
    Log("CJ war start conflict hooks installed: offensive=%d defensive=%d",
        g_startOffensiveHook ? 1 : 0, g_startDefensiveHook ? 1 : 0);
}

void DynamicWarManager::Initialize()
{
    m_rng.seed(static_cast<uint32_t>(GetTickCount()) ^ static_cast<uint32_t>(CTimer::m_snTimeInMilliseconds));
    m_state = ConfigManager::Get().dynamicWarEnabled
        ? DynamicWarState::Waiting
        : DynamicWarState::Disabled;
    m_nextWait = 0;
    m_war = {};
    m_resolved = false;

    if (ConfigManager::Get().dynamicWarEnabled)
        InstallCJWarStartHooks();

    Log("DynamicWarManager initialized: state=%d", static_cast<int>(m_state));
}

void DynamicWarManager::OnGameSessionChanged()
{
    BattleManager::Get().ResetForGameSession();
    OriginalWar::BlockNewCJWarStart(false);

    for (auto& zone : ZoneManager::Get().ZonesMutable())
        zone.dynamicWarActive = false;

    m_war = {};
    m_resolved = false;
    m_nextWait = 0;
    m_originalWarPauseLogged = false;
    m_state = ConfigManager::Get().dynamicWarEnabled
        ? DynamicWarState::Waiting
        : DynamicWarState::Disabled;

    Log("DynamicWar state reset for a new game session: state=%d", static_cast<int>(m_state));
}

void DynamicWarManager::Process()
{
    if (!IsEnabled())
    {
        m_state = DynamicWarState::Disabled;
        return;
    }

    if (m_state == DynamicWarState::Disabled)
        m_state = DynamicWarState::Waiting;

    if (!ZoneManager::Get().IsReady())
        return;

    if (!FindPlayerPed())
        return;

    const uint32_t now = CTimer::m_snTimeInMilliseconds;

    switch (m_state)
    {
    case DynamicWarState::Disabled:
        break;

    case DynamicWarState::Waiting:
        if (IsOriginalCJWarActive())
        {
            if (!m_originalWarPauseLogged)
            {
                Log("Original CJ war is active; Enhanced dynamic scheduling paused");
                m_originalWarPauseLogged = true;
            }
            m_nextWait = now + 1000u;
            return;
        }
        m_originalWarPauseLogged = false;

        if (m_nextWait == 0)
        {
            EnterWaiting(static_cast<uint32_t>(ConfigManager::Get().firstWarDelaySeconds) * 1000u);
            return;
        }
        if (now < m_nextWait)
            return;
        m_state = DynamicWarState::SelectingZone;
        break;

    case DynamicWarState::SelectingZone:
        SelectWar();
        break;

    case DynamicWarState::WarAnnounced:
        UpdateAnnounced();
        break;

    case DynamicWarState::LoadingBattle:
    case DynamicWarState::BattleActive:
        UpdateRealBattle();
        break;

    case DynamicWarState::Resolving:
        UpdateResolving();
        break;

    case DynamicWarState::Cleanup:
        UpdateCleanup();
        break;
    }
}

void DynamicWarManager::EnterWaiting(uint32_t delayMs)
{
    m_state = DynamicWarState::Waiting;
    m_nextWait = CTimer::m_snTimeInMilliseconds + delayMs;
    m_war = {};
    m_resolved = false;
}

bool DynamicWarManager::IsCandidateZone(const EnhancedZone& zone) const
{
    const auto& config = ConfigManager::Get();
    if (!zone.isGangTerritory || !zone.infoUnique || zone.dynamicWarActive)
        return false;
    if (zone.ownerGang < 0 || !config.IsGangAllowedAsDynamicParticipant(zone.ownerGang))
        return false;
    if (zone.x2 <= zone.x1 || zone.y2 <= zone.y1)
        return false;
    if (zone.zoneInfoIndex < 0 || zone.zoneInfoIndex >= GetZoneArrayCapacity())
        return false;
    return zone.gangStrength > 0;
}

int DynamicWarManager::ChooseAttacker(int defenderGang)
{
    std::vector<int> gangs;
    for (int gang = 0; gang < kNumGangs; ++gang)
    {
        if (gang == defenderGang)
            continue;
        if (ConfigManager::Get().IsGangAllowedAsDynamicParticipant(gang))
            gangs.push_back(gang);
    }

    if (gangs.empty())
        return -1;

    std::uniform_int_distribution<size_t> distribution(0, gangs.size() - 1);
    return gangs[distribution(m_rng)];
}

void DynamicWarManager::SelectWar()
{
    if (IsOriginalCJWarActive())
    {
        Log("Dynamic war selection postponed: original CJ war started before selection");
        EnterWaiting(static_cast<uint32_t>(ConfigManager::Get().warIntervalSeconds) * 1000u);
        return;
    }

    auto& zones = ZoneManager::Get();

    // CJ wars modify ZoneInfo densities outside our manager. Read the final
    // ownership back before choosing the next Enhanced war.
    zones.SyncOwnershipFromEngine();

    std::vector<int> candidates;

    for (const auto& zone : zones.Zones())
    {
        if (IsCandidateZone(zone))
            candidates.push_back(zone.runtimeIndex);
    }

    if (candidates.empty())
    {
        Log("Dynamic war selection skipped: no valid territory candidate");
        EnterWaiting(static_cast<uint32_t>(ConfigManager::Get().warIntervalSeconds) * 1000u);
        return;
    }

    int runtimeIndex = -1;
    bool selectedNearbyForTest = false;
    if (ConfigManager::Get().preferNearbyTestZone)
    {
        if (CPed* player = FindPlayerPed())
        {
            const int playerZoneVector = zones.FindZoneAtPosition(player->GetPosition());
            int playerZoneRuntime = -1;
            if (playerZoneVector >= 0 &&
                playerZoneVector < static_cast<int>(zones.Zones().size()))
            {
                playerZoneRuntime = zones.Zones()[playerZoneVector].runtimeIndex;
            }

            if (playerZoneRuntime >= 0 &&
                std::find(candidates.begin(), candidates.end(), playerZoneRuntime) != candidates.end())
            {
                runtimeIndex = playerZoneRuntime;
                selectedNearbyForTest = true;
            }
            else
            {
                float bestDistance = std::numeric_limits<float>::max();
                for (int candidate : candidates)
                {
                    const EnhancedZone* candidateZone = zones.GetByRuntimeIndex(candidate);
                    if (!candidateZone)
                        continue;
                    const float distance = HorizontalDistanceToZone(*candidateZone);
                    if (distance < bestDistance)
                    {
                        bestDistance = distance;
                        runtimeIndex = candidate;
                    }
                }
                selectedNearbyForTest = runtimeIndex >= 0;
            }
        }
    }

    if (runtimeIndex < 0)
    {
        std::uniform_int_distribution<size_t> zoneDistribution(0, candidates.size() - 1);
        runtimeIndex = candidates[zoneDistribution(m_rng)];
    }

    EnhancedZone* zone = zones.GetByRuntimeIndex(runtimeIndex);
    if (!zone)
    {
        EnterWaiting(static_cast<uint32_t>(ConfigManager::Get().warIntervalSeconds) * 1000u);
        return;
    }

    const int attacker = ChooseAttacker(zone->ownerGang);
    if (attacker < 0)
    {
        Log("Dynamic war selection skipped: no valid attacker for defender gang %d", zone->ownerGang);
        EnterWaiting(static_cast<uint32_t>(ConfigManager::Get().warIntervalSeconds) * 1000u);
        return;
    }

    const uint32_t now = CTimer::m_snTimeInMilliseconds;
    m_war = {};
    m_war.zoneRuntimeIndex = zone->runtimeIndex;
    m_war.zoneInfoIndex = zone->zoneInfoIndex;
    m_war.attackerGang = attacker;
    m_war.defenderGang = zone->ownerGang;
    m_war.announcedAt = now;
    m_war.unattendedDeadline = now +
        static_cast<uint32_t>(ConfigManager::Get().unattendedWarSeconds) * 1000u;
    m_resolved = false;

    zone->dynamicWarActive = true;
    m_state = DynamicWarState::WarAnnounced;

    Log("Dynamic war selected: zone=%s text=%s runtime=%d zoneInfo=%d attacker=%d defender=%d "
        "center=(%.1f,%.1f,%.1f) bounds=(%d,%d,%d)-(%d,%d,%d) candidates=%zu nearbyTest=%d",
        zone->label.c_str(), zone->textLabel.c_str(), zone->runtimeIndex, zone->zoneInfoIndex,
        attacker, m_war.defenderGang,
        (zone->x1 + zone->x2) * 0.5f, (zone->y1 + zone->y2) * 0.5f, (zone->z1 + zone->z2) * 0.5f,
        zone->x1, zone->y1, zone->z1, zone->x2, zone->y2, zone->z2,
        candidates.size(), selectedNearbyForTest ? 1 : 0);

    if (CPed* player = FindPlayerPed())
    {
        const CVector position = player->GetPosition();
        const int playerZoneVector = zones.FindZoneAtPosition(position);
        const char* playerZoneLabel = "none";
        if (playerZoneVector >= 0 &&
            playerZoneVector < static_cast<int>(zones.Zones().size()))
        {
            playerZoneLabel = zones.Zones()[playerZoneVector].label.c_str();
        }

        Log("Player position at war selection: player=(%.2f,%.2f,%.2f) playerZone=%s target=%s "
            "distanceToZone=%.1f triggerRadius=%.1f",
            position.x, position.y, position.z, playerZoneLabel, zone->label.c_str(),
            HorizontalDistanceToZone(*zone), ConfigManager::Get().playerActivationDistance);
    }

    ShowWarNotification(*zone, "started");
}

float DynamicWarManager::HorizontalDistanceToZone(const EnhancedZone& zone) const
{
    CPed* player = FindPlayerPed();
    if (!player)
        return std::numeric_limits<float>::max();

    const CVector position = player->GetPosition();
    const float dx = std::max({ 0.0f,
        static_cast<float>(zone.x1) - position.x,
        position.x - static_cast<float>(zone.x2) });
    const float dy = std::max({ 0.0f,
        static_cast<float>(zone.y1) - position.y,
        position.y - static_cast<float>(zone.y2) });
    return std::sqrt(dx * dx + dy * dy);
}

bool DynamicWarManager::PlayerHasReachedWarZone() const
{
    CPed* player = FindPlayerPed();
    if (!player)
        return false;

    const EnhancedZone* zone = ZoneManager::Get().GetByRuntimeIndex(m_war.zoneRuntimeIndex);
    if (!zone)
        return false;

    // Trigger by real horizontal proximity to the target territory rectangle.
    // Adjacent-zone membership is deliberately not used for real battle
    // activation. A value of 0 means only inside the target Zone.
    return HorizontalDistanceToZone(*zone) <= ConfigManager::Get().playerActivationDistance;
}

bool DynamicWarManager::RollAttackerWin()
{
    std::uniform_int_distribution<int> distribution(1, 100);
    return distribution(m_rng) <= ConfigManager::Get().attackerWinChancePercent;
}

void DynamicWarManager::UpdateAnnounced()
{
    EnhancedZone* zone = ZoneManager::Get().GetByRuntimeIndex(m_war.zoneRuntimeIndex);
    if (!zone)
    {
        AbortUnstartedWar();
        return;
    }

    if (IsOriginalCJWarActive())
    {
        Log("Dynamic war announced at %s postponed because the original CJ war started",
            zone->label.c_str());
        AbortUnstartedWar();
        return;
    }

    const uint32_t now = CTimer::m_snTimeInMilliseconds;
    if (ConfigManager::Get().enableRealBattle && PlayerHasReachedWarZone())
    {
        CPed* player = FindPlayerPed();
        if (player)
        {
            auto& diagnosticZones = ZoneManager::Get();
            const CVector position = player->GetPosition();
            const bool insideTarget = diagnosticZones.IsPointInsideZone(*zone, position);

            const int playerZoneVector = diagnosticZones.FindZoneAtPosition(position);
            const EnhancedZone* playerZone = nullptr;
            if (playerZoneVector >= 0 &&
                playerZoneVector < static_cast<int>(diagnosticZones.Zones().size()))
            {
                playerZone = &diagnosticZones.Zones()[playerZoneVector];
            }
            const char* playerZoneLabel = playerZone ? playerZone->label.c_str() : "none";

            const float distanceToTarget = HorizontalDistanceToZone(*zone);
            const float triggerRadius = ConfigManager::Get().playerActivationDistance;
            const char* reason = insideTarget ? "inside" : "proximity";

            Log("Player reached the war zone; starting real battle loading "
                "(player=(%.2f,%.2f,%.2f) playerZone=%s target=%s reason=%s "
                "distanceToZone=%.1f triggerRadius=%.1f)",
                position.x, position.y, position.z,
                playerZoneLabel, zone->label.c_str(), reason,
                distanceToTarget, triggerRadius);
        }
        else
        {
            Log("Player reached the war zone; starting real battle loading (player unavailable)");
        }

        OriginalWar::BlockNewCJWarStart(true);
        const bool began = BattleManager::Get().Begin(
            *zone, m_war.attackerGang, m_war.defenderGang,
            ConfigManager::Get().npcCountPerSide);

        if (!began)
        {
            Log("Battle could not begin; falling back to unattended resolution");
            OriginalWar::BlockNewCJWarStart(false);
            BattleManager::Get().Stop(true);
            BeginResolving(RollAttackerWin());
            return;
        }

        m_state = DynamicWarState::LoadingBattle;
        return;
    }

    if (now >= m_war.unattendedDeadline)
    {
        const bool attackerWin = RollAttackerWin();
        Log("Unattended war timer expired: %s wins", attackerWin ? "attacker" : "defender");
        BeginResolving(attackerWin);
    }
}

void DynamicWarManager::UpdateRealBattle()
{
    if (IsOriginalCJWarActive())
    {
        Log("WARNING original CJ war became active during an Enhanced real battle; aborting Enhanced battle");
        AbortRealBattle();
        return;
    }

    auto& battle = BattleManager::Get();
    battle.Update();

    if (battle.GetState() == BattleManager::State::Finished)
    {
        if (battle.Failed())
        {
            Log("Enhanced battle failed; falling back to unattended result");
            BeginResolving(RollAttackerWin());
        }
        else
        {
            BeginResolving(battle.AttackerWon());
        }
        return;
    }

    m_state = battle.IsActive()
        ? DynamicWarState::BattleActive
        : DynamicWarState::LoadingBattle;
}

void DynamicWarManager::BeginResolving(bool attackerWon)
{
    m_war.attackerWon = attackerWon;
    m_resolved = false;
    m_state = DynamicWarState::Resolving;
}

void DynamicWarManager::UpdateResolving()
{
    if (m_resolved)
    {
        m_state = DynamicWarState::Cleanup;
        return;
    }

    EnhancedZone* zone = ZoneManager::Get().GetByRuntimeIndex(m_war.zoneRuntimeIndex);
    if (!zone)
    {
        Log("WARNING resolution skipped: war zone runtime=%d no longer exists", m_war.zoneRuntimeIndex);
        m_resolved = true;
        m_state = DynamicWarState::Cleanup;
        return;
    }

    const int winnerGang = m_war.attackerWon ? m_war.attackerGang : m_war.defenderGang;
    ZoneManager::Get().SetZoneOwner(zone->runtimeIndex, winnerGang, zone->gangStrength, true);

    Log("War ended: zone=%s runtime=%d zoneInfo=%d attacker=%d defender=%d winner=%d attackerWon=%d",
        zone->label.c_str(), zone->runtimeIndex, zone->zoneInfoIndex,
        m_war.attackerGang, m_war.defenderGang, winnerGang, m_war.attackerWon ? 1 : 0);
    ShowWarNotification(*zone, "ended");

    m_resolved = true;
    m_state = DynamicWarState::Cleanup;
}

void DynamicWarManager::UpdateCleanup()
{
    // Normal battle completion: do not delete surviving NPCs. Hand them back to
    // the game's normal population streaming so they fade out naturally when
    // CJ leaves, instead of vanishing instantly when the war ends.
    BattleManager::Get().Release();
    OriginalWar::BlockNewCJWarStart(false);

    if (EnhancedZone* zone = ZoneManager::Get().GetByRuntimeIndex(m_war.zoneRuntimeIndex))
        zone->dynamicWarActive = false;

    Log("Dynamic war cleanup complete: zoneRuntime=%d", m_war.zoneRuntimeIndex);

    const uint32_t interval = static_cast<uint32_t>(ConfigManager::Get().warIntervalSeconds) * 1000u;
    EnterWaiting(interval);
}

void DynamicWarManager::AbortUnstartedWar()
{
    if (EnhancedZone* zone = ZoneManager::Get().GetByRuntimeIndex(m_war.zoneRuntimeIndex))
    {
        ShowWarNotification(*zone, "ended");
        zone->dynamicWarActive = false;
    }

    OriginalWar::BlockNewCJWarStart(false);
    EnterWaiting(static_cast<uint32_t>(ConfigManager::Get().warIntervalSeconds) * 1000u);
    Log("Unstarted dynamic war aborted; waiting for the next interval");
}

void DynamicWarManager::AbortRealBattle()
{
    BattleManager::Get().Stop(true);
    OriginalWar::BlockNewCJWarStart(false);

    if (EnhancedZone* zone = ZoneManager::Get().GetByRuntimeIndex(m_war.zoneRuntimeIndex))
    {
        ShowWarNotification(*zone, "ended");
        zone->dynamicWarActive = false;
    }

    Log("Enhanced real battle aborted because the original CJ war took the battlefield");
    EnterWaiting(static_cast<uint32_t>(ConfigManager::Get().warIntervalSeconds) * 1000u);
}

} // namespace exgw
