#include "core/web.hpp"

#include "platform/pengvin/host.hpp"

#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <memory>
#include <thread>

// The game has no network here. PengVIn makes the requests, and starts programs that have it, for a mod whose mod.toml
// says network = true.
namespace web {
namespace {

using Done = std::function<void(const Answer&)>;

pengvin_utf8_t view(const std::string& text) { return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()}; }

void answered(std::uintptr_t user, std::int64_t, const pengvin_http_answer_t* got) {
    const std::unique_ptr<Done> done(reinterpret_cast<Done*>(user));
    Answer answer;
    if (got->error) {
        answer.error = std::strerror(-got->error);
    } else {
        answer.status = static_cast<int>(got->status);
        answer.body.assign(reinterpret_cast<const char*>(got->body), got->body ? static_cast<std::size_t>(got->len) : 0);
    }
    (*done)(answer);
}

// What the browser writes goes nowhere: a pipe that nobody reads would stop or end it. So all that comes back is the
// line that tells of a missing xdg-open.
bool show(const std::string& target) {
    const auto& programs = pengvin::host().programs;
    if (!programs.run) return false;
    const char* const argv[]{"sh", "-c", "command -v xdg-open >/dev/null 2>&1 || { echo missing; exit 1; }; exec xdg-open \"$1\" >/dev/null 2>&1",
        "sh", target.c_str()};
    pengvin_program_run_t run{};
    run.size = sizeof(run);
    run.argc = static_cast<std::uint32_t>(std::size(argv));
    run.argv = argv;
    run.input = -1;
    run.flags = PENGVIN_PROGRAM_NETWORK;
    pengvin_program_started_t started{};
    started.size = sizeof(started);
    if (const int error = programs.run(programs.ctx, &run, &started)) {
        pengvin::say(PENGVIN_LOG_WARN, std::string("Could not start xdg-open: ") + std::strerror(error));
        return false;
    }
    char text[16];
    ssize_t got;
    do got = read(started.output, text, sizeof(text)); while (got < 0 && errno == EINTR);
    close(started.output);
    close(started.errors);
    return got == 0;
}

} // namespace

void fetch(const std::string& url, std::function<void(const Answer&)> done) {
    static const std::string headers = "User-Agent: gta6-manual-transmission/" MT_VERSION "\r\n";
    const auto& http = pengvin::host().http;
    auto kept = std::make_unique<Done>(std::move(done));
    pengvin_http_get_t get{};
    get.size = sizeof(get);
    get.timeout_ms = 15000;
    get.connect_timeout_ms = 5000;
    get.url = view(url);
    get.headers = view(headers);
    get.body_cap = 1 << 20;
    get.done = &answered;
    get.user = reinterpret_cast<std::uintptr_t>(kept.get());
    auto* const waiting = kept.release(); // the answer may be there before the call returns
    const std::int64_t handle = http.get ? http.get(http.ctx, &get) : -ENOSYS;
    if (handle > 0) return;
    kept.reset(waiting);
    Answer answer;
    answer.error = std::strerror(static_cast<int>(-handle));
    (*kept)(answer);
}

// PengVIn keeps the library until the game ends, so the thread needs no end of its own.
void open(const std::string& target, std::function<void(bool)> done) {
    std::thread([target, done = std::move(done)] { done(show(target)); }).detach();
}

void stop() {} // PengVIn cancels the requests itself

} // namespace web
