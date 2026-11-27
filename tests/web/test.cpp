#include <cstdio>
#include <string>

#include "webparse.hpp"

static int fails = 0, total = 0;
#define CHECK(c) do { total++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static Parse P(const std::string& s, WebRequest& r) { return parseRequest(s, r); }

int main() {
    WebRequest r;
    // good requests
    CHECK(P("GET /?k=abc HTTP/1.1\r\nHost: x\r\n\r\n", r) == Parse::Ok && r.method == "GET" && r.path == "/" && r.query == "k=abc");
    CHECK(P("GET /status?k=a%20b&x=1 HTTP/1.0\r\n\r\n", r) == Parse::Ok && r.path == "/status" && r.query == "k=a%20b&x=1");
    CHECK(P("POST /save?k=1 HTTP/1.1\r\nContent-Length: 11\r\n\r\ntoken=a&b=c", r) == Parse::Ok && r.body == "token=a&b=c");
    CHECK(P("POST /save HTTP/1.1\r\ncontent-LENGTH:  3 \r\n\r\nabc", r) == Parse::Ok && r.body == "abc");
    CHECK(P("POST /detect HTTP/1.1\r\nContent-Length: 0\r\n\r\n", r) == Parse::Ok && r.body.empty());
    // incomplete: slow or split client
    CHECK(P("", r) == Parse::Incomplete);
    CHECK(P("GET / HTTP/1.1\r\nHost", r) == Parse::Incomplete);
    CHECK(P("POST /save HTTP/1.1\r\nContent-Length: 10\r\n\r\nabc", r) == Parse::Incomplete);
    // bad requests
    CHECK(P("GARBAGE\r\n\r\n", r) == Parse::Bad);
    CHECK(P("GET HTTP/1.1\r\n\r\n", r) == Parse::Bad);
    CHECK(P("GET x HTTP/1.1\r\n\r\n", r) == Parse::Bad);               // no leading slash
    CHECK(P("GET / FTP/1.1\r\n\r\n", r) == Parse::Bad);
    CHECK(P("GET /a b HTTP/1.1\r\n\r\n", r) == Parse::Bad);            // space in the target
    CHECK(P("GETGETGETGET / HTTP/1.1\r\n\r\n", r) == Parse::Bad);       // method too long
    CHECK(P(std::string("GET /\0 HTTP/1.1\r\n\r\n", 19), r) == Parse::Bad);  // NUL
    CHECK(P("POST /save HTTP/1.1\r\n\r\n", r) == Parse::Bad);          // POST without length
    CHECK(P("POST /save HTTP/1.1\r\nContent-Length: abc\r\n\r\n", r) == Parse::Bad);
    CHECK(P("POST /save HTTP/1.1\r\nContent-Length: -5\r\n\r\n", r) == Parse::Bad);
    CHECK(P("POST /save HTTP/1.1\r\nContent-Length: 99999999999999\r\n\r\n", r) == Parse::Bad);
    CHECK(P("POST /save HTTP/1.1\r\nContent-Length: 1\r\nContent-Length: 2\r\n\r\nab", r) == Parse::Bad);
    CHECK(P("POST /save HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n", r) == Parse::Bad);
    CHECK(P("\r\n\r\n", r) == Parse::Bad);
    // huge requests
    CHECK(P(std::string(MAX_REQUEST, 'a'), r) == Parse::TooBig);                     // no end of head
    CHECK(P("GET / HTTP/1.1\r\nX: " + std::string(MAX_REQUEST, 'a') + "\r\n\r\n", r) == Parse::TooBig);
    CHECK(P("POST /save HTTP/1.1\r\nContent-Length: 100000\r\n\r\n", r) == Parse::TooBig);
    CHECK(P("POST /save HTTP/1.1\r\nContent-Length: 8192\r\n\r\n", r) == Parse::TooBig);  // head + body over the limit
    // a body that is longer than its length: the rest is ignored
    CHECK(P("POST /save HTTP/1.1\r\nContent-Length: 2\r\n\r\nabcdef", r) == Parse::Ok && r.body == "ab");

    // URL decoding
    CHECK(urlDecode("a%20b+c") == "a b c");
    CHECK(urlDecode("%41%4a%4A") == "AJJ");
    CHECK(urlDecode("100%") == "100%");
    CHECK(urlDecode("%zz%4") == "%zz%4");
    CHECK(urlDecode("%") == "%" && urlDecode("") == "");
    CHECK(urlDecode("%00").size() == 1);
    // form fields
    std::string v;
    CHECK(formValue("token=1%3AAB&chat=-100", "chat", v) && v == "-100");
    CHECK(formValue("token=1%3AAB&chat=-100", "token", v) && v == "1:AB");
    CHECK(!formValue("token=1", "chat", v));
    CHECK(formValue("a=&b=2", "a", v) && v.empty());
    CHECK(formValue("a=1&a=2", "a", v) && v == "1");
    CHECK(!formValue("", "a", v));
    CHECK(!formValue("a", "a", v));                    // no "="
    CHECK(formValue("&&a=1", "a", v) && v == "1");
    CHECK(formValue("t%6Fken=x", "token", v) && v == "x");
    // key check
    CHECK(keyMatches("k=0123abcd", "0123abcd"));
    CHECK(keyMatches("x=1&k=0123abcd", "0123abcd"));
    CHECK(!keyMatches("k=0123abce", "0123abcd"));
    CHECK(!keyMatches("k=0123abc", "0123abcd"));
    CHECK(!keyMatches("k=0123abcde", "0123abcd"));
    CHECK(!keyMatches("", "0123abcd"));
    CHECK(!keyMatches("k=", "0123abcd"));
    CHECK(!keyMatches("kk=0123abcd", "0123abcd"));
    CHECK(!keyMatches("k=", ""));                      // an empty key never matches
    // JSON escape
    CHECK(jsonEscape("a\"b\\c") == "a\\\"b\\\\c");
    CHECK(jsonEscape("a\nb\tc") == "a\\u000ab\\u0009c");
    CHECK(jsonEscape(std::string("a\0b", 3)) == "a\\u0000b");
    CHECK(jsonEscape("\xc3\xa9") == "\xc3\xa9");
    // trim
    CHECK(trimSpace("  a b \r\n") == "a b" && trimSpace("   ") == "" && trimSpace("") == "");
    // format checks
    CHECK(validToken("123456789:ABCdef_gh-IJ"));
    CHECK(!validToken("") && !validToken("a b") && !validToken("a\nchat_id=1") && !validToken("a=b"));
    CHECK(!validToken(std::string(129, 'a')) && validToken(std::string(128, 'a')));
    CHECK(!validToken("tok\xc3\xa9n"));
    CHECK(validChat("123") && validChat("-1001234567890"));
    CHECK(!validChat("") && !validChat("-") && !validChat("12a") && !validChat("1-2") && !validChat("+5") && !validChat("1\n2"));
    CHECK(!validChat(std::string(33, '1')));
    // mask: the full token never shows
    std::string tok = "123456789:ABCdefGHIjklMNOpqrSTUvwxyz";
    std::string m = maskToken(tok);
    CHECK(m == "123456789:****wxyz" && m.find("ABCdef") == std::string::npos);
    CHECK(maskToken("abc") == "****" && maskToken("") == "****");
    CHECK(maskToken("abcdefghijklmnop") == "****mnop");  // no colon: no prefix
    CHECK(maskToken("12345678901:") == "****");           // short and malformed
    CHECK(maskToken("123456789:abcdefgh") == "****efgh"); // 8 characters after the colon: no prefix
    CHECK(maskToken("123456789:abcdefghi") == "123456789:****fghi");
    CHECK(maskToken("12345678901234567890:") == "****890:");

    printf("%d checks, %d failed\n", total, fails);
    return fails != 0;
}
