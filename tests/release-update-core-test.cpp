#include "release_update.h"

#include <cstdlib>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

using namespace ReleaseUpdate;

namespace {
unsigned checks = 0;
void check(bool condition, const std::string& message)
{
    ++checks;
    if (!condition) {
        std::cerr << "release-update-core: " << message << '\n';
        std::exit(1);
    }
}

std::string quoted(std::string_view text)
{
    std::string output = "\"";
    for (char c : text) {
        switch (c) {
        case '\\': output += "\\\\"; break;
        case '"': output += "\\\""; break;
        case '\n': output += "\\n"; break;
        case '\r': output += "\\r"; break;
        case '\t': output += "\\t"; break;
        default: output += c;
        }
    }
    return output + '"';
}

std::string github(std::string_view body = {}, std::string_view name = "FloatingBall v1.2.3")
{
    return "{\"tag_name\":\"v1.2.3\",\"draft\":false,\"prerelease\":false,"
           "\"html_url\":\"https://github.com/keithxc/floatingball/releases/tag/v1.2.3\","
           "\"published_at\":\"2026-12-12T00:00:00Z\",\"body\":" + quoted(body) +
           ",\"name\":" + quoted(name) + '}';
}

std::string replace(std::string text, std::string_view before, std::string_view after)
{
    const auto at = text.find(before);
    check(at != std::string::npos, "fixture replacement exists: " + std::string(before));
    text.replace(at, before.size(), after);
    return text;
}

void versionsAndUrls()
{
    check(std::string(apiUrl) == "https://api.github.com/repos/keithxc/floatingball/releases/latest", "API URL");
    check(std::string(webUrl) == "https://github.com/keithxc/floatingball/releases/latest", "web URL");
    for (const auto& [tag, installed] : std::vector<std::pair<std::string, std::string>>{
             {"v1.2.10", "1.2.9"}, {"2.0.0", "v1.99.99"}, {"1.3.0", "1.2.3-dev"},
             {"v1.3.0", "1.2.3-dev.12+local"}, {"1.2.4", "1.2.3+build.4"},
             {"1.0.0", "0.999.999"}, {"1.2.4", "1.2.3-rc.1"}})
        check(newer(tag, installed), "numeric ordering: " + tag + " > " + installed);
    for (const auto& [tag, installed] : std::vector<std::pair<std::string, std::string>>{
             {"v1.2.3", "1.2.3"}, {"1.2.3", "v1.2.3-dev"}, {"1.2.3", "1.2.3+build"},
             {"1.2.3", "1.2.4-dev"}, {"1.0.0", "2.0.0"}, {"1.2.3", "development"},
             {"1.2.4", "1.2.3-"}, {"1.2.4", "1.2.3-dev..1"}, {"1.2.4", "1.2.3+"},
             {"1.2.4", "1.2.3-dev+bad+build"}, {"1.2.4", "1.2.3-01"}})
        check(!newer(tag, installed), "no downgrade/invalid installed: " + tag + " / " + installed);
    for (const std::string tag : {"", "v1.2", "V1.2.3", " v1.2.3", "v1.2.3 ", "1.2.3.4",
                                  "v1.2.3-rc.1", "1.2.3+build", "1.2.03", "1..3", "1.2.-3",
                                  "1.2.3x", "1.2.18446744073709551616", "1.2.3\n"}) {
        check(!newer(tag, "0.0.0"), "invalid candidate: " + tag);
        check(!parseGithub(replace(github(), "v1.2.3", tag)), "invalid GitHub tag: " + tag);
    }
    const std::string exact = "https://github.com/keithxc/floatingball/releases/tag/v1.2.3";
    check(safeUrl(exact, "v1.2.3") == exact, "exact URL accepted");
    for (const std::string& url : std::vector<std::string>{"https://evil.example/", exact + "/", exact + "?x=1", exact + "#notes",
                                  " " + exact, exact + "\n", exact + "%00", exact + "/../../other",
                                  "https://github.com.evil/keithxc/floatingball/releases/tag/v1.2.3",
                                  "https://github.com@evil/keithxc/floatingball/releases/tag/v1.2.3",
                                  "http://github.com/keithxc/floatingball/releases/tag/v1.2.3",
                                  "https://github.com/keithxc/deskport/releases/tag/v1.2.3"})
        check(safeUrl(url, "v1.2.3") == webUrl, "unsafe URL rejected");
    check(safeUrl(exact, "v1.2.4") == webUrl, "URL must match tag");
    check(safeUrl(exact, "../v1.2.3") == webUrl, "URL requires valid tag");
    check(parseGithub(replace(github(), exact, "javascript:alert(1)"))->url == webUrl, "API URL fallback");
}

void strictJson()
{
    const auto base = github();
    check(parseGithub(base).has_value(), "normal GitHub response");
    check(parseGithub(" \t\r\n" + base + "\n ").has_value(), "legal JSON whitespace");
    check(parseGithub(R"({"tag_name":"1.2.3","draft":false,"prerelease":false})").has_value(),
          "minimal response with required flags");
    check(parseGithub(replace(base, "\"body\":\"\"", "\"body\":null")).has_value(), "nullable GitHub body");
    const auto nested = replace(base, "\"body\":\"\"", R"("extra":{"a":[null,true,false,-0,1.25e+30,{"z":"ok"}]},"body":"")");
    check(parseGithub(nested).has_value(), "valid unknown nested JSON values");
    for (const auto& bad : std::vector<std::string>{
             "", "null", "true", "[]", "[" + base + "]", base + "junk", base + "{}", "prefix" + base,
             base.substr(0, base.size() - 1) + ",}",
             replace(base, "\"draft\":false,", ""), replace(base, "\"prerelease\":false,", ""),
             replace(base, "\"draft\":false", "\"draft\":true"),
             replace(base, "\"prerelease\":false", "\"prerelease\":true"),
             replace(base, "\"draft\":false", "\"draft\":0"),
             replace(base, "\"draft\":false", "\"draft\":\"false\""),
             replace(base, "\"prerelease\":false", "\"prerelease\":null"),
             replace(base, "\"draft\":false", "\"draft\":false,\"draft\":true"),
             replace(base, "\"draft\":false", "\"draft\":false,\"dr\\u0061ft\":false"),
             replace(base, "\"body\":\"\"", "\"body\":{\"body\":\"x\"}"),
             replace(base, "\"body\":\"\"", R"("x":{"k":1,"k":2},"body":"")"),
             replace(base, "\"body\":\"\"", R"("body":"\q")"),
             replace(base, "\"body\":\"\"", "\"body\":\"raw\nnewline\""),
             replace(base, "\"body\":\"\"", R"("body":"\ud800")"),
             replace(base, "\"body\":\"\"", R"("body":"\udc00")"),
             replace(base, "\"body\":\"\"", R"("body":"\ud800\u0041")"),
             replace(base, "\"body\":\"\"", R"("body":"\uZZZZ")"),
             replace(base, "\"body\":\"\"", std::string("\"body\":\"") + char(0xc0) + char(0xaf) + '"'),
             replace(base, "\"body\":\"\"", std::string("\"body\":\"") + char(0xed) + char(0xa0) + char(0x80) + '"'),
             replace(base, "\"body\":\"\"", std::string("\"body\":\"") + char(0xf4) + char(0x90) + char(0x80) + char(0x80) + '"')})
        check(!parseGithub(bad), "malformed/unstable response rejected");
    for (const auto token : {"01", "-01", "1.", ".5", "+1", "1e", "1e+", "NaN", "Infinity", "[1,]", "[1 2]"})
        check(!parseGithub(replace(base, "\"body\":\"\"", std::string("\"x\":") + token + ",\"body\":\"\"")),
              "strict unknown-field JSON grammar");
    check(!parseGithub(std::string(1024 * 1024 + 1, ' ')), "input size bounded");
    check(!parseGithub(github(std::string(256 * 1024 + 1, 'a'))), "decoded string size bounded");
    check(!parseGithub(replace(base, "\"body\":\"\"", "\"x\":" + std::string(40, '[') + "0" + std::string(40, ']') + ",\"body\":\"\"")),
          "nesting bounded");
    std::string many = "\"x\":[";
    for (int i = 0; i < 33000; ++i) many += "0,";
    many += "0],\"body\":\"\"";
    check(!parseGithub(replace(base, "\"body\":\"\"", many)), "JSON value count bounded");
    const auto unicode = parseGithub(replace(base, "\"body\":\"\"", R"("body":"\u4fee\u5fa9 \ud83d\ude80")"));
    check(unicode && unicode->summary == "修復 🚀", "Unicode escapes and surrogate pairs");
    const auto escaped = parseGithub(replace(base, "\"body\":\"\"", R"("body":"Quote: \"ok\" \/ \\ \t\b\f\r\n")"));
    check(escaped && escaped->summary == "Quote: \"ok\" / \\", "JSON escaping and whitespace controls");
}

void notices()
{
    const auto parsed = parseGithub(github(
        "<!-- floatingball-update\nlevel: critical\nnotice: Default notice.\n"
        "notice.en: English notice.\nnotice.zh-CN: 简体提醒。\nnotice.zh-TW: 繁體提醒。\n"
        "notice.ja: 日本語。\nnotice.ko: 한국어。\nnotice.de: Deutsch.\nnotice.fr: ignored\n-->\n"
        "## Highlights\n- **Minor fix:** Improved [editing](https://example.com) cursor alignment."));
    check(parsed && parsed->urgency == Urgency::Critical, "multiline urgency");
    check(parsed->localized.size() == 6, "six locales only");
    check(parsed->summary == "Minor fix: Improved editing cursor alignment.", "plain Markdown summary");
    for (const auto locale : {"zh-TW", "zh_tw", "ZH-tw", "zh-Hant", "zh-Hant-TW", "zh-Hant-CN", "zh-HK", "zh-MO"})
        check(resolveNotice(*parsed, locale) == "繁體提醒。", "traditional variant: " + std::string(locale));
    for (const auto locale : {"zh", "zh-CN", "zh_cn", "zh-Hans", "zh-Hans-CN", "zh-SG"})
        check(resolveNotice(*parsed, locale) == "简体提醒。", "simplified variant");
    for (const auto locale : {"en", "en-US", "en_US.UTF-8"})
        check(resolveNotice(*parsed, locale) == "English notice.", "English variant");
    check(resolveNotice(*parsed, "ja-JP") == "日本語。", "Japanese variant");
    check(resolveNotice(*parsed, "ko-KR") == "한국어。", "Korean variant");
    check(resolveNotice(*parsed, "de-DE") == "Deutsch.", "German variant");
    check(resolveNotice(*parsed, "fr") == "Default notice.", "default before English fallback");
    Release fallback = *parsed;
    fallback.notice.clear();
    check(resolveNotice(fallback, "fr") == "English notice.", "English before summary fallback");
    fallback.localized.clear();
    check(resolveNotice(fallback, "fr") == fallback.summary, "summary fallback");

    {
        const auto inlineRelease = parseGithub(github("<!-- floatingball-update: "
            "priority=feature; message=Better controls.; notice_zh_CN=简体; message-zh_Hant=繁體 -->"));
        check(inlineRelease && inlineRelease->urgency == Urgency::Recommended &&
              inlineRelease->notice == "Better controls." && inlineRelease->localized.at("zh-CN") == "简体" &&
              inlineRelease->localized.at("zh-TW") == "繁體", "inline marker/key aliases");
        const auto individual = parseGithub(github("<!-- floatingball-update-level: urgent -->\n"
            "<!-- floatingball-update-notice: Act now. -->\n<!-- floatingball-update-notice-zh-TW: 請更新 -->"));
        check(individual && individual->urgency == Urgency::Critical && individual->notice == "Act now." &&
              individual->localized.at("zh-TW") == "請更新", "individual comment forms");
    }
    const auto visible = parseGithub(github("update-level: recommended\nupdate-notice: Useful changes.\n1. Better controls."));
    check(visible && visible->urgency == Urgency::Recommended && visible->notice == "Useful changes." &&
          visible->summary == "Better controls.", "visible metadata and numbered list");
    check(parseGithub(github("Notes", "FloatingBall [Security]"))->urgency == Urgency::Critical, "security title fallback");
    check(parseGithub(github("Notes", "FloatingBall [Critical]"))->urgency == Urgency::Critical, "critical title fallback");
    check(parseGithub(github("Notes", "FloatingBall [Recommended]"))->urgency == Urgency::Recommended, "recommended title fallback");
    check(parseGithub(github("<!-- floatingball-update-level: optional -->", "[Security]"))->urgency == Urgency::Optional,
          "explicit optional overrides title fallback");
    check(parseGithub(github("<!-- floatingball-update-typo: critical -->"))->urgency == Urgency::Optional, "unknown metadata ignored");
    const auto clean = parseGithub(github("<!-- private -->\n## Heading\n```sh\necho secret\n```\n"
        "<script>bad\nmore bad</script>\n<style>hidden</style>\n- <b>Safe</b> [label](javascript:bad(1)) ![image](https://bad) `text`."));
    check(clean && clean->summary == "Safe label text.", "HTML, scripts, comments, code and link targets removed");
    const auto safeNotice = parseGithub(github("<!-- floatingball-update: notice=<b>Safe</b> [words](https://evil); notice.en=<script>bad</script>Okay -->"));
    check(safeNotice && safeNotice->notice == "Safe words" && safeNotice->localized.at("en") == "Okay", "notices are plain text");
    const auto clipped = parseGithub(github(std::string(219, 'a') + "繁體"));
    check(clipped && clipped->summary == std::string(219, 'a'), "UTF-8 truncation at scalar boundary");
    const auto longNotice = parseGithub(github("<!-- floatingball-update-notice: " + std::string(259, 'a') + "繁體 -->"));
    check(longNotice && longNotice->notice == std::string(259, 'a'), "notice UTF-8 truncation");
}

void metadataRegressions()
{
    for (const auto marker : {"silex-update", "deskport-update", "other-update", "floatingball-updates"}) {
        const auto ignored = parseGithub(github("<!-- " + std::string(marker) +
            ": level=critical; notice=Wrong product; notice.de=Falsch -->\n<!-- " + marker +
            "-level: critical -->\n<!-- " + marker + "-notice: Wrong product -->\n<!-- " + marker +
            "-notice.de: Falsch -->\nPlain summary."));
        check(ignored && ignored->urgency == Urgency::Optional && ignored->notice.empty() &&
              ignored->localized.empty() && ignored->summary == "Plain summary.", "foreign markers ignored");
        check(parseGithub(github("<!-- " + std::string(marker) + "-level: optional -->", "[Security]"))->urgency ==
              Urgency::Critical, "foreign marker cannot suppress title fallback");
    }
    const auto own = parseGithub(github("<!-- FLOATINGBALL-UPDATE: level=critical; notice=Own product -->\n"
        "<!-- deskport-update: level=optional; notice=Wrong product -->"));
    check(own && own->urgency == Urgency::Critical && own->notice == "Own product", "own marker remains case insensitive");

    const std::string text = "Restart now; your files are safe.; Status: safe; https://example.com/help?a=1;b=2";
    for (const auto& body : std::vector<std::string>{
             "<!-- floatingball-update\nlevel: critical\nnotice: " + text + "\nnotice.de: Neustart; Dateien sind sicher.\n-->",
             "<!-- floatingball-update: level=critical; notice=" + text + "; notice.de=Neustart; Dateien sind sicher. -->"}) {
        const auto result = parseGithub(github(body));
        check(result && result->urgency == Urgency::Critical && result->notice == text &&
              result->localized.at("de") == "Neustart; Dateien sind sicher.", "notice punctuation and inline fields preserved");
    }
    for (const auto& body : std::vector<std::string>{
             "<!-- floatingball-update: notice: Restart now; your files are safe. -->",
             "<!-- floatingball-update-notice: Restart now; your files are safe. -->",
             "update-notice: Restart now; your files are safe."}) {
        const auto result = parseGithub(github(body));
        check(result && result->notice == "Restart now; your files are safe.", "single notice retains semicolon");
    }
    const auto aliases = parseGithub(github("<!-- floatingball-update: urgency=urgent; advisory=Act; safely.; "
        "notice.fr=ignored; message.en=English; safe.; notice_zh_CN=简体; message-zh_Hant=繁體 -->"));
    check(aliases && aliases->urgency == Urgency::Critical && aliases->notice == "Act; safely." &&
          aliases->localized.size() == 3 && aliases->localized.at("en") == "English; safe." &&
          aliases->localized.at("zh-CN") == "简体" && aliases->localized.at("zh-TW") == "繁體", "inline aliases and unsupported locale preserved");
    const auto plainText = parseGithub(github(text));
    check(plainText && plainText->summary == text, "plain text summary punctuation preserved");

    for (const char marker : {'`', '~'}) {
        const std::string opening(4, marker);
        const std::string other(5, marker == '`' ? '~' : '`');
        const std::string examples = opening + "text\r\n"
            "<!-- floatingball-update: level=critical; notice=Example; notice.de=Falsch -->\n"
            "update-level: critical\nupdate-notice: Example\n" + std::string(3, marker) + "\n" +
            "<!-- floatingball-update-notice: Short fence did not close -->\n" + other + "\n" +
            "<!-- floatingball-update-level: critical -->\n" + opening + " trailing text\n"
            "<!-- floatingball-update-notice: unfinished example\n" + std::string(5, marker) + " \t\r\n";
        const auto visible = parseGithub(github(examples +
            "update-level: recommended\nupdate-notice: Real notice; safe.\nReal summary."));
        check(visible && visible->urgency == Urgency::Recommended && visible->notice == "Real notice; safe." &&
              visible->localized.empty() && visible->summary == "Real summary.", "fenced examples cannot leak or swallow visible metadata");
        const auto comment = parseGithub(github(examples +
            "<!-- floatingball-update: level=optional; notice=Real comment; safe. -->\nReal summary.", "[Security]"));
        check(comment && comment->urgency == Urgency::Optional && comment->notice == "Real comment; safe." &&
              comment->localized.empty() && comment->summary == "Real summary.", "real comment after longer closing fence parsed");
        const std::string fence(3, marker);
        const auto simple = parseGithub(github(fence + "\n<!-- floatingball-update-level: critical -->\n" + fence +
            "\n<!-- floatingball-update-notice: Outside -->\nSummary."));
        check(simple && simple->urgency == Urgency::Optional && simple->notice == "Outside" &&
              simple->summary == "Summary.", "three-character fence with exact closing length");
        const auto unclosed = parseGithub(github("Summary.\n" + fence + "\n<!-- floatingball-update-level: critical -->\n"
            "update-notice: Hidden\n"));
        check(unclosed && unclosed->urgency == Urgency::Optional && unclosed->notice.empty() &&
              unclosed->summary == "Summary.", "unclosed fence hides remaining examples");
        const auto shortRun = parseGithub(github(std::string(2, marker) + "\n"
            "<!-- floatingball-update: level=critical; notice=Real -->\nSummary."));
        check(shortRun && shortRun->urgency == Urgency::Critical && shortRun->notice == "Real" &&
              shortRun->summary == "Summary.", "fewer than three markers do not open a fence");
    }
}

void cache()
{
    const auto release = parseGithub(github("<!-- floatingball-update: level=critical; notice=Install \"now\"; notice.zh-CN=修复; notice.zh-TW=修復 -->\n- Fixes."));
    check(release.has_value(), "cache source parses");
    const auto encoded = serialize(*release);
    const auto decoded = deserialize(encoded);
    check(!encoded.empty() && encoded.size() < 1024 && encoded.find('\n') == std::string::npos, "compact cache");
    check(decoded && serialize(*decoded) == encoded && decoded->tag == release->tag && decoded->url == release->url &&
          decoded->publishedAt == release->publishedAt && decoded->notice == release->notice &&
          decoded->summary == release->summary && decoded->localized == release->localized &&
          decoded->urgency == release->urgency, "complete cache roundtrip");
    for (std::size_t size = 0; size < encoded.size(); ++size)
        check(!deserialize(std::string_view(encoded).substr(0, size)), "every truncated cache rejected");
    for (const auto& corrupt : std::vector<std::string>{
             encoded + "trailing", replace(encoded, "\"schema\":1", "\"schema\":2"),
             replace(encoded, "\"schema\":1", "\"schema\":1.0"),
             replace(encoded, "\"schema\":1", "\"schema\":\"1\""),
             replace(encoded, "\"schema\":1", "\"schema\":1,\"schema\":1"),
             replace(encoded, "\"schema\":1,", ""),
             replace(encoded, "\"schema\":1", "\"schema\":1,\"unknown\":true"),
             replace(encoded, "\"critical\"", "\"unknown\""),
             replace(encoded, "\"critical\"", "2"),
             replace(encoded, "\"zh-TW\"", "\"zh_Hant\""),
             replace(encoded, "\"zh-TW\"", "\"fr\""),
             replace(encoded, "\"修復\"", "true"),
             replace(encoded, "\"summary\":\"Fixes.\"", "\"summary\":\"<b>Unsafe</b>\""),
             replace(encoded, "\"summary\":\"Fixes.\"", R"("summary":"control\u0000byte")"),
             replace(encoded, "\"summary\":\"Fixes.\"", "\"summary\":null"),
             replace(encoded, "v1.2.3", "v1.2.3-dev"),
             replace(encoded, "https://github.com/keithxc/floatingball/releases/tag/v1.2.3", "https://evil.example"),
             replace(encoded, "releases/tag/v1.2.3", "releases/tag/v9.9.9"),
             std::string(16 * 1024 + 1, ' ')})
        check(!deserialize(corrupt), "corrupted cache rejected");
    auto invalid = *release;
    invalid.urgency = static_cast<Urgency>(99);
    check(serialize(invalid).empty(), "invalid enum rejected");
    invalid = *release;
    invalid.localized["fr"] = "unsupported";
    check(serialize(invalid).empty(), "unknown cache locale rejected");
    invalid = *release;
    invalid.notice = std::string(1025, 'x');
    check(serialize(invalid).empty(), "oversized cache notice rejected");
    invalid = *release;
    invalid.notice = std::string(1, char(0xff));
    check(serialize(invalid).empty(), "invalid external UTF-8 rejected");
    invalid = *release;
    invalid.url = webUrl;
    check(deserialize(serialize(invalid)).has_value(), "safe fallback URL cached");
    invalid.notice = invalid.summary = std::string(1024, 'x');
    for (const auto language : {"en", "zh-CN", "zh-TW", "ja", "ko", "de"})
        invalid.localized[language] = std::string(1024, 'x');
    check(deserialize(serialize(invalid)).has_value(), "maximum field lengths roundtrip within cache bound");
    invalid.notice = invalid.summary = std::string(1024, '"');
    for (auto& [key, value] : invalid.localized) value = std::string(1024, '"');
    check(serialize(invalid).empty(), "escaping cannot exceed the cache input bound");

    // Deterministic mutation smoke test: accepted mutations must remain safe,
    // canonical and roundtrippable, rather than assuming every edit is invalid.
    for (std::size_t pos = 0; pos < encoded.size(); ++pos) {
        auto mutated = encoded;
        mutated[pos] = static_cast<char>((pos * 37) & 255);
        if (const auto result = deserialize(mutated)) {
            check(result->url == safeUrl(result->url, result->tag), "mutated cache URL invariant");
            check(deserialize(serialize(*result)).has_value(), "mutated cache roundtrip invariant");
        }
    }
}
} // namespace

int main()
{
    versionsAndUrls();
    strictJson();
    notices();
    metadataRegressions();
    cache();
    std::cout << "release-update-core: " << checks << " checks passed\n";
}
