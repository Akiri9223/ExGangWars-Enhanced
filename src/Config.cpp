#include "Config.h"

#include "Log.h"

#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <sstream>
#include <string>

namespace exgw
{

namespace
{
std::wstring Trim(const std::wstring& value)
{
    size_t begin = 0;
    while (begin < value.size() && std::iswspace(value[begin]))
        ++begin;
    size_t end = value.size();
    while (end > begin && std::iswspace(value[end - 1]))
        --end;
    return value.substr(begin, end - begin);
}

std::vector<int> ParseWeaponIDs(const std::wstring& value)
{
    std::vector<int> ids;
    std::wstringstream stream(value);
    std::wstring token;
    while (std::getline(stream, token, L','))
    {
        token = Trim(token);
        if (token.empty())
            continue;

        wchar_t* end = nullptr;
        const long parsed = wcstol(token.c_str(), &end, 10);
        if (end == token.c_str())
            continue;
        ids.push_back(static_cast<int>(parsed));
    }
    return ids;
}

std::wstring ToUpper(std::wstring value)
{
    for (auto& ch : value)
        ch = static_cast<wchar_t>(std::towupper(ch));
    return value;
}

std::wstring ModuleDirectory()
{
    wchar_t modulePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, modulePath, MAX_PATH);
    std::wstring path = modulePath;
    const auto slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos)
        path.resize(slash + 1);
    else
        path.clear();
    return path;
}

bool FileExists(const std::wstring& path)
{
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::wstring ChooseFilePath(const std::wstring& fileName)
{
    const std::wstring nextToExe = ModuleDirectory() + fileName;
    if (FileExists(nextToExe))
        return nextToExe;

    const std::wstring current = fileName;
    if (FileExists(current))
        return current;

    // The game expects both files in its root. Keep this fallback even if the
    // plugin was loaded before the working directory settled.
    return nextToExe;
}

std::wstring ToUpperString(const std::string& value)
{
    std::wstring result;
    result.reserve(value.size());
    for (unsigned char ch : value)
        result.push_back(static_cast<wchar_t>(std::towupper(ch)));
    return result;
}
} // namespace

ConfigManager& ConfigManager::Get()
{
    static ConfigManager instance;
    return instance;
}

void ConfigManager::ResetDefaults()
{
    dynamicWarEnabled = true;
    firstWarDelaySeconds = 30;
    warIntervalSeconds = 30;
    unattendedWarSeconds = 120;
    battleTimeLimitSeconds = 180;
    attackerWinChancePercent = 50;
    npcCountPerSide = 8;
    showNpcBlips = true;
    showWarNotifications = true;
    playerActivationDistance = 50.0f;
    battleSpawnClusterRadius = 35.0f;
    maxNPCsPerNode = 4;
    randomNpcWeapons = true;
    randomWeaponIDs = { 22, 24, 25, 26, 28, 29, 30, 31, 32, 17 };
    randomNPCArmorChance = 20;
    enableRealBattle = true;
    preferNearbyTestZone = false;

    enableOriginalGangZones = true;
    logZoneDetails = false;

    const uint32_t defaultColours[10] = {
        0xC800C8, 0x46C800, 0xFFC800, 0x0000C8, 0xFFDCBE,
        0xC8C8C8, 0xF08CF0, 0x00C8FF, 0x000000, 0x000000
    };
    const uint32_t defaultBlips[10] = { 59, 19, 60, 61, 19, 19, 19, 58, 19, 19 };

    for (int i = 0; i < 10; ++i)
    {
        gangs[i].canFightWith = true;
        gangs[i].attackBlip = defaultBlips[i];
        const uint32_t colour = defaultColours[i];
        gangs[i].r = static_cast<uint8_t>((colour >> 16) & 0xFF);
        gangs[i].g = static_cast<uint8_t>((colour >> 8) & 0xFF);
        gangs[i].b = static_cast<uint8_t>(colour & 0xFF);
        gangs[i].showOnMap = colour != 0;
    }
    gangs[1].canFightWith = false; // Grove Street cannot be an original CJ target.

    whitelist.clear();
    zoneStrength.clear();
}

