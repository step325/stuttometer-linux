#include "linux/anticheat/signatures.hpp"

#include <algorithm>
#include <iterator>

namespace stuttometer::linux_port {

namespace {

enum class Rule : uint8_t { WHOLE, PREFIX, SUFFIX };

struct Signature {
    std::string_view text;  // lower case
    Rule rule;
    const char* anticheat;
};

constexpr const char* EAC = "Easy Anti-Cheat";
constexpr const char* BATTLEYE = "BattlEye";
constexpr const char* GAMEGUARD = "nProtect GameGuard";
constexpr const char* XIGNCODE = "XIGNCODE3";
constexpr const char* EXPERT = "Anti-Cheat Expert";
constexpr const char* PUNKBUSTER = "PunkBuster";
constexpr const char* NEXON = "Nexon Game Security";

// [S] from the AntiCheat section of https://github.com/SteamDatabase/FileDetectionRuleSets (MIT License,
// copyright 2021 SteamDB, see docs/linux-port/THIRD-PARTY-DATA.md), at times widened to a whole name prefix.
// [G] seen in an installed game or in Proton's own runtime for that anti-cheat. [K] known name, no source kept.
constexpr Signature SIGNATURES[] = {
    {"easyanticheat", Rule::PREFIX, EAC},             // [S], and the folder of that name [G]
    {"libeasyanticheat", Rule::PREFIX, EAC},          // [K] native Linux games
    {"eac_server64.dll", Rule::WHOLE, EAC},           // [S]
    {"start_protected_game.exe", Rule::WHOLE, EAC},   // [K] its launcher
    {"battleye", Rule::WHOLE, BATTLEYE},              // [K] the folder
    {"beservice", Rule::PREFIX, BATTLEYE},            // [S]
    {"beclient", Rule::PREFIX, BATTLEYE},             // [K] the module loaded by the game
    {"gameguard", Rule::WHOLE, GAMEGUARD},            // [G] the folder
    {"gameguard.des", Rule::WHOLE, GAMEGUARD},        // [S]
    {"gamemon.des", Rule::WHOLE, GAMEGUARD},          // [G]
    {"gamemon64.des", Rule::WHOLE, GAMEGUARD},        // [G]
    {"npggnt.des", Rule::WHOLE, GAMEGUARD},           // [G]
    {"npggnt64.des", Rule::WHOLE, GAMEGUARD},         // [K]
    {"xigncode", Rule::WHOLE, XIGNCODE},              // [G] the folder
    {".xem", Rule::SUFFIX, XIGNCODE},                 // [S]
    {"vgk.sys", Rule::WHOLE, "Vanguard"},             // [K]
    {"vgc.exe", Rule::WHOLE, "Vanguard"},             // [K]
    {"riot vanguard", Rule::WHOLE, "Vanguard"},       // [K]
    {"eaanticheat", Rule::PREFIX, "EA anticheat"},    // [S]
    {"anticheatexpert", Rule::WHOLE, EXPERT},         // [S]
    {"aceantibotclient", Rule::WHOLE, EXPERT},        // [S]
    {"punkbuster", Rule::WHOLE, PUNKBUSTER},          // [S]
    {"pnkbstr", Rule::PREFIX, PUNKBUSTER},            // [S]
    {"pbsvc.exe", Rule::WHOLE, PUNKBUSTER},           // [S]
    {"pbsv.dll", Rule::WHOLE, PUNKBUSTER},            // [S]
    {"pbcl.dll", Rule::WHOLE, PUNKBUSTER},            // [K]
    {"pbcl.so", Rule::WHOLE, PUNKBUSTER},             // [K]
    {"blackcall", Rule::PREFIX, NEXON},               // [S]
    {"blackcat64.sys", Rule::WHOLE, NEXON},           // [S]
    {"blackcipher", Rule::PREFIX, NEXON},             // [K]
    {"ncguard", Rule::WHOLE, "NCGuard"},              // [G] AION 2
    {"anybrainsdk.dll", Rule::WHOLE, "AnyBrain"},     // [S]
    {"cerebro.dll", Rule::WHOLE, "AnyBrain"},         // [S]
    {"equ8_conf.json", Rule::WHOLE, "EQU8"},          // [S]
    {"fredaikisanticheat", Rule::WHOLE, "Fredaikis Anti-Cheat"},      // [S]
    {"hshield", Rule::WHOLE, "AhnLab HackShield"},                    // [S]
    {"neacsafe64", Rule::PREFIX, "NetEase Anti-Cheat Expert"},        // [S]
    {"nep2.dll", Rule::WHOLE, "NetEase Yidun"},                       // [S]
    {"randgrid.sys", Rule::WHOLE, "RICOCHET"},                        // [S]
    {"tp3helper.exe", Rule::WHOLE, "TenProtect"},                     // [S]
    {"denuvo-anti-cheat", Rule::PREFIX, "Denuvo Anti-Cheat"},         // [K]
    {"mhyprot", Rule::PREFIX, "miHoYo Protect"},                      // [K]
};

struct SteamApp {
    uint32_t app_id;
    const char* anticheats;
};

constexpr SteamApp STEAM_APPS[] = {
#include "linux/anticheat/steam_apps.inc"
};
static_assert(std::is_sorted(std::begin(STEAM_APPS), std::end(STEAM_APPS),
                             [](const SteamApp& a, const SteamApp& b) { return a.app_id < b.app_id; }));

constexpr char lower(char c) noexcept { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c; }

bool equals_lower(std::string_view name, std::string_view expected) noexcept {
    return std::equal(name.begin(), name.end(), expected.begin(), expected.end(),
                      [](char a, char b) { return lower(a) == b; });
}

bool matches(std::string_view name, const Signature& item) noexcept {
    const size_t length = item.text.size();
    if (name.size() < length) return false;
    switch (item.rule) {
        case Rule::WHOLE: return equals_lower(name, item.text);
        case Rule::PREFIX: return equals_lower(name.substr(0, length), item.text);
        case Rule::SUFFIX: return equals_lower(name.substr(name.size() - length), item.text);
    }
    return false;
}

} // namespace

const char* match_anticheat_name(std::string_view name) noexcept {
    const auto* const item = std::find_if(std::begin(SIGNATURES), std::end(SIGNATURES),
                                          [name](const Signature& signature) { return matches(name, signature); });
    return item != std::end(SIGNATURES) ? item->anticheat : nullptr;
}

const char* match_anticheat_path(std::string_view path) noexcept {
    while (!path.empty()) {
        const size_t slash = path.find_last_of("/\\");
        const std::string_view name = slash == std::string_view::npos ? path : path.substr(slash + 1);
        if (const char* const anticheat = match_anticheat_name(name)) return anticheat;
        path = path.substr(0, slash == std::string_view::npos ? 0 : slash);
    }
    return nullptr;
}

const char* find_anticheat_of_steam_app(uint32_t app_id) noexcept {
    const auto* const item = std::lower_bound(std::begin(STEAM_APPS), std::end(STEAM_APPS), app_id,
                                              [](const SteamApp& app, uint32_t id) { return app.app_id < id; });
    return item != std::end(STEAM_APPS) && item->app_id == app_id ? item->anticheats : nullptr;
}

} // namespace stuttometer::linux_port
