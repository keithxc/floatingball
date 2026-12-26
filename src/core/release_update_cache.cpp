#include "release_json_p.h"

namespace ReleaseUpdate {
namespace {
std::string_view urgencyName(Urgency urgency)
{
    switch (urgency) {
    case Urgency::Optional: return "optional";
    case Urgency::Recommended: return "recommended";
    case Urgency::Critical: return "critical";
    }
    return {};
}

bool valid(const Release& release)
{
    if (!Detail::stableTag(release.tag) || urgencyName(release.urgency).empty() ||
        (release.url != webUrl && release.url != safeUrl(release.url, release.tag)) ||
        !Detail::validText(release.publishedAt, 64) || !Detail::validText(release.notice, 1024) ||
        !Detail::validText(release.summary, 1024) || release.localized.size() > 6) return false;
    for (const auto& [key, value] : release.localized)
        if (key.empty() || Detail::localeKey(key) != key || !Detail::validText(value, 1024)) return false;
    return true;
}
} // namespace

std::string serialize(const Release& release)
{
    if (!valid(release)) return {};
    using Detail::quoteJson;
    std::string output = "{\"schema\":1,\"tag\":" + quoteJson(release.tag) +
        ",\"url\":" + quoteJson(release.url) + ",\"publishedAt\":" + quoteJson(release.publishedAt) +
        ",\"notice\":" + quoteJson(release.notice) + ",\"summary\":" + quoteJson(release.summary) +
        ",\"urgency\":" + quoteJson(urgencyName(release.urgency)) + ",\"localized\":{";
    bool first = true;
    for (const auto& [key, value] : release.localized) {
        if (!first) output += ',';
        first = false;
        output += quoteJson(key) + ':' + quoteJson(value);
    }
    output += "}}";
    return output.size() <= 16 * 1024 ? output : std::string{};
}

std::optional<Release> deserialize(std::string_view input)
{
    if (input.size() > 16 * 1024) return std::nullopt;
    const auto root = Detail::readJson(input);
    if (!root || root->type != Detail::Json::Type::Object || root->object.size() != 8) return std::nullopt;
    const auto* schema = root->get("schema");
    if (!schema || schema->type != Detail::Json::Type::Number || schema->text != "1") return std::nullopt;
    Release release;
    const auto text = [&root](std::string_view key, std::string& target) {
        const auto* value = root->get(key);
        if (!value || value->type != Detail::Json::Type::String) return false;
        target = value->text;
        return true;
    };
    std::string urgency;
    if (!text("tag", release.tag) || !text("url", release.url) || !text("publishedAt", release.publishedAt) ||
        !text("notice", release.notice) || !text("summary", release.summary) || !text("urgency", urgency))
        return std::nullopt;
    if (urgency == "optional") release.urgency = Urgency::Optional;
    else if (urgency == "recommended") release.urgency = Urgency::Recommended;
    else if (urgency == "critical") release.urgency = Urgency::Critical;
    else return std::nullopt;
    const auto* localized = root->get("localized");
    if (!localized || localized->type != Detail::Json::Type::Object || localized->object.size() > 6)
        return std::nullopt;
    for (const auto& [key, value] : localized->object) {
        if (value.type != Detail::Json::Type::String) return std::nullopt;
        release.localized.emplace(key, value.text);
    }
    return valid(release) ? std::optional<Release>(release) : std::nullopt;
}
} // namespace ReleaseUpdate
