#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>

// Portable release information; no networking, persistence or UI side effects.
namespace ReleaseUpdate {

enum class Urgency { Optional, Recommended, Critical };

struct Release {
    std::string tag, url, publishedAt, notice, summary;
    std::map<std::string, std::string> localized;
    Urgency urgency = Urgency::Optional;
};

inline constexpr char apiUrl[] =
    "https://api.github.com/repos/keithxc/floatingball/releases/latest";
inline constexpr char webUrl[] =
    "https://github.com/keithxc/floatingball/releases/latest";

// Requires an object with explicit false draft/prerelease flags and a stable tag.
// Input is bounded to 1 MiB, 32 nesting levels and 32768 JSON values.
std::optional<Release> parseGithub(std::string_view json);

// Candidate tags are strictly v?MAJOR.MINOR.PATCH. Installed development or
// prerelease/build suffixes compare by their numeric base, never as a downgrade.
bool newer(std::string_view tag, std::string_view installed);

// Only the exact official /releases/tag/<tag> link survives; otherwise latest.
std::string safeUrl(std::string_view url, std::string_view tag);

// Locale -> default notice -> English notice -> summary. Accepts region/script
// variants of en, zh-CN, zh-TW, ja, ko and de.
std::string resolveNotice(const Release&, std::string_view locale);

// Versioned compact JSON cache. Invalid records serialize as an empty string;
// malformed, oversized or noncanonical cache records are rejected on reading.
std::string serialize(const Release&);
std::optional<Release> deserialize(std::string_view);

} // namespace ReleaseUpdate
