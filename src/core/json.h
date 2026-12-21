#pragma once

#include <string>
#include <utility>
#include <vector>

// A small recursive-descent JSON reader for the core's own persistence file.
// It is deliberately independent of the flat command readers in main.cpp: the
// settings file is nested, written by this core and read back by it, so only
// the subset it produces has to round-trip.

namespace nyx::json {

struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string string;
    std::vector<Value> array;
    std::vector<std::pair<std::string, Value>> object;

    bool isObject() const { return type == Type::Object; }
    bool isArray() const { return type == Type::Array; }
    bool isString() const { return type == Type::String; }
    bool isNumber() const { return type == Type::Number; }
    bool isBool() const { return type == Type::Bool; }

    const Value* find(const std::string& key) const;
    std::string stringOr(const char* key, const std::string& fallback = {}) const;
    double numberOr(const char* key, double fallback = 0.0) const;
    bool boolOr(const char* key, bool fallback = false) const;
};

bool parse(const std::string& text, Value* out, std::string* error);
std::string escape(const std::string& text);
std::string quote(const std::string& text);

}  // namespace nyx::json
