#pragma once

#include <functional>
#include <string>

// The internet and the desktop, for the update check and the links in the menu. Nothing here makes the caller wait: `done`
// comes later, on another thread. The implementation is in src/platform/<system>/web.cpp.
namespace web {

struct Answer {
    int status{};      // of HTTP, 0 when there was no answer
    std::string body;
    std::string error; // why there was none, for the log
};

void fetch(const std::string& url, std::function<void(const Answer&)> done); // https only
// Shows a web page in the player's browser, or a folder.
void open(const std::string& target, std::function<void(bool)> done);
void stop(); // before unloading: gives up what still runs and waits for it

} // namespace web
