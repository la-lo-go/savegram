// Native test of source/json.cpp and source/updates.cpp. No libnx, no curl.
#include <cstdio>
#include <string>
#include <vector>

#include "json.hpp"
#include "updates.hpp"

static int fails = 0, runs = 0;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static std::string upd(const std::string& body, std::vector<TgUpdate>& v) { return parseUpdates(body, v); }

static std::string wrap(const std::string& items) { return "{\"ok\":true,\"result\":[" + items + "]}"; }

static const char* TEXT_CMD =
    "{\"update_id\":100,\"message\":{\"message_id\":5,\"from\":{\"id\":42,\"is_bot\":false,\"first_name\":\"Ana\",\"language_code\":\"es\"},"
    "\"chat\":{\"id\":42,\"first_name\":\"Ana\",\"type\":\"private\"},\"date\":1700000000,\"text\":\"/backup@MyBot now\","
    "\"entities\":[{\"offset\":0,\"length\":12,\"type\":\"bot_command\"}]}}";
static const char* START_PRIVATE =
    "{\"update_id\":101,\"message\":{\"message_id\":6,\"from\":{\"id\":77},\"chat\":{\"id\":77,\"type\":\"private\"},\"date\":1700000001,\"text\":\"/start\"}}";
static const char* GROUP_MSG =
    "{\"update_id\":102,\"message\":{\"message_id\":7,\"chat\":{\"id\":-1001234567890,\"title\":\"Team\",\"type\":\"supergroup\"},\"date\":1700000002,\"text\":\"/list\"}}";
static const char* DOC_MSG =
    "{\"update_id\":103,\"message\":{\"message_id\":8,\"chat\":{\"id\":42,\"type\":\"private\"},\"date\":1700000003,"
    "\"document\":{\"file_name\":\"Zelda_20260101.zip\",\"mime_type\":\"application\\/zip\",\"file_id\":\"BQACAgQAAxk\",\"file_unique_id\":\"AgAD\",\"file_size\":1234567}}}";

static void testUpdates() {
    std::vector<TgUpdate> v;
    CHECK(upd(wrap(std::string(TEXT_CMD) + "," + START_PRIVATE + "," + GROUP_MSG + "," + DOC_MSG), v).empty());
    CHECK(v.size() == 4);
    CHECK(v[0].id == 100 && v[0].chatId == "42" && v[0].isPrivate && v[0].text == "/backup@MyBot now" && !v[0].hasDocument);
    CHECK(v[1].id == 101 && v[1].chatId == "77" && v[1].text == "/start");
    CHECK(v[2].chatId == "-1001234567890" && !v[2].isPrivate && v[2].text == "/list");
    CHECK(v[3].hasDocument && v[3].doc.fileId == "BQACAgQAAxk" && v[3].doc.fileName == "Zelda_20260101.zip");
    CHECK(v[0].sender == "Ana" && v[1].sender.empty());
    CHECK(upd(wrap("{\"update_id\":5,\"message\":{\"from\":{\"username\":\"bob\"},\"chat\":{\"id\":1,\"type\":\"private\"}}}"), v).empty() && v.back().sender == "@bob");
    CHECK(v[3].doc.size == 1234567 && v[3].doc.date == 1700000003 && v[3].text.empty());
}

static void testOtherUpdateKinds() {
    std::vector<TgUpdate> v;
    // An edited message has no "message" key: the ID counts, the chat stays empty.
    CHECK(upd(wrap("{\"update_id\":9,\"edited_message\":{\"chat\":{\"id\":1,\"type\":\"private\"},\"text\":\"x\"}}"), v).empty());
    CHECK(v.size() == 1 && v[0].id == 9 && v[0].chatId.empty());
    v.clear();
    // No update_id: skipped. Wrong types: no crash, empty fields.
    CHECK(upd(wrap("{\"message\":{}},{\"update_id\":\"5\"},{\"update_id\":6,\"message\":{\"chat\":{\"id\":\"x\"},\"text\":5}},"
                   "{\"update_id\":7,\"message\":{\"chat\":{\"id\":3,\"type\":4},\"document\":{\"file_id\":9},\"text\":null}},"
                   "{\"update_id\":8,\"message\":[1,2]},5,null,[]"), v).empty());
    CHECK(v.size() == 3 && v[0].id == 6 && v[0].chatId.empty());
    CHECK(v[1].id == 7 && v[1].chatId == "3" && !v[1].isPrivate && !v[1].hasDocument && v[1].text.empty());
    CHECK(v[2].id == 8 && v[2].chatId.empty());
    v.clear();
    CHECK(upd(wrap(""), v).empty() && v.empty());
}

