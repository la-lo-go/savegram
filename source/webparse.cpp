#include "webparse.hpp"

#include <algorithm>
#include <cctype>

std::string trimSpace(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

static std::string lower(std::string s) {
    for (char& c : s) c = char(tolower((unsigned char)c));
    return s;
}

static int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = char(c | 0x20);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

std::string urlDecode(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        int hi = s[i] == '%' && i + 2 < s.size() ? hexValue(s[i + 1]) : -1;
        int lo = hi >= 0 ? hexValue(s[i + 2]) : -1;
        if (lo >= 0) o += char(hi * 16 + lo), i += 2;
        else o += s[i] == '+' ? ' ' : s[i];
    }
    return o;
}

bool formValue(const std::string& form, const std::string& name, std::string& out) {
    size_t pos = 0;
    while (pos <= form.size()) {
        size_t end = std::min(form.find('&', pos), form.size());
        std::string pair = form.substr(pos, end - pos);
        size_t eq = pair.find('=');
        if (eq != std::string::npos && urlDecode(pair.substr(0, eq)) == name) {
            out = urlDecode(pair.substr(eq + 1));
            return true;
        }
        pos = end + 1;
    }
    return false;
}

bool keyMatches(const std::string& query, const std::string& key) {
    std::string got;
    if (key.empty() || !formValue(query, "k", got) || got.size() != key.size()) return false;
    unsigned diff = 0;
    for (size_t i = 0; i < key.size(); i++) diff |= (unsigned char)(got[i] ^ key[i]);
    return diff == 0;
}

std::string jsonEscape(const std::string& s) {
    static const char* HEX = "0123456789abcdef";
    std::string o;
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') o += '\\', o += char(c);
        else if (c < 0x20 || c == 0x7f) o += "\\u00", o += HEX[c >> 4], o += HEX[c & 15];
        else o += char(c);
    }
    return o;
}

static bool allOf(const std::string& s, size_t from, int (*kind)(int)) {
    return std::all_of(s.begin() + from, s.end(), [kind](char c) { return kind((unsigned char)c) != 0; });
}

static int tokenChar(int c) { return isalnum(c) || c == ':' || c == '_' || c == '-'; }

bool validToken(const std::string& s) { return !s.empty() && s.size() <= 128 && allOf(s, 0, tokenChar); }

bool validChat(const std::string& s) {
    size_t from = !s.empty() && s[0] == '-' ? 1 : 0;
    return s.size() > from && s.size() <= 32 && allOf(s, from, isdigit);
}

std::string maskToken(const std::string& t) {
    if (t.size() < 16) return "****";  // too short to show a part of it
    size_t colon = t.find(':');
    bool idPart = colon != std::string::npos && t.size() - colon - 1 > 8;  // show the bot number only for a real token
    return (idPart ? t.substr(0, colon + 1) : "") + "****" + t.substr(t.size() - 4);
}

// ---------------------------------------------------------------- request

static bool parseRequestLine(const std::string& line, WebRequest& r) {
    size_t a = line.find(' '), b = line.rfind(' ');
    if (a == std::string::npos || a == b) return false;
    std::string target = line.substr(a + 1, b - a - 1);
    r.method = line.substr(0, a);
    bool bad = line.compare(b + 1, 5, "HTTP/") != 0 || r.method.size() > 7 || target.empty() || target[0] != '/' ||
               target.find(' ') != std::string::npos ||
               std::any_of(line.begin(), line.end(), [](unsigned char c) { return c < 0x20 || c == 0x7f; });
    size_t q = target.find('?');
    r.path = target.substr(0, q);
    r.query = q == std::string::npos ? "" : target.substr(q + 1);
    return !bad;
}

// Reads Content-Length into len (-1 when there is none). Returns false for a chunked body or a bad length.
static bool readHeaders(const std::string& head, size_t from, long& len) {
    len = -1;
    while (from < head.size()) {
        size_t end = std::min(head.find("\r\n", from), head.size());
        std::string line = head.substr(from, end - from), name = lower(line.substr(0, line.find(':')));
        std::string value = trimSpace(line.substr(std::min(line.size(), name.size() + 1)));
        from = end + 2;
        if (name == "transfer-encoding") return false;
        if (name != "content-length") continue;
        if (value.empty() || value.size() > 6 || !allOf(value, 0, isdigit)) return false;
        long v = std::stol(value);
        if (len >= 0 && len != v) return false;  // two different lengths: a smuggling try
        len = v;
    }
    return true;
}

// Reads the request line and the headers. Returns Ok or Bad.
static Parse parseHead(const std::string& head, WebRequest& out, long& len) {
    size_t eol = head.find("\r\n");
    len = -1;
    if (!parseRequestLine(head.substr(0, eol), out)) return Parse::Bad;
    if (eol != std::string::npos && !readHeaders(head, eol + 2, len)) return Parse::Bad;
    return out.method == "POST" && len < 0 ? Parse::Bad : Parse::Ok;
}

Parse parseRequest(const std::string& buf, WebRequest& out) {
    size_t end = buf.find("\r\n\r\n");
    if (end == std::string::npos) return buf.size() >= MAX_REQUEST ? Parse::TooBig : Parse::Incomplete;
    if (end + 4 > MAX_REQUEST) return Parse::TooBig;
    long len;
    Parse p = parseHead(buf.substr(0, end), out, len);
    if (p != Parse::Ok) return p;
    size_t total = end + 4 + size_t(std::max(len, 0L));
    if (total > MAX_REQUEST) return Parse::TooBig;
    if (buf.size() < total) return Parse::Incomplete;
    out.body = buf.substr(end + 4, total - end - 4);
    return Parse::Ok;
}
