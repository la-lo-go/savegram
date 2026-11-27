#include "updates.hpp"

#include "json.hpp"

static std::string textOf(const Json* j) { return j && j->type == Json::String ? j->str : ""; }
static long long numberOf(const Json* j) { return j && j->type == Json::Number ? j->num : 0; }

static std::string nameOf(const Json* person) {
    std::string name = textOf(person ? person->get("first_name") : nullptr);
    std::string user = textOf(person ? person->get("username") : nullptr);
    return !name.empty() ? name : user.empty() ? "" : "@" + user;
}

// The name of the sender, or of the chat when the message has no sender.
static std::string senderName(const Json* from, const Json* chat) {
    std::string name = nameOf(from);
    return name.empty() ? nameOf(chat) : name;
}

static TgDocument readDocument(const Json& d, long long date) {
    return {textOf(d.get("file_id")), textOf(d.get("file_name")), numberOf(d.get("file_size")), date};
}

static void readMessage(const Json& m, TgUpdate& u) {
    const Json* chat = m.get("chat");
    const Json* id = chat ? chat->get("id") : nullptr;
    if (!id || id->type != Json::Number) return;  // no chat: nothing to answer
    u.chatId = std::to_string(id->num);
    u.isPrivate = textOf(chat->get("type")) == "private";
    u.text = textOf(m.get("text"));
    u.sender = senderName(m.get("from"), chat);
    const Json* d = m.get("document");
    if (!d) return;
    u.doc = readDocument(*d, numberOf(m.get("date")));
    u.hasDocument = !u.doc.fileId.empty();
}

std::string parseUpdates(const std::string& body, std::vector<TgUpdate>& out) {
    Json root;
    const Json* list = jsonParse(body, root) ? root.get("result") : nullptr;
    if (!list || list->type != Json::Array) return "Telegram: the answer is not readable";
    for (const Json& item : list->vals) {
        TgUpdate u;
        u.id = numberOf(item.get("update_id"));
        if (u.id <= 0) continue;
        if (const Json* m = item.get("message")) readMessage(*m, u);
        out.push_back(u);
    }
    return "";
}

bool pendingGone(long long pendingNext, const std::vector<TgUpdate>& fresh) {
    return fresh.empty() || fresh.front().id >= pendingNext;
}