bool ConfigManager::Load()
{
    ResetDefaults();

    m_primaryPath = ChooseFilePath(L"ExGangWarsEnhanced.ini");
    m_legacyPath = ChooseFilePath(L"ExGangWars.ini");

    m_primarySections.clear();
    m_legacySections.clear();
    LoadIniFile(m_primaryPath, m_primarySections);
    if (!m_legacyPath.empty() && _wcsicmp(m_legacyPath.c_str(), m_primaryPath.c_str()) != 0)
        LoadIniFile(m_legacyPath, m_legacySections);

    LoadGangs();
    LoadDynamicWar();
    LoadZoneSettings();
    LoadZoneMaps();

    Log("Config loaded: ExGangWarsEnhanced.ini with ExGangWars.ini fallback");
    Log("DynamicWar: enabled=%d firstDelay=%d interval=%d unattended=%d battleLimit=%d attackerWin=%d%% "
        "npcs=%d maxPerNode=%d markers=%d warNotify=%d armorChance=%d%% weapons=%d weaponIds=%zu "
        "activation=%.1f spawnRadius=%.1f realBattle=%d preferNearby=%d",
        dynamicWarEnabled ? 1 : 0, firstWarDelaySeconds, warIntervalSeconds, unattendedWarSeconds,
        battleTimeLimitSeconds, attackerWinChancePercent, npcCountPerSide, maxNPCsPerNode,
        showNpcBlips ? 1 : 0, showWarNotifications ? 1 : 0, randomNPCArmorChance,
        randomNpcWeapons ? 1 : 0, randomWeaponIDs.size(),
        playerActivationDistance, battleSpawnClusterRadius, enableRealBattle ? 1 : 0,
        preferNearbyTestZone ? 1 : 0);
    Log("ZoneSettings: originalGangZones=%d whitelist=%zu strengths=%zu",
        enableOriginalGangZones ? 1 : 0, whitelist.size(), zoneStrength.size());
    return true;
}

void ConfigManager::LoadIniFile(const std::wstring& path,
                                std::unordered_map<std::wstring, IniSection>& sections)
{
    if (path.empty())
        return;

    // GetPrivateProfileSection needs a fixed buffer. 64 KiB is plenty for the
    // section sizes used by this mod.
    std::wstring buffer(32768, L'\0');
    for (int pass = 0; pass < 2; ++pass)
    {
        // Section names can be enumerated with GetPrivateProfileSectionNames.
        std::wstring names(8192, L'\0');
        const DWORD namesLength = GetPrivateProfileSectionNamesW(
            names.data(), static_cast<DWORD>(names.size()), path.c_str());
        if (namesLength == 0)
            break;

        const wchar_t* name = names.c_str();
        while (*name)
        {
            const std::wstring sectionName = name;
            name += wcslen(name) + 1;

            buffer.assign(32768, L'\0');
            DWORD length = GetPrivateProfileSectionW(
                sectionName.c_str(), buffer.data(),
                static_cast<DWORD>(buffer.size()), path.c_str());
            if (length >= buffer.size() - 2)
            {
                buffer.assign(131072, L'\0');
                length = GetPrivateProfileSectionW(
                    sectionName.c_str(), buffer.data(),
                    static_cast<DWORD>(buffer.size()), path.c_str());
            }

            IniSection section;
            const wchar_t* line = buffer.c_str();
            while (*line)
            {
                const std::wstring entry = line;
                line += wcslen(line) + 1;

                const auto equal = entry.find(L'=');
                if (equal == std::wstring::npos)
                    continue;

                std::wstring key = ToUpper(Trim(entry.substr(0, equal)));
                if (key.empty())
                    continue;

                std::wstring value = Trim(entry.substr(equal + 1));
                section.values[key] = value;
            }

            sections[ToUpper(sectionName)] = std::move(section);
        }
        break;
    }

    Log("INI read completed: %zu sections", sections.size());
}

const std::wstring* ConfigManager::FindString(const wchar_t* section, const wchar_t* key) const
{
    const std::wstring sectionKey = ToUpper(section);
    const std::wstring valueKey = ToUpper(key);

    for (const auto* sections : { &m_primarySections, &m_legacySections })
    {
        const auto sectionIt = sections->find(sectionKey);
        if (sectionIt == sections->end())
            continue;

        const auto valueIt = sectionIt->second.values.find(valueKey);
        if (valueIt != sectionIt->second.values.end())
            return &valueIt->second;
    }
    return nullptr;
}

