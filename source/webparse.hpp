#pragma once
#include <cstddef>
#include <string>

// Pure helpers for the phone setup server. They use no libnx, so a PC test can run them.

constexpr size_t MAX_REQUEST = 8192;  // the largest request that the server reads: head and body together

struct WebRequest {
    std::string method, path, query, body;
};

enum class Parse { Incomplete, Ok, Bad, TooBig };

// Reads one HTTP request from the bytes received so far.
// Incomplete: read more. Bad: answer 400. TooBig: answer 413. Ok: out is filled.
// A POST needs Content-Length. Chunked bodies are Bad.
Parse parseRequest(const std::string& buf, WebRequest& out);

// Decodes %XX and "+". A bad %XX stays as it is.
std::string urlDecode(const std::string& s);
// Finds the first field with this name in "a=1&b=2" text (a query or a form body) and decodes its value.
bool formValue(const std::string& form, const std::string& name, std::string& out);
// True when the query has k=<key>. The compare time does not depend on where the texts differ.
bool keyMatches(const std::string& query, const std::string& key);

// Escapes text for the inside of a JSON string (without the quotes).
std::string jsonEscape(const std::string& s);
std::string trimSpace(const std::string& s);
// Format checks. The values go to the INI file, so a new line or a "=" must never get in.
bool validToken(const std::string& s);
bool validChat(const std::string& s);
// "123456789:****wxyz": enough to recognise the token, not enough to copy it.
std::string maskToken(const std::string& t);
