#pragma once
#include <string>
#include <vector>

// A JSON value. Arrays and objects keep their children in vals. An object also keeps the keys, in the same order.
struct Json {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    std::string str;                // the text of a String
    long long num = 0;              // the whole part of a Number: "1.9" and "1e3" give 1; saturates when too big
    bool flag = false;              // the value of a Bool
    std::vector<std::string> keys;  // Object only
    std::vector<Json> vals;

    // The first member with this key. Returns nullptr when this is not an object or the key is missing.
    const Json* get(const char* key) const;
};

// Reads text as one JSON value. Leading zeros in a number are accepted. Returns false for bad or truncated text, and for nesting deeper than 32 levels.
// A String holds UTF-8. A lone surrogate escape becomes U+FFFD.
bool jsonParse(const std::string& text, Json& out);
