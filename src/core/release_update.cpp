#include "release_json_p.h"

#include <array>
#include <charconv>
#include <cstdint>

namespace ReleaseUpdate {
namespace {
using Version = std::array<std::uint64_t, 3>;

bool identifiers(std::string_view text, bool prerelease)
{
    if (text.empty()) return false;
    while (!text.empty()) {
        const auto end = text.find('.');
        const auto item = text.substr(0, end);
        if (item.empty()) return false;
        bool numeric = true;
        for (char c : item) {
            if (c >= '0' && c <= '9') continue;
            numeric = false;
            if (!(c >= 'A' && c <= 'Z') && !(c >= 'a' && c <= 'z') && c != '-') return false;
        }
        if (prerelease && numeric && item.size() > 1 && item.front() == '0') return false;
        if (end == std::string_view::npos) return true;
        text.remove_prefix(end + 1);
        if (text.empty()) return false;
    }
    return false;
}

std::optional<Version> version(std::string_view input, bool installed)
{
    if (input.empty() || input.size() > 128) return std::nullopt;
    if (input.front() == 'v') input.remove_prefix(1);
    const auto suffix = input.find_first_of("-+");
    if (suffix != std::string_view::npos) {
        if (!installed) return std::nullopt;
        auto tail = input.substr(suffix);
        input = input.substr(0, suffix);
        if (tail.front() == '-') {
            tail.remove_prefix(1);
            const auto build = tail.find('+');
            if (!identifiers(tail.substr(0, build), true)) return std::nullopt;
            tail = build == std::string_view::npos ? std::string_view{} : tail.substr(build);
        }
        if (!tail.empty() && !identifiers(tail.substr(1), false)) return std::nullopt;
    }
    Version result{};
    for (std::size_t index = 0; index < result.size(); ++index) {
        const auto dot = input.find('.');
        const auto component = input.substr(0, dot);
        if (component.empty() || (component.size() > 1 && component.front() == '0')) return std::nullopt;
        for (char c : component) if (c < '0' || c > '9') return std::nullopt;
        const auto parsed = std::from_chars(component.data(), component.data() + component.size(), result[index]);
        if (parsed.ec != std::errc{} || parsed.ptr != component.data() + component.size()) return std::nullopt;
        if ((index == 2) != (dot == std::string_view::npos)) return std::nullopt;
        if (index < 2) input.remove_prefix(dot + 1);
    }
    return result;
}

bool optionalString(const Detail::Json& root, std::string_view key, std::string& target)
{
    const auto* value = root.get(key);
    if (!value || value->type == Detail::Json::Type::Null) return true;
    if (value->type != Detail::Json::Type::String) return false;
    target = value->text;
    return true;
}
} // namespace

namespace Detail {
bool stableTag(std::string_view input) { return input.size() <= 64 && version(input, false).has_value(); }
} // namespace Detail

bool newer(std::string_view tag, std::string_view installed)
{
    if (!Detail::stableTag(tag)) return false;
    const auto candidate = version(tag, false), current = version(installed, true);
    return candidate && current && *candidate > *current;
}

std::string safeUrl(std::string_view url, std::string_view tag)
{
    if (Detail::stableTag(tag)) {
        const auto expected = std::string("https://github.com/keithxc/floatingball/releases/tag/") + std::string(tag);
        if (url == expected) return expected;
    }
    return webUrl;
}

std::optional<Release> parseGithub(std::string_view json)
{
    const auto root = Detail::readJson(json);
    if (!root || root->type != Detail::Json::Type::Object) return std::nullopt;
    for (const auto key : {"draft", "prerelease"}) {
        const auto* flag = root->get(key);
        if (!flag || flag->type != Detail::Json::Type::Boolean || flag->boolean) return std::nullopt;
    }
    const auto* tag = root->get("tag_name");
    if (!tag || tag->type != Detail::Json::Type::String || !Detail::stableTag(tag->text)) return std::nullopt;
    Release release;
    release.tag = tag->text;
    std::string name, body, url;
    if (!optionalString(*root, "name", name) || !optionalString(*root, "body", body) ||
        !optionalString(*root, "html_url", url) || !optionalString(*root, "published_at", release.publishedAt) ||
        !Detail::validText(release.publishedAt, 64)) return std::nullopt;
    release.url = safeUrl(url, release.tag);
    Detail::metadata(release, name, body);
    return release;
}

std::string resolveNotice(const Release& release, std::string_view locale)
{
    const auto found = release.localized.find(Detail::localeKey(locale));
    if (found != release.localized.end() && !found->second.empty()) return found->second;
    if (!release.notice.empty()) return release.notice;
    const auto english = release.localized.find("en");
    if (english != release.localized.end() && !english->second.empty()) return english->second;
    return release.summary;
}
} // namespace ReleaseUpdate
