#include "telegram.hpp"

#include <curl/curl.h>

#include "json.hpp"
#include "updates.hpp"

static std::string api(const std::string& token, const char* method) {
    return "https://api.telegram.org/bot" + token + "/" + method;
}

static size_t onWrite(char* data, size_t size, size_t n, void* out) {
    static_cast<std::string*>(out)->append(data, size * n);
    return size * n;
}

static int onProgress(void* fn, curl_off_t, curl_off_t, curl_off_t upTotal, curl_off_t upNow) {
    return (*static_cast<ProgressFn*>(fn))(upTotal > 0 ? double(upNow) / upTotal : 0) ? 0 : 1;
}

static std::string jsonString(const std::string& body, const std::string& key) {
    size_t p = body.find("\"" + key + "\":\"");
    if (p == std::string::npos) return body.substr(0, 200);
    p += key.size() + 4;
    return body.substr(p, body.find('"', p) - p);
}

// Plain words for the network errors a user can fix; the curl text for the rest.
static std::string netError(CURLcode rc) {
    switch (rc) {
        case CURLE_COULDNT_RESOLVE_HOST:
        case CURLE_COULDNT_CONNECT: return "Cannot reach Telegram. Check the internet connection.";
        case CURLE_OPERATION_TIMEDOUT: return "The connection is too slow or stopped. Try again.";
        case CURLE_SEND_ERROR:
        case CURLE_RECV_ERROR: return "The connection was lost during the send. Try again.";
        default: return std::string("Network error: ") + curl_easy_strerror(rc);
    }
}

static void addField(curl_mime* mime, const char* name, const std::string& value) {
    curl_mimepart* part = curl_mime_addpart(mime);
    curl_mime_name(part, name);
    curl_mime_data(part, value.c_str(), CURL_ZERO_TERMINATED);
}

// Posts mime (or nothing) to the method. Returns an empty string when Telegram answers "ok":true.
static std::string call(const std::string& url, curl_mime* (*build)(CURL*, void*), void* arg, ProgressFn& progress,
                        std::string& body) {
    CURL* c = curl_easy_init();
    if (!c) return "Could not start curl";
    curl_mime* mime = build ? build(c, arg) : nullptr;
    if (mime) curl_easy_setopt(c, CURLOPT_MIMEPOST, mime);
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_USERAGENT, "SaveGram");
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1L);  // stop when the link stalls for 30 s
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, onWrite);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &body);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, onProgress);
    curl_easy_setopt(c, CURLOPT_XFERINFODATA, &progress);
    CURLcode rc = curl_easy_perform(c);
    curl_mime_free(mime);
    curl_easy_cleanup(c);
    if (rc == CURLE_ABORTED_BY_CALLBACK) return "Send cancelled";
    if (rc != CURLE_OK) return netError(rc);
    if (body.find("\"ok\":true") != std::string::npos) return "";
    return "Telegram: " + jsonString(body, "description");
}

struct Fields {
    const Config& cfg;
    const std::string &text, *path, *filename;  // path is set only for a document
};

static curl_mime* buildFields(CURL* c, void* arg) {
    auto& f = *static_cast<Fields*>(arg);
    curl_mime* mime = curl_mime_init(c);
    addField(mime, "chat_id", f.cfg.chatId);
    addField(mime, f.path ? "caption" : "text", f.text);
    if (!f.path) return mime;
    curl_mimepart* part = curl_mime_addpart(mime);
    curl_mime_name(part, "document");
    curl_mime_filedata(part, f.path->c_str());
    curl_mime_filename(part, f.filename->c_str());
    return mime;
}

std::string tgSendDocument(const Config& cfg, const std::string& path, const std::string& filename,
                           const std::string& caption, ProgressFn progress) {
    Fields f{cfg, caption, &path, &filename};
    std::string body;
    return call(api(cfg.token, "sendDocument"), buildFields, &f, progress, body);
}

std::string tgSendMessage(const Config& cfg, const std::string& text, ProgressFn progress) {
    Fields f{cfg, text, nullptr, nullptr};
    std::string body;
    return call(api(cfg.token, "sendMessage"), buildFields, &f, progress, body);
}

std::string tgCheckBot(const std::string& token, std::string& username, ProgressFn progress) {
    std::string body, err = call(api(token, "getMe"), nullptr, nullptr, progress, body);
    if (err.empty()) username = jsonString(body, "username");
    return err;
}

using Params = std::vector<std::pair<std::string, std::string>>;

static curl_mime* buildParams(CURL* c, void* arg) {
    curl_mime* mime = curl_mime_init(c);
    for (const auto& p : *static_cast<Params*>(arg)) addField(mime, p.first.c_str(), p.second);
    return mime;
}

