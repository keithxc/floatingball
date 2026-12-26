#include "release_json_p.h"

#include <algorithm>

namespace ReleaseUpdate::Detail {
namespace {
bool whitespace(char c) { return c == ' ' || c == '\r' || c == '\n' || c == '\t'; }

// Filter code before either comment extraction or HTML stripping: examples may
// contain metadata markers, or even an unclosed HTML comment.
std::string withoutFencedCode(std::string_view input)
{
    std::string output;
    output.reserve(input.size());
    char fence = 0;
    std::size_t fenceLength = 0;
    while (!input.empty()) {
        const auto newline = input.find('\n');
        const auto size = newline == std::string_view::npos ? input.size() : newline + 1;
        const auto raw = input.substr(0, size);
        const auto line = trim(raw);
        std::size_t run = 0;
        if (!line.empty() && (line.front() == '`' || line.front() == '~'))
            while (run < line.size() && line[run] == line.front()) ++run;
        bool delimiter = false;
        if (fence) {
            if (run >= fenceLength && line.front() == fence && trim(line.substr(run)).empty()) {
                fence = 0;
                delimiter = true;
            }
        } else if (run >= 3 && (line.front() != '`' || line.substr(run).find('`') == std::string_view::npos)) {
            fence = line.front();
            fenceLength = run;
            delimiter = true;
        }
        if (fence || delimiter) output += '\n';
        else output += raw;
        input.remove_prefix(size);
    }
    return output;
}

// Remove comments/tags and whole active-content elements before extracting text.
std::string withoutHtml(std::string_view input)
{
    const auto folded = lower(input);
    std::string output;
    for (std::size_t pos = 0; pos < input.size();) {
        if (input.substr(pos, 4) == "<!--") {
            const auto close = input.find("-->", pos + 4);
            if (close == std::string_view::npos) break;
            pos = close + 3;
            output += ' ';
        } else if (input[pos] == '<') {
            const auto close = input.find('>', pos + 1);
            if (close == std::string_view::npos) break;
            auto tag = trim(std::string_view(folded).substr(pos + 1, close - pos - 1));
            const auto end = tag.find_first_of(" \t\r\n/");
            tag = tag.substr(0, end);
            if (tag == "script" || tag == "style") {
                const auto closing = folded.find("</" + std::string(tag), close + 1);
                if (closing == std::string::npos) break;
                const auto closingEnd = input.find('>', closing);
                if (closingEnd == std::string_view::npos) break;
                pos = closingEnd + 1;
            } else pos = close + 1;
            output += ' ';
        } else {
            if (input[pos] != '>') output += input[pos];
            ++pos;
        }
    }
    return output;
}

std::optional<Urgency> urgency(std::string_view value)
{
    const auto key = lower(trim(value));
    for (const auto token : {"critical", "security", "urgent", "mandatory", "important", "high"})
        if (key == token) return Urgency::Critical;
    for (const auto token : {"recommended", "normal", "medium", "standard", "feature"})
        if (key == token) return Urgency::Recommended;
    for (const auto token : {"optional", "minor", "low", "patch"})
        if (key == token) return Urgency::Optional;
    return std::nullopt;
}

void apply(Release& release, std::string_view rawKey, std::string_view value, bool& explicitLevel)
{
    const auto key = lower(trim(rawKey));
    if (key == "level" || key == "urgency" || key == "priority" ||
        key == "update-level" || key == "recommended-update-level") {
        if (const auto parsed = urgency(value)) {
            release.urgency = *parsed;
            explicitLevel = true;
        }
    } else if (key == "notice" || key == "message" || key == "advisory" || key == "update-notice") {
        release.notice = plain(value, 260);
    } else {
        for (const auto prefix : {"notice.", "notice-", "notice_", "message.", "message-"}) {
            if (!key.starts_with(prefix)) continue;
            const auto language = localeKey(std::string_view(key).substr(std::string_view(prefix).size()));
            if (!language.empty()) release.localized[language] = plain(value, 260);
            break;
        }
    }
}

bool fieldKey(std::string_view raw)
{
    const auto key = lower(trim(raw));
    for (const auto name : {"level", "urgency", "priority", "update-level", "recommended-update-level",
                            "notice", "message", "advisory", "update-notice"})
        if (key == name) return true;
    for (const auto prefix : {"notice.", "notice-", "notice_", "message.", "message-"}) {
        if (!key.starts_with(prefix)) continue;
        const auto suffix = std::string_view(key).substr(std::string_view(prefix).size());
        // Unsupported locales still delimit fields, then apply() ignores them.
        return !suffix.empty() && std::all_of(suffix.begin(), suffix.end(), [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                   c == '-' || c == '_' || c == '.' || c == '@';
        });
    }
    return false;
}

void pairs(Release& release, std::string_view payload, bool& explicitLevel)
{
    while (!payload.empty()) {
        const auto end = payload.find_first_of("\r\n");
        const auto line = payload.substr(0, end);
        std::string_view key;
        std::size_t valueStart = 0;
        // Inspect each semicolon-delimited chunk once. Only a known field key
        // starts a new value; punctuation in ordinary text stays in the value.
        for (std::size_t pos = 0;;) {
            const auto next = line.find(';', pos);
            const auto chunk = line.substr(pos, next == std::string_view::npos ? next : next - pos);
            const auto separator = chunk.find_first_of(":=");
            if (separator != std::string_view::npos && fieldKey(chunk.substr(0, separator))) {
                if (!key.empty())
                    apply(release, key, line.substr(valueStart, pos - 1 - valueStart), explicitLevel);
                key = chunk.substr(0, separator);
                valueStart = pos + separator + 1;
            }
            if (next == std::string_view::npos) break;
            pos = next + 1;
        }
        if (!key.empty()) apply(release, key, line.substr(valueStart), explicitLevel);
        if (end == std::string_view::npos) break;
        payload.remove_prefix(end + 1);
    }
}

void comment(Release& release, std::string_view payload, bool& explicitLevel)
{
    payload = trim(payload);
    const auto folded = lower(payload);
    constexpr std::string_view prefix = "floatingball-update";
    if (!folded.starts_with(prefix)) return;
    auto rest = payload.substr(prefix.size());
    if (rest.starts_with('-')) {
        rest.remove_prefix(1);
        const auto separator = rest.find(':');
        if (separator != std::string_view::npos)
            apply(release, rest.substr(0, separator), rest.substr(separator + 1), explicitLevel);
    } else if (rest.empty() || rest.front() == ':' || whitespace(rest.front())) {
        rest = trim(rest);
        if (rest.starts_with(':')) rest.remove_prefix(1);
        pairs(release, rest, explicitLevel);
    }
}
} // namespace

std::string_view trim(std::string_view input)
{
    while (!input.empty() && whitespace(input.front())) input.remove_prefix(1);
    while (!input.empty() && whitespace(input.back())) input.remove_suffix(1);
    return input;
}

std::string lower(std::string_view input)
{
    std::string result(input);
    for (char& c : result) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return result;
}

std::string localeKey(std::string_view input)
{
    if (input.size() > 64) return {};
    auto key = lower(trim(input));
    std::replace(key.begin(), key.end(), '_', '-');
    const auto encoding = key.find_first_of(".@");
    if (encoding != std::string::npos) key.resize(encoding);
    if (key.empty()) return {};
    bool previousDash = true;
    for (char c : key) {
        if (c == '-') {
            if (previousDash) return {};
            previousDash = true;
        } else {
            if (!(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9')) return {};
            previousDash = false;
        }
    }
    if (previousDash) return {};
    const auto language = key.substr(0, key.find('-'));
    if (language == "en" || language == "ja" || language == "ko" || language == "de") return language;
    if (language != "zh") return {};
    // Script wins over region (for example zh-Hant-CN).
    const auto padded = "-" + key + "-";
    if (padded.find("-hant-") != std::string::npos) return "zh-TW";
    if (padded.find("-hans-") != std::string::npos) return "zh-CN";
    for (const auto region : {"-tw-", "-hk-", "-mo-"})
        if (padded.find(region) != std::string::npos) return "zh-TW";
    return "zh-CN";
}

std::string plain(std::string_view input, std::size_t limit)
{
    const auto htmlFree = withoutHtml(input);
    std::string unlinked;
    for (std::size_t pos = 0; pos < htmlFree.size();) {
        const bool image = htmlFree[pos] == '!' && pos + 1 < htmlFree.size() && htmlFree[pos + 1] == '[';
        const auto bracket = pos + (image ? 1 : 0);
        if (htmlFree[bracket] == '[') {
            const auto close = htmlFree.find(']', bracket + 1);
            if (close == std::string::npos) { unlinked += htmlFree.substr(bracket + 1); break; }
            if (!image) unlinked += htmlFree.substr(bracket + 1, close - bracket - 1);
            pos = close + 1;
            if (pos < htmlFree.size() && htmlFree[pos] == '(') {
                unsigned depth = 1;
                for (++pos; pos < htmlFree.size() && depth; ++pos) {
                    if (htmlFree[pos] == '(') ++depth;
                    if (htmlFree[pos] == ')') --depth;
                }
            } else if (pos < htmlFree.size() && htmlFree[pos] == '[') {
                const auto reference = htmlFree.find(']', pos + 1);
                pos = reference == std::string::npos ? htmlFree.size() : reference + 1;
            }
        } else unlinked += htmlFree[pos++];
    }
    std::string output;
    for (char raw : unlinked) {
        const auto c = static_cast<unsigned char>(raw);
        if (c == '*' || c == '_' || c == '`' || c == '~' || c == '[' || c == ']' || c == '<' || c == '>') continue;
        if (c <= 0x20 || c == 0x7f) {
            if (!output.empty() && output.back() != ' ') output += ' ';
        } else output += static_cast<char>(c);
    }
    if (output.size() > limit) {
        auto cut = limit;
        while (cut && (static_cast<unsigned char>(output[cut]) & 0xc0) == 0x80) --cut;
        output.resize(cut);
    }
    while (!output.empty() && output.back() == ' ') output.pop_back();
    return output;
}

void metadata(Release& release, std::string_view name, std::string_view body)
{
    bool explicitLevel = false;
    const auto prose = withoutFencedCode(body);
    body = prose;
    for (std::size_t pos = 0; pos < body.size();) {
        const auto open = body.find("<!--", pos);
        if (open == std::string_view::npos) break;
        const auto close = body.find("-->", open + 4);
        if (close == std::string_view::npos) break;
        comment(release, body.substr(open + 4, close - open - 4), explicitLevel);
        pos = close + 3;
    }
    const auto visible = withoutHtml(body);
    std::string_view remaining(visible);
    while (!remaining.empty()) {
        const auto end = remaining.find('\n');
        auto line = trim(remaining.substr(0, end));
        remaining = end == std::string_view::npos ? std::string_view{} : remaining.substr(end + 1);
        if (line.empty()) continue;
        const auto folded = lower(line);
        if (folded.starts_with("update-level:") || folded.starts_with("recommended-update-level:") ||
            folded.starts_with("update-notice:")) {
            const auto colon = line.find(':');
            if (folded.starts_with("update-notice:") ? release.notice.empty() : !explicitLevel)
                apply(release, line.substr(0, colon), line.substr(colon + 1), explicitLevel);
            continue;
        }
        if (!release.summary.empty() || line.front() == '#' || line.front() == '|' ||
            line.starts_with("---") || line.starts_with("![") || line.starts_with("[!")) continue;
        if (line.starts_with("- ") || line.starts_with("* ") || line.starts_with("> ")) line.remove_prefix(2);
        const auto numberEnd = line.find_first_not_of("0123456789");
        if (numberEnd != 0 && numberEnd != std::string_view::npos && line.substr(numberEnd, 2) == ". ")
            line.remove_prefix(numberEnd + 2);
        if (!line.starts_with("[!")) release.summary = plain(line, 220);
    }
    if (!explicitLevel) {
        const auto title = lower(name);
        if (title.find("[security]") != std::string::npos || title.find("[critical]") != std::string::npos)
            release.urgency = Urgency::Critical;
        else if (title.find("[recommended]") != std::string::npos) release.urgency = Urgency::Recommended;
    }
}
} // namespace ReleaseUpdate::Detail
