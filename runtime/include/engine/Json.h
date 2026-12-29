#pragma once
#include <string>
#include <utility>
#include <vector>

namespace engine {

// Minimal dependency-free JSON value + parser (subset sufficient for scene
// files, but handles full JSON grammar: objects, arrays, strings with
// escapes, numbers, bool, null).
struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0;
    std::string str;
    std::vector<Json> array;
    std::vector<std::pair<std::string, Json>> object;

    bool isObject() const { return type == Type::Object; }
    bool isArray() const { return type == Type::Array; }
    bool isNumber() const { return type == Type::Number; }
    bool isString() const { return type == Type::String; }
    bool isBool() const { return type == Type::Bool; }
    const Json* find(const std::string& key) const {
        if (!isObject()) return nullptr;
        for (const auto& [k, v] : object)
            if (k == key) return &v;
        return nullptr;
    }
};

struct JsonParseResult {
    bool ok = false;
    Json value;
    std::string error;
};

JsonParseResult parseJson(const std::string& text);

} // namespace engine
