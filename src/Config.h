#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace exgw
{

struct GangConfig
{
    bool canFightWith = true;
    bool showOnMap = false;
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint32_t attackBlip = 19;
};

class ConfigManager
{
public:
    static ConfigManager& Get();

    bool Load();
    void ResetDefaults();

    // [DynamicWar]
    bool dynamicWarEnabled = true;
    int firstWarDelaySeconds = 30;
    int warIntervalSeconds = 30;
    int unattendedWarSeconds = 120;
    int battleTimeLimitSeconds = 180;
    int attackerWinChancePercent = 50;
    int npcCountPerSide = 8;
    bool showNpcBlips = true;
    bool showWarNotifications = true;
    float playerActivationDistance = 50.0f;
    float battleSpawnClusterRadius = 35.0f;
    int maxNPCsPerNode = 4;
    bool randomNpcWeapons = true;
    std::vector<int> randomWeaponIDs;
    int randomNPCArmorChance = 20;
    bool enableRealBattle = true;
    bool preferNearbyTestZone = false;

    // [ZoneSettings]
    bool enableOriginalGangZones = true;
    bool logZoneDetails = false;

    std::array<GangConfig, 10> gangs{};
    std::unordered_map<std::wstring, bool> whitelist;
    std::unordered_map<std::wstring, int> zoneStrength;

    bool IsZoneWhitelisted(const std::string& infoLabel,
                           const std::string& textLabel,
                           const std::string& stableId) const;
    int GetZoneStrength(const std::string& infoLabel,
                        const std::string& textLabel,
                        const std::string& stableId,
                        int fallback) const;

    bool IsGangColorVisible(int gang) const;
    bool IsGangAllowedAsDynamicParticipant(int gang) const;
    uint32_t GetGangBlipColour(int gang) const;

private:
    struct IniSection
    {
        std::unordered_map<std::wstring, std::wstring> values;
    };

    std::wstring m_primaryPath;
    std::wstring m_legacyPath;
    std::unordered_map<std::wstring, IniSection> m_primarySections;
    std::unordered_map<std::wstring, IniSection> m_legacySections;

    void LoadIniFile(const std::wstring& path,
                     std::unordered_map<std::wstring, IniSection>& sections);
    const std::wstring* FindString(const wchar_t* section, const wchar_t* key) const;
    std::wstring GetString(const wchar_t* section, const wchar_t* key,
                           const wchar_t* fallback = L"") const;
    bool HasKey(const wchar_t* section, const wchar_t* key) const;
    int GetInt(const wchar_t* section, const wchar_t* key, int fallback) const;
    float GetFloat(const wchar_t* section, const wchar_t* key, float fallback) const;
    void LoadGangs();
    void LoadDynamicWar();
    void LoadZoneSettings();
    void LoadZoneMaps();
};

} // namespace exgw