std::wstring ConfigManager::GetString(const wchar_t* section, const wchar_t* key,
                                     const wchar_t* fallback) const
{
    const std::wstring* value = FindString(section, key);
    return value ? *value : std::wstring(fallback);
}

bool ConfigManager::HasKey(const wchar_t* section, const wchar_t* key) const
{
    return FindString(section, key) != nullptr;
}

int ConfigManager::GetInt(const wchar_t* section, const wchar_t* key, int fallback) const
{
    const std::wstring* value = FindString(section, key);
    if (!value || value->empty())
        return fallback;

    wchar_t* end = nullptr;
    const long parsed = wcstol(value->c_str(), &end, 0);
    if (end == value->c_str())
        return fallback;
    return static_cast<int>(parsed);
}

float ConfigManager::GetFloat(const wchar_t* section, const wchar_t* key, float fallback) const
{
    const std::wstring* value = FindString(section, key);
    if (!value || value->empty())
        return fallback;

    wchar_t* end = nullptr;
    const double parsed = wcstod(value->c_str(), &end);
    if (end == value->c_str())
        return fallback;
    return static_cast<float>(parsed);
}

void ConfigManager::LoadGangs()
{
    for (int i = 0; i < 10; ++i)
    {
        wchar_t section[16];
        swprintf_s(section, L"Gang%d", i + 1);

        if (i != 1)
            gangs[i].canFightWith = GetInt(section, L"CanFightWith", gangs[i].canFightWith ? 1 : 0) != 0;
        else
            gangs[i].canFightWith = false;

        // The primary file normally carries the same [GangN] sections as the
        // original ExGangWars.ini. The legacy file is read only as a fallback,
        // so existing colour configurations keep working without duplication.
        const std::wstring* colourText = FindString(section, L"TurfColour");
        if (colourText && !colourText->empty())
        {
            wchar_t* end = nullptr;
            const uint32_t colour = static_cast<uint32_t>(wcstoul(colourText->c_str(), &end, 0));
            if (end != colourText->c_str())
            {
                gangs[i].r = static_cast<uint8_t>((colour >> 16) & 0xFF);
                gangs[i].g = static_cast<uint8_t>((colour >> 8) & 0xFF);
                gangs[i].b = static_cast<uint8_t>(colour & 0xFF);
                gangs[i].showOnMap = colour != 0;
            }
        }

        gangs[i].attackBlip = static_cast<uint32_t>(
            GetInt(section, L"AttackBlip", static_cast<int>(gangs[i].attackBlip)));
    }
}

void ConfigManager::LoadDynamicWar()
{
    const wchar_t* section = L"DynamicWar";
    dynamicWarEnabled = GetInt(section, L"Enabled", dynamicWarEnabled ? 1 : 0) != 0;
    firstWarDelaySeconds = std::clamp(
        GetInt(section, L"FirstWarDelaySeconds", firstWarDelaySeconds), 0, 3600);
    warIntervalSeconds = std::clamp(GetInt(section, L"WarIntervalSeconds", warIntervalSeconds), 0, 3600);
    unattendedWarSeconds = std::clamp(GetInt(section, L"UnattendedWarSeconds", unattendedWarSeconds), 1, 3600);
    battleTimeLimitSeconds = std::clamp(
        GetInt(section, L"BattleTimeLimitSeconds", battleTimeLimitSeconds), 0, 7200);
    attackerWinChancePercent = std::clamp(
        GetInt(section, L"UnattendedAttackerWinChance", attackerWinChancePercent), 0, 100);
    npcCountPerSide = std::max(1, GetInt(section, L"NPCCountPerSide", npcCountPerSide));
    showNpcBlips = GetInt(section, L"ShowNPCBlips", showNpcBlips ? 1 : 0) != 0;
    showWarNotifications = GetInt(section, L"ShowWarNotifications", showWarNotifications ? 1 : 0) != 0;
    playerActivationDistance = std::max(0.0f,
        GetFloat(section, L"PlayerActivationDistance", playerActivationDistance));
    battleSpawnClusterRadius = std::clamp(
        GetFloat(section, L"BattleSpawnClusterRadius", battleSpawnClusterRadius), 5.0f, 200.0f);
    maxNPCsPerNode = std::clamp(
        GetInt(section, L"BattleMaxNPCsPerNode", maxNPCsPerNode), 1, 16);
    randomNpcWeapons = GetInt(section, L"RandomNPCWeapons", randomNpcWeapons ? 1 : 0) != 0;
    if (const std::wstring* weaponList = FindString(section, L"RandomWeaponIDs"))
        randomWeaponIDs = ParseWeaponIDs(*weaponList);
    randomNPCArmorChance = std::clamp(
        GetInt(section, L"RandomNPCArmorChance", randomNPCArmorChance), 0, 100);
    enableRealBattle = GetInt(section, L"EnableRealBattle", enableRealBattle ? 1 : 0) != 0;
    preferNearbyTestZone = GetInt(section, L"PreferNearbyTestZone", preferNearbyTestZone ? 1 : 0) != 0;
}

