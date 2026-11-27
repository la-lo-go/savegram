#include "json.hpp"

#include <cstdlib>
#include <cstring>

const Json* Json::get(const char* key) const {
    for (size_t i = 0; type == Object && i < keys.size(); i++)
        if (keys[i] == key) return &vals[i];
    return nullptr;
}

namespace {

const int MAX_DEPTH = 32;

struct Parser {
    const std::string& s;
    size_t i = 0;
    int depth = 0;

    char peek() const { return i < s.size() ? s[i] : '\0'; }
    void space() {
        while (peek() == ' ' || peek() == '\t' || peek() == '\n' || peek() == '\r') i++;
    }
    bool take(char c) { return peek() == c ? (i++, true) : false; }

    bool value(Json& out);
    bool items(Json& out, char end);
    bool key(Json& out);
    bool string(std::string& out);
    bool escape(std::string& out);
    bool unicode(std::string& out);
    bool hex4(size_t pos, unsigned& v) const;
    bool digits();
    bool exponent();
    bool number(Json& out);
    bool literal(Json& out);
};

void putUtf8(std::string& out, unsigned cp) {
    if (cp < 0x80) return out.push_back(char(cp));
    if (cp < 0x800) return out.push_back(char(0xC0 | cp >> 6)), out.push_back(char(0x80 | (cp & 0x3F)));
    if (cp < 0x10000) {
        out.push_back(char(0xE0 | cp >> 12));
        out.push_back(char(0x80 | (cp >> 6 & 0x3F)));
        return out.push_back(char(0x80 | (cp & 0x3F)));
    }
    out.push_back(char(0xF0 | cp >> 18));
    out.push_back(char(0x80 | (cp >> 12 & 0x3F)));
    out.push_back(char(0x80 | (cp >> 6 & 0x3F)));
    out.push_back(char(0x80 | (cp & 0x3F)));
}

bool Parser::value(Json& out) {
    space();
    switch (peek()) {
        case '{': i++, out.type = Json::Object; return items(out, '}');
        case '[': i++, out.type = Json::Array; return items(out, ']');
        case '"': i++, out.type = Json::String; return string(out.str);
        case 't': case 'f': case 'n': return literal(out);
        default: return number(out);
    }
}

// Reads the members after an opening bracket, up to the closing bracket end.
bool Parser::items(Json& out, char end) {
    if (++depth > MAX_DEPTH) return false;
    space();
    if (take(end)) return depth--, true;
    for (;;) {
        if (out.type == Json::Object && !key(out)) return false;
        out.vals.emplace_back();
        if (!value(out.vals.back())) return false;
        space();
        if (take(end)) return depth--, true;
        if (!take(',')) return false;
    }
}

bool Parser::key(Json& out) {
    space();
    std::string k;
    if (!take('"') || !string(k)) return false;
    out.keys.push_back(k);
    space();
    return take(':');
}

// Reads the text after an opening quote, up to the closing quote.
bool Parser::string(std::string& out) {
    while (i < s.size()) {
        char c = s[i++];
        if (c == '"') return true;
        if (static_cast<unsigned char>(c) < 0x20) return false;  // JSON forbids raw control characters
        if (c != '\\') out.push_back(c);
        else if (!escape(out)) return false;
    }
    return false;  // no closing quote: the text is cut
}

bool Parser::escape(std::string& out) {
    // The letter after a backslash, and what it means.
    static const char SHORT[] = "\"\\/bfnrt", LONG[] = "\"\\/\b\f\n\r\t";
    if (i >= s.size()) return false;
    char c = s[i++];
    if (c == 'u') return unicode(out);
    const char* p = c ? strchr(SHORT, c) : nullptr;
    if (!p) return false;
    out.push_back(LONG[p - SHORT]);
    return true;
}

bool Parser::hex4(size_t pos, unsigned& v) const {
    if (pos + 4 > s.size()) return false;
    v = 0;
    for (size_t k = pos; k < pos + 4; k++) {
        char c = s[k];
        unsigned d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 16;
        if (d > 15) return false;
        v = v * 16 + d;
    }
    return true;
}

// Reads the hex digits of \uXXXX. A surrogate pair gives one code point; a lone surrogate gives U+FFFD.
bool Parser::unicode(std::string& out) {
    unsigned cp, low;
    if (!hex4(i, cp)) return false;
    i += 4;
    bool high = cp >= 0xD800 && cp < 0xDC00;
    if (high && s.compare(i, 2, "\\u") == 0 && hex4(i + 2, low) && low >= 0xDC00 && low < 0xE000) {
        i += 6;
        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
    } else if (cp >= 0xD800 && cp < 0xE000) {
        cp = 0xFFFD;
    }
    putUtf8(out, cp);
    return true;
}

bool Parser::digits() {
    size_t start = i;
    while (peek() >= '0' && peek() <= '9') i++;
    return i > start;
}

bool Parser::exponent() {
    if (!take('e') && !take('E')) return true;
    if (!take('+')) take('-');
    return digits();
}

bool Parser::number(Json& out) {
    size_t start = i;
    take('-');
    if (!digits() || (take('.') && !digits()) || !exponent()) return false;
    out.type = Json::Number;
    out.num = strtoll(s.substr(start, i - start).c_str(), nullptr, 10);
    return true;
}

bool Parser::literal(Json& out) {
    for (const char* word : {"true", "false", "null"}) {
        if (s.compare(i, std::string(word).size(), word) != 0) continue;
        i += std::string(word).size();
        out.type = word[0] == 'n' ? Json::Null : Json::Bool;
        out.flag = word[0] == 't';
        return true;
    }
    return false;
}

}  // namespace

bool jsonParse(const std::string& text, Json& out) {
    Parser p{text};
    out = Json();
    if (!p.value(out)) return false;
    p.space();
    return p.i == text.size();
}
