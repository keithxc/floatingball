#pragma once

#include "release_update.h"

#include <cstddef>
#include <vector>

namespace ReleaseUpdate::Detail {

struct Json {
    enum class Type { Null, Boolean, Number, String, Object, Array };
    Type type = Type::Null;
    bool boolean = false;
    std::string text;
    std::map<std::string, Json> object;
    std::vector<Json> array;
    const Json* get(std::string_view key) const;
};

std::optional<Json> readJson(std::string_view input);
std::string quoteJson(std::string_view input);
bool validUtf8(std::string_view input);
bool stableTag(std::string_view input);
bool validText(std::string_view input, std::size_t limit);
std::string_view trim(std::string_view input);
std::string lower(std::string_view input);
std::string localeKey(std::string_view input);
std::string plain(std::string_view input, std::size_t limit);
void metadata(Release& release, std::string_view name, std::string_view body);

} // namespace ReleaseUpdate::Detail