void ConfigManager::LoadZoneSettings()
{
    const wchar_t* section = L"ZoneSettings";
    enableOriginalGangZones = GetInt(section, L"EnableOriginalGangZones", enableOriginalGangZones ? 1 : 0) != 0;
    logZoneDetails = GetInt(section, L"LogZoneDetails", logZoneDetails ? 1 : 0) != 0;
}

void ConfigManager::LoadZoneMaps()
{
    const auto loadMap = [this](const wchar_t* sectionName, bool isStrength) {
        const std::wstring sectionKey = ToUpper(sectionName);
        const auto sectionIt = m_primarySections.find(sectionKey);
        if (sectionIt == m_primarySections.end())
            return;

        for (const auto& [rawKey, rawValue] : sectionIt->second.values)
        {
            std::wstring key = Trim(rawKey);
            if (key.empty())
                continue;

            wchar_t* end = nullptr;
            const long value = wcstol(rawValue.c_str(), &end, 0);
            if (end == rawValue.c_str())
                continue;

            if (isStrength)
                zoneStrength[key] = static_cast<int>(std::clamp<long>(value, 1, 255));
            else
                whitelist[key] = value != 0;
        }
    };

    loadMap(L"EnhancedZones", false);
    loadMap(L"ZoneStrength", true);
}

bool ConfigManager::IsZoneWhitelisted(const std::string& infoLabel,
                                      const std::string& textLabel,
                                      const std::string& stableId) const
{
    if (whitelist.empty())
        return false;

    const std::wstring stableKey = ToUpperString(stableId);
    const std::wstring infoKey = ToUpperString(infoLabel);
    const std::wstring textKey = ToUpperString(textLabel);

    auto check = [this](const std::wstring& key) {
        const auto it = whitelist.find(key);
        return it != whitelist.end() && it->second;
    };

    return (!stableKey.empty() && check(stableKey)) ||
           (!infoKey.empty() && check(infoKey)) ||
           (!textKey.empty() && check(textKey));
}

int ConfigManager::GetZoneStrength(const std::string& infoLabel,
                                   const std::string& textLabel,
                                   const std::string& stableId,
                                   int fallback) const
{
    auto find = [this](const std::string& label) -> int {
        if (label.empty())
            return -1;
        const auto it = zoneStrength.find(ToUpperString(label));
        return it == zoneStrength.end() ? -1 : it->second;
    };

    int value = find(stableId);
    if (value < 0)
        value = find(infoLabel);
    if (value < 0)
        value = find(textLabel);
    return value < 0 ? fallback : value;
}

bool ConfigManager::IsGangColorVisible(int gang) const
{
    return gang >= 0 && gang < 10 && gangs[gang].showOnMap;
}

bool ConfigManager::IsGangAllowedAsDynamicParticipant(int gang) const
{
    if (gang < 0 || gang >= 10)
        return false;

    // A hidden gang cannot receive a meaningful territory colour in the
    // original ExGangWars map overlay. Grove is always a participant even
    // though CJ cannot start an original war against it.
    if (!gangs[gang].showOnMap)
        return false;
    return gang == 1 || gangs[gang].canFightWith;
}

uint32_t ConfigManager::GetGangBlipColour(int gang) const
{
    if (gang < 0 || gang >= 10)
        return 0xFFFFFFFFu;

    // CRadar treats non-HUD-colour values as raw R-G-B-A bytes.
    return (static_cast<uint32_t>(gangs[gang].r) << 24) |
           (static_cast<uint32_t>(gangs[gang].g) << 16) |
           (static_cast<uint32_t>(gangs[gang].b) << 8) |
           0xFFu;
}

} // namespace exgw
