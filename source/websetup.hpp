#pragma once
#include <switch.h>

#include <string>
#include <vector>

struct App;

// Phone setup. A small HTTP server lets the user type the bot token and the chat ID on a phone.
// It runs on the UI thread, with non-blocking sockets that poll() reads in each frame. It runs only while the screen is open.
// Every request needs the secret key from the QR code in its query (k=...).
class WebSetup {
public:
    ~WebSetup() { stop(); }
    bool start(bool nifmReady);  // opens the server. Returns false and sets error when it cannot
    void stop();   // closes the server and all clients
    void poll(App& a);

    std::string url, error;  // url: the address in the QR code. error: why start() failed
    std::vector<u8> qr;      // the QR code for url, or empty when it did not fit
    bool detecting = false;  // the phone asked for Detect and the page did not see a result yet
    unsigned foundAtStart = 0;

    std::string key;  // 128 random bits as hex; new for each start()

private:
    struct Client {
        int fd;
        std::string buf;
        u32 deadline;  // SDL ticks: a client that is not done by then is closed
    };
    void acceptClients();
    bool step(App& a, Client& c);  // true when the client is finished

    int fd = -1;
    std::vector<Client> clients;
};

// Phone screen (websetup.cpp)
void openPhone(App& a);
void phoneInput(App& a, u64 down);
void drawPhone(App& a);