static void testEscapes() {
    std::vector<TgUpdate> v;
    std::string m = "{\"update_id\":1,\"message\":{\"chat\":{\"id\":1,\"type\":\"private\"},\"text\":"
                    "\"q\\\" b\\\\ n\\n t\\t s\\/ \\u00e9 \\u20ac \\ud83d\\ude00 \\u0041\"}}";
    CHECK(upd(wrap(m), v).empty() && v.size() == 1);
    CHECK(v[0].text == "q\" b\\ n\n t\t s/ \xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80 A");
    // Raw UTF-8 passes through. A key with an escape still matches.
    v.clear();
    CHECK(upd(wrap("{\"update_id\":2,\"message\":{\"chat\":{\"id\":2,\"typ\\u0065\":\"private\"},\"text\":\"ni\xC3\xB1o\"}}"), v).empty());
    CHECK(v[0].isPrivate && v[0].text == "ni\xC3\xB1o");
    // Lone surrogates become U+FFFD. A high surrogate before a normal escape keeps the escape.
    v.clear();
    CHECK(upd(wrap("{\"update_id\":3,\"message\":{\"chat\":{\"id\":3},\"text\":\"\\ud83d|\\ude00|\\ud83d\\u0041\"}}"), v).empty());
    CHECK(v[0].text == "\xEF\xBF\xBD|\xEF\xBF\xBD|\xEF\xBF\xBD" "A");
}

static void testBadInput() {
    std::vector<TgUpdate> v;
    std::string good = wrap(std::string(TEXT_CMD) + "," + DOC_MSG);
    // Every cut of a good body must fail without a crash.
    for (size_t n = 0; n < good.size(); n++) {
        v.clear();
        CHECK(!upd(good.substr(0, n), v).empty());
    }
    const char* bad[] = {"", "   ", "null", "[]", "{}", "{\"ok\":true}", "{\"result\":5}", "{\"result\":[}", "not json",
        "{\"result\":[{\"update_id\":1,}]}", "{\"result\":[{\"update_id\":1}],}", "{\"result\":[] x}", "{\"result\":[]}}",
        "{\"result\":[{\"update_id\":01x}]}", "{\"result\":[{\"update_id\":-}]}", "{\"result\":[{\"update_id\":1.}]}",
        "{\"result\":[{\"update_id\":1e}]}", "{\"result\":[\"\\q\"]}", "{\"result\":[\"\\u12\"]}", "{\"result\":[\"\\uZZZZ\"]}",
        "{\"result\":[\"a\nb\"]}", "{\"result\":[tru]}", "{result:[]}", "{\"result\" []}", "{\"a\":1 \"b\":2}"};
    for (const char* b : bad) {
        v.clear();
        CHECK(!upd(b, v).empty());
    }
    // Deep nesting must fail and not overflow the stack.
    std::string deep(100000, '[');
    Json j;
    CHECK(!jsonParse(deep, j));
    CHECK(!jsonParse("{\"result\":" + std::string(5000, '[') + std::string(5000, ']') + "}", j));
    std::string ok30 = std::string(30, '[') + std::string(30, ']');
    CHECK(jsonParse(ok30, j));
    // A string with bytes of any value: no crash.
    std::string junk = "{\"result\":[{\"update_id\":1,\"message\":{\"chat\":{\"id\":1},\"text\":\"";
    for (int c = 0x20; c < 256; c++) if (c != '"' && c != '\\') junk += char(c);
    junk += "\"}}]}";
    v.clear();
    CHECK(upd(junk, v).empty() && v.size() == 1 && v[0].text.size() > 200);
    v.clear();
    std::string nul = "{\"result\":[{\"update_id\":1,\"message\":{\"chat\":{\"id\":1},\"text\":\"a";
    nul += '\0';
    nul += "b\"}}]}";
    CHECK(!upd(nul, v).empty());  // a raw control character is not valid JSON
}

static void testPending() {
    std::vector<TgUpdate> v;
    CHECK(pendingGone(11, v));  // nothing comes back: Telegram applied the confirm, so run the batch
    TgUpdate a, b;
    a.id = 11, b.id = 10;
    v = {a};
    CHECK(pendingGone(11, v));  // only newer updates: the batch is gone
    v = {b, a};
    CHECK(!pendingGone(11, v));  // the batch comes again: drop the pending copy
    a.id = 50;
    v = {a};
    CHECK(pendingGone(11, v));
}

static void testNumbers() {
    Json j;
    CHECK(jsonParse("[0,-7,123456789012,-1001234567890,1.9,1e3,-0.5E+2,9223372036854775807]", j));
    CHECK(j.vals.size() == 8 && j.vals[0].num == 0 && j.vals[1].num == -7 && j.vals[2].num == 123456789012LL);
    CHECK(j.vals[3].num == -1001234567890LL && j.vals[4].num == 1 && j.vals[5].num == 1 && j.vals[6].num == 0);
    CHECK(jsonParse("[99999999999999999999999]", j));  // too big: saturates, no crash
    CHECK(jsonParse(" { \"a\" : [ true , false , null ] , \"a\" : 2 } ", j));
    CHECK(j.get("a") && j.get("a")->vals.size() == 3 && j.get("a")->vals[0].flag && !j.get("a")->vals[1].flag);
    CHECK(j.get("a")->vals[2].type == Json::Null && j.get("missing") == nullptr);
    CHECK(jsonParse("5", j) && j.get("a") == nullptr);
}

int main() {
    testUpdates();
    testOtherUpdateKinds();
    testEscapes();
    testBadInput();
    testNumbers();
    testPending();
    printf("%d checks, %d failed\n", runs, fails);
    return fails ? 1 : 0;
}
