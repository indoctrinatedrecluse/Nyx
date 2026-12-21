#include "json.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace nyx::json {

namespace {

constexpr int kMaxDepth = 48;

struct Parser {
    const std::string& text;
    std::size_t pos = 0;
    std::string error;

    bool fail(const char* message)
    {
        if (error.empty()) error = message;
        return false;
    }

    void skipSpace()
    {
        while (pos < text.size()
               && (text[pos] == ' ' || text[pos] == '\t' || text[pos] == '\n' || text[pos] == '\r'))
            ++pos;
    }

    bool consume(char expected)
    {
        skipSpace();
        if (pos >= text.size() || text[pos] != expected) return false;
        ++pos;
        return true;
    }

    bool parseString(std::string* out)
    {
        if (pos >= text.size() || text[pos] != '"') return fail("expected string");
        ++pos;
        std::string value;
        while (pos < text.size() && text[pos] != '"') {
            char c = text[pos++];
            if (c != '\\') {
                value += c;
                continue;
            }
            if (pos >= text.size()) return fail("unterminated escape");
            const char esc = text[pos++];
            switch (esc) {
            case '"': value += '"'; break;
            case '\\': value += '\\'; break;
            case '/': value += '/'; break;
            case 'b': value += '\b'; break;
            case 'f': value += '\f'; break;
            case 'n': value += '\n'; break;
            case 'r': value += '\r'; break;
            case 't': value += '\t'; break;
            case 'u': {
                if (pos + 4 > text.size()) return fail("short unicode escape");
                unsigned code = 0;
                for (int i = 0; i < 4; ++i) {
                    const char h = text[pos + i];
                    code <<= 4;
                    if (h >= '0' && h <= '9') code |= static_cast<unsigned>(h - '0');
                    else if (h >= 'a' && h <= 'f') code |= static_cast<unsigned>(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F') code |= static_cast<unsigned>(h - 'A' + 10);
                    else return fail("bad unicode escape");
                }
                pos += 4;
                if (code < 0x80) {
                    value += static_cast<char>(code);
                } else if (code < 0x800) {
                    value += static_cast<char>(0xC0 | (code >> 6));
                    value += static_cast<char>(0x80 | (code & 0x3F));
                } else {
                    value += static_cast<char>(0xE0 | (code >> 12));
                    value += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                    value += static_cast<char>(0x80 | (code & 0x3F));
                }
                break;
            }
            default: return fail("unknown escape");
            }
        }
        if (pos >= text.size()) return fail("unterminated string");
        ++pos;
        *out = std::move(value);
        return true;
    }

    bool parseNumber(Value* out)
    {
        const char* begin = text.c_str() + pos;
        char* end = nullptr;
        const double number = std::strtod(begin, &end);
        if (end == begin) return fail("expected number");
        pos = static_cast<std::size_t>(end - text.c_str());
        out->type = Value::Type::Number;
        out->number = number;
        return true;
    }

    bool parseValue(Value* out, int depth)
    {
        if (depth > kMaxDepth) return fail("nesting too deep");
        skipSpace();
        if (pos >= text.size()) return fail("unexpected end of input");
        const char c = text[pos];
        if (c == '{') {
            ++pos;
            out->type = Value::Type::Object;
            skipSpace();
            if (pos < text.size() && text[pos] == '}') {
                ++pos;
                return true;
            }
            for (;;) {
                skipSpace();
                std::string key;
                if (!parseString(&key)) return false;
                if (!consume(':')) return fail("expected ':'");
                Value child;
                if (!parseValue(&child, depth + 1)) return false;
                out->object.emplace_back(std::move(key), std::move(child));
                skipSpace();
                if (pos < text.size() && text[pos] == ',') {
                    ++pos;
                    continue;
                }
                if (pos < text.size() && text[pos] == '}') {
                    ++pos;
                    return true;
                }
                return fail("expected ',' or '}'");
            }
        }
        if (c == '[') {
            ++pos;
            out->type = Value::Type::Array;
            skipSpace();
            if (pos < text.size() && text[pos] == ']') {
                ++pos;
                return true;
            }
            for (;;) {
                Value child;
                if (!parseValue(&child, depth + 1)) return false;
                out->array.push_back(std::move(child));
                skipSpace();
                if (pos < text.size() && text[pos] == ',') {
                    ++pos;
                    continue;
                }
                if (pos < text.size() && text[pos] == ']') {
                    ++pos;
                    return true;
                }
                return fail("expected ',' or ']'");
            }
        }
        if (c == '"') {
            out->type = Value::Type::String;
            return parseString(&out->string);
        }
        if (text.compare(pos, 4, "true") == 0) {
            pos += 4;
            out->type = Value::Type::Bool;
            out->boolean = true;
            return true;
        }
        if (text.compare(pos, 5, "false") == 0) {
            pos += 5;
            out->type = Value::Type::Bool;
            out->boolean = false;
            return true;
        }
        if (text.compare(pos, 4, "null") == 0) {
            pos += 4;
            out->type = Value::Type::Null;
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) return parseNumber(out);
        return fail("unexpected character");
    }
};

}  // namespace

const Value* Value::find(const std::string& key) const
{
    if (type != Type::Object) return nullptr;
    for (const auto& entry : object) {
        if (entry.first == key) return &entry.second;
    }
    return nullptr;
}

std::string Value::stringOr(const char* key, const std::string& fallback) const
{
    const Value* v = find(key);
    return v && v->isString() ? v->string : fallback;
}

double Value::numberOr(const char* key, double fallback) const
{
    const Value* v = find(key);
    return v && v->isNumber() ? v->number : fallback;
}

bool Value::boolOr(const char* key, bool fallback) const
{
    const Value* v = find(key);
    return v && v->isBool() ? v->boolean : fallback;
}

bool parse(const std::string& text, Value* out, std::string* error)
{
    Parser parser{text};
    Value value;
    if (!parser.parseValue(&value, 0)) {
        if (error) *error = parser.error.empty() ? "invalid JSON" : parser.error;
        return false;
    }
    parser.skipSpace();
    if (parser.pos != text.size()) {
        if (error) *error = "trailing characters after JSON value";
        return false;
    }
    *out = std::move(value);
    return true;
}

std::string escape(const std::string& text)
{
    std::string out;
    out.reserve(text.size() + 8);
    for (const char c : text) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned char>(c));
                out += buf;
            } else {
                out += c;
            }
        }
    }
    return out;
}

std::string quote(const std::string& text)
{
    return "\"" + escape(text) + "\"";
}

}  // namespace nyx::json