static std::string post(const std::string& token, const char* method, Params params, ProgressFn& progress,
                        std::string& body) {
    return call(api(token, method), buildParams, &params, progress, body);
}

std::string tgGetUpdates(const std::string& token, long long offset, int limit, std::vector<TgUpdate>& out,
                         ProgressFn progress) {
    // timeout 0: Telegram answers at once, so the worker thread can stop quickly.
    Params params{{"limit", std::to_string(limit)}, {"timeout", "0"}, {"allowed_updates", "[\"message\"]"}};
    if (offset > 0) params.push_back({"offset", std::to_string(offset)});
    std::string body, err = post(token, "getUpdates", params, progress, body);
    return err.empty() ? parseUpdates(body, out) : err;
}

std::string tgSetCommands(const std::string& token, ProgressFn progress) {
    // The Bot API reads the list as JSON text in the "commands" field.
    std::string body;
    return post(token, "setMyCommands", {{"commands",
        "[{\"command\":\"backup\",\"description\":\"Send the marked saves\"},"
        "{\"command\":\"backup_all\",\"description\":\"Send all saves\"},"
        "{\"command\":\"list\",\"description\":\"List the games and save dates\"},"
        "{\"command\":\"status\",\"description\":\"Show the send mode and the last send\"},"
        "{\"command\":\"help\",\"description\":\"Show the commands\"}]"}}, progress, body);
}

// ---------------------------------------------------------------- download (getFile)

// The path of a file on the Telegram server. A Bot API path has only these characters. Anything else is refused,
// because the path goes into a URL.
static std::string filePath(const std::string& body) {
    Json j;
    const Json* result = jsonParse(body, j) ? j.get("result") : nullptr;
    const Json* path = result ? result->get("file_path") : nullptr;
    if (!path || path->type != Json::String || path->str.empty() || path->str.size() > 200) return "";
    bool clean = path->str.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-./") == std::string::npos;
    return clean && path->str.find("..") == std::string::npos && path->str[0] != '/' ? path->str : "";
}

struct Download {
    FILE* out;
    long long left;  // bytes that may still arrive
    bool tooBig = false;
    ProgressFn* progress;
};

static size_t onFile(char* data, size_t size, size_t n, void* arg) {
    auto& d = *static_cast<Download*>(arg);
    size_t len = size * n;
    d.tooBig = (long long)len > d.left;
    if (d.tooBig) return 0;
    d.left -= len;
    return fwrite(data, 1, len, d.out) == len ? len : 0;
}

static int onDownload(void* arg, curl_off_t total, curl_off_t now, curl_off_t, curl_off_t) {
    return (*static_cast<Download*>(arg)->progress)(total > 0 ? double(now) / total : 0) ? 0 : 1;
}

static std::string downloadError(CURLcode rc, const Download& d) {
    switch (rc) {
        case CURLE_OK: return "";
        case CURLE_ABORTED_BY_CALLBACK: return "Cancelled";
        case CURLE_HTTP_RETURNED_ERROR: return "Telegram no longer has the file. Forward the ZIP to the bot again.";
        case CURLE_WRITE_ERROR: return d.tooBig ? "The file is over 20 MB (the Telegram bot limit)." : "Could not write to the SD card.";
        default: return netError(rc);
    }
}

// Reads the url into out. The url holds the token: this function never prints it.
static std::string fetch(const std::string& url, FILE* out, long long maxBytes, ProgressFn& progress) {
    CURL* c = curl_easy_init();
    if (!c) return "Could not start curl";
    Download d{out, maxBytes, false, &progress};
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_USERAGENT, "SaveGram");
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L);
    curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, onFile);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &d);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, onDownload);
    curl_easy_setopt(c, CURLOPT_XFERINFODATA, &d);
    CURLcode rc = curl_easy_perform(c);
    curl_easy_cleanup(c);
    return downloadError(rc, d);
}

std::string tgDownload(const std::string& token, const std::string& fileId, const std::string& destPath,
                       long long maxBytes, ProgressFn progress) {
    std::string body, err = post(token, "getFile", {{"file_id", fileId}}, progress, body);
    if (err == "Send cancelled") return "Cancelled";  // one text for a cancel in getFile and in the download
    if (!err.empty()) return err;
    std::string path = filePath(body);
    if (path.empty()) return "Telegram gave no usable file path";
    FILE* out = fopen(destPath.c_str(), "wb");
    if (!out) return "Could not create " + destPath;
    err = fetch("https://api.telegram.org/file/bot" + token + "/" + path, out, maxBytes, progress);
    if (fclose(out) != 0 && err.empty()) err = "Could not write to the SD card.";
    if (!err.empty()) remove(destPath.c_str());
    return err;
}
