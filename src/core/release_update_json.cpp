#include "release_json_p.h"

#include <cstdint>
#include <utility>

namespace ReleaseUpdate::Detail {
namespace {

constexpr std::size_t maxInput = 1024 * 1024;
constexpr std::size_t maxString = 256 * 1024;

bool digit(char c) { return c >= '0' && c <= '9'; }
bool space(char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t'; }

// Consume exactly one scalar, rejecting overlong UTF-8 and surrogate encodings.
bool scalar(std::string_view input, std::size_t& position, std::uint32_t& value)
{
    if (position == input.size()) return false;
    const auto first = static_cast<unsigned char>(input[position++]);
    if (first < 0x80) { value = first; return true; }
    unsigned count = 0;
    std::uint32_t minimum = 0;
    if (first >= 0xc2 && first <= 0xdf) { count = 1; value = first & 31; minimum = 0x80; }
    else if (first >= 0xe0 && first <= 0xef) { count = 2; value = first & 15; minimum = 0x800; }
    else if (first >= 0xf0 && first <= 0xf4) { count = 3; value = first & 7; minimum = 0x10000; }
    else return false;
    while (count--) {
        if (position == input.size()) return false;
        const auto next = static_cast<unsigned char>(input[position++]);
        if ((next & 0xc0) != 0x80) return false;
        value = (value << 6) | (next & 63);
    }
    return value >= minimum && value <= 0x10ffff && !(value >= 0xd800 && value <= 0xdfff);
}

void appendScalar(std::string& output, std::uint32_t value)
{
    if (value < 0x80) output += static_cast<char>(value);
    else if (value < 0x800) {
        output += static_cast<char>(0xc0 | (value >> 6));
        output += static_cast<char>(0x80 | (value & 63));
    } else if (value < 0x10000) {
        output += static_cast<char>(0xe0 | (value >> 12));
        output += static_cast<char>(0x80 | ((value >> 6) & 63));
        output += static_cast<char>(0x80 | (value & 63));
    } else {
        output += static_cast<char>(0xf0 | (value >> 18));
        output += static_cast<char>(0x80 | ((value >> 12) & 63));
        output += static_cast<char>(0x80 | ((value >> 6) & 63));
        output += static_cast<char>(0x80 | (value & 63));
    }
}

class Reader {
public:
    explicit Reader(std::string_view input) : input_(input) {}
    std::optional<Json> read()
    {
        if (input_.size() > maxInput) return std::nullopt;
        Json result;
        if (!value(result, 0)) return std::nullopt;
        whitespace();
        if (pos_ != input_.size()) return std::nullopt;
        return result;
    }
private:
    std::string_view input_;
    std::size_t pos_ = 0, nodes_ = 0;
    void whitespace() { while (pos_ < input_.size() && space(input_[pos_])) ++pos_; }
    bool take(char c)
    {
        if (pos_ == input_.size() || input_[pos_] != c) return false;
        ++pos_;
        return true;
    }
    bool word(std::string_view token)
    {
        if (input_.substr(pos_, token.size()) != token) return false;
        pos_ += token.size();
        return true;
    }
    bool hex(std::uint32_t& code)
    {
        code = 0;
        for (int i = 0; i < 4; ++i) {
            if (pos_ == input_.size()) return false;
            const char c = input_[pos_++];
            unsigned nibble;
            if (digit(c)) nibble = static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') nibble = static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') nibble = static_cast<unsigned>(c - 'A' + 10);
            else return false;
            code = (code << 4) | nibble;
        }
        return true;
    }
    bool string(std::string& output)
    {
        if (!take('"')) return false;
        while (pos_ < input_.size()) {
            if (take('"')) return true;
            const auto c = static_cast<unsigned char>(input_[pos_]);
            if (c < 0x20) return false;
            if (take('\\')) {
                if (pos_ == input_.size()) return false;
                switch (input_[pos_++]) {
                case '"': output += '"'; break;
                case '\\': output += '\\'; break;
                case '/': output += '/'; break;
                case 'b': output += '\b'; break;
                case 'f': output += '\f'; break;
                case 'n': output += '\n'; break;
                case 'r': output += '\r'; break;
                case 't': output += '\t'; break;
                case 'u': {
                    std::uint32_t code = 0;
                    if (!hex(code)) return false;
                    if (code >= 0xd800 && code <= 0xdbff) {
                        std::uint32_t low = 0;
                        if (!take('\\') || !take('u') || !hex(low) || low < 0xdc00 || low > 0xdfff)
                            return false;
                        code = 0x10000 + ((code - 0xd800) << 10) + low - 0xdc00;
                    } else if (code >= 0xdc00 && code <= 0xdfff) return false;
                    appendScalar(output, code);
                    break;
                }
                default: return false;
                }
            } else {
                const auto start = pos_;
                std::uint32_t code = 0;
                if (!scalar(input_, pos_, code)) return false;
                output.append(input_.substr(start, pos_ - start));
            }
            if (output.size() > maxString) return false;
        }
        return false;
    }
    bool number(std::string& output)
    {
        const auto start = pos_;
        take('-');
        if (!take('0')) {
            if (pos_ == input_.size() || input_[pos_] < '1' || input_[pos_] > '9') return false;
            while (pos_ < input_.size() && digit(input_[pos_])) ++pos_;
        }
        if (take('.')) {
            const auto fraction = pos_;
            while (pos_ < input_.size() && digit(input_[pos_])) ++pos_;
            if (fraction == pos_) return false;
        }
        if (take('e') || take('E')) {
            if (!take('+')) take('-');
            const auto exponent = pos_;
            while (pos_ < input_.size() && digit(input_[pos_])) ++pos_;
            if (exponent == pos_) return false;
        }
        output = std::string(input_.substr(start, pos_ - start));
        return true;
    }
    bool value(Json& output, unsigned depth)
    {
        if (depth > 32 || ++nodes_ > 32768) return false;
        whitespace();
        if (pos_ == input_.size()) return false;
        if (input_[pos_] == '"') {
            output.type = Json::Type::String;
            return string(output.text);
        }
        if (take('{')) {
            output.type = Json::Type::Object;
            whitespace();
            if (take('}')) return true;
            do {
                whitespace();
                std::string key;
                if (!string(key)) return false;
                whitespace();
                if (!take(':')) return false;
                Json child;
                if (!value(child, depth + 1) || !output.object.emplace(std::move(key), std::move(child)).second)
                    return false;
                whitespace();
                if (take('}')) return true;
            } while (take(','));
            return false;
        }
        if (take('[')) {
            output.type = Json::Type::Array;
            whitespace();
            if (take(']')) return true;
            do {
                Json child;
                if (!value(child, depth + 1)) return false;
                output.array.push_back(std::move(child));
                whitespace();
                if (take(']')) return true;
            } while (take(','));
            return false;
        }
        if (word("null")) return true;
        output.type = Json::Type::Boolean;
        if (word("false")) return true;
        if (word("true")) { output.boolean = true; return true; }
        output.type = Json::Type::Number;
        return number(output.text);
    }
};
} // namespace

const Json* Json::get(std::string_view key) const
{
    const auto found = object.find(std::string(key));
    return found == object.end() ? nullptr : &found->second;
}

std::optional<Json> readJson(std::string_view input) { return Reader(input).read(); }

bool validUtf8(std::string_view input)
{
    std::size_t pos = 0;
    std::uint32_t code = 0;
    while (pos < input.size()) if (!scalar(input, pos, code)) return false;
    return true;
}

bool validText(std::string_view input, std::size_t limit)
{
    if (input.size() > limit || !validUtf8(input)) return false;
    for (char raw : input) {
        const auto c = static_cast<unsigned char>(raw);
        if (c < 0x20 || c == 0x7f || c == '<' || c == '>') return false;
    }
    return true;
}

std::string quoteJson(std::string_view input)
{
    std::string output = "\"";
    for (char raw : input) {
        const auto c = static_cast<unsigned char>(raw);
        if (c == '"' || c == '\\') output += '\\';
        if (c < 0x20) {
            constexpr char hex[] = "0123456789abcdef";
            output += "\\u00";
            output += hex[c >> 4];
            output += hex[c & 15];
        } else output += static_cast<char>(c);
    }
    output += '"';
    return output;
}
} // namespace ReleaseUpdate::Detail
