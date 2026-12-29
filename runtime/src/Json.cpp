#include "engine/Json.h"
#include <cctype>
#include <cmath>
#include <cstdlib>

namespace engine {
namespace {

struct Parser {
    const std::string& s;
    std::size_t pos = 0;
    std::string error;

    void skipWs() {
        while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) ++pos;
    }
    bool fail(const std::string& msg) {
        if (error.empty()) error = msg + " at offset " + std::to_string(pos);
        return false;
    }
    bool consume(char c) {
        skipWs();
        if (pos < s.size() && s[pos] == c) { ++pos; return true; }
        return false;
    }
    bool parseValue(Json& out, int depth) {
        if (depth > 128) return fail("nesting too deep");
        skipWs();
        if (pos >= s.size()) return fail("unexpected end");
        char c = s[pos];
        if (c == '{') return parseObject(out, depth);
        if (c == '[') return parseArray(out, depth);
        if (c == '"') { out.type = Json::Type::String; return parseString(out.str); }
        if (c == 't') return parseLiteral("true", Json::Type::Bool, true, out);
        if (c == 'f') return parseLiteral("false", Json::Type::Bool, false, out);
        if (c == 'n') return parseLiteral("null", Json::Type::Null, false, out);
        return parseNumber(out);
    }
    bool parseLiteral(const char* lit, Json::Type type, bool value, Json& out) {
        std::size_t len = std::string(lit).size();
        if (s.compare(pos, len, lit) != 0) return fail("invalid literal");
        pos += len;
        out.type = type;
        out.boolean = value;
        return true;
    }
    bool parseNumber(Json& out) {
        std::size_t start = pos;
        if (pos < s.size() && s[pos] == '-') ++pos;
        bool anyDigit = false;
        while (pos < s.size() &&
               (std::isdigit(static_cast<unsigned char>(s[pos])) || s[pos] == '.' ||
                s[pos] == 'e' || s[pos] == 'E' || s[pos] == '+' || s[pos] == '-')) {
            if (std::isdigit(static_cast<unsigned char>(s[pos]))) anyDigit = true;
            ++pos;
        }
        if (!anyDigit || pos == start) return fail("invalid number");
        std::string text = s.substr(start, pos - start);
        char* end = nullptr;
        double v = std::strtod(text.c_str(), &end);
        if (end != text.c_str() + text.size()) return fail("invalid number '" + text + "'");
        if (!std::isfinite(v)) return fail("non-finite number '" + text + "'");
        out.type = Json::Type::Number;
        out.number = v;
        return true;
    }
    bool parseString(std::string& out) {
        if (pos >= s.size() || s[pos] != '"') return fail("expected string");
        ++pos;
        out.clear();
        while (pos < s.size()) {
            char c = s[pos++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos >= s.size()) return fail("bad escape");
                char e = s[pos++];
                switch (e) {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'u': {
                        if (pos + 4 > s.size()) return fail("bad \\u escape");
                        unsigned code = 0;
                        for (int i = 0; i < 4; ++i) {
                            char h = s[pos++];
                            code <<= 4;
                            if (h >= '0' && h <= '9') code += static_cast<unsigned>(h - '0');
                            else if (h >= 'a' && h <= 'f') code += static_cast<unsigned>(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') code += static_cast<unsigned>(h - 'A' + 10);
                            else return fail("bad hex in \\u escape");
                        }
                        // Encode as UTF-8 (BMP only; surrogate pairs become '?').
                        if (code < 0x80) out += static_cast<char>(code);
                        else if (code < 0x800) {
                            out += static_cast<char>(0xC0 | (code >> 6));
                            out += static_cast<char>(0x80 | (code & 0x3F));
                        } else if (code >= 0xD800 && code <= 0xDFFF) out += '?';
                        else {
                            out += static_cast<char>(0xE0 | (code >> 12));
                            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                            out += static_cast<char>(0x80 | (code & 0x3F));
                        }
                        break;
                    }
                    default: return fail("unknown escape");
                }
            } else {
                out += c;
            }
        }
        return fail("unterminated string");
    }
    bool parseArray(Json& out, int depth) {
        ++pos; // [
        out.type = Json::Type::Array;
        if (consume(']')) return true;
        while (true) {
            Json elem;
            if (!parseValue(elem, depth + 1)) return false;
            out.array.push_back(std::move(elem));
            if (consume(']')) return true;
            if (!consume(',')) return fail("expected ',' or ']'");
        }
    }
    bool parseObject(Json& out, int depth) {
        ++pos; // {
        out.type = Json::Type::Object;
        if (consume('}')) return true;
        while (true) {
            skipWs();
            std::string key;
            if (!parseString(key)) return false;
            if (!consume(':')) return fail("expected ':'");
            Json value;
            if (!parseValue(value, depth + 1)) return false;
            out.object.emplace_back(std::move(key), std::move(value));
            if (consume('}')) return true;
            if (!consume(',')) return fail("expected ',' or '}'");
        }
    }
};

} // namespace

JsonParseResult parseJson(const std::string& text) {
    Parser p{text, 0, ""};
    JsonParseResult result;
    if (!p.parseValue(result.value, 0)) {
        result.error = p.error;
        return result;
    }
    p.skipWs();
    if (p.pos != text.size()) {
        result.error = "trailing characters at offset " + std::to_string(p.pos);
        return result;
    }
    result.ok = true;
    return result;
}

} // namespace engine
