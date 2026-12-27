#include "core/web.hpp"

#include <Windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <winhttp.h>

#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

namespace web {
namespace {

constexpr int kTimeoutMs = 5000; // for each step
constexpr std::size_t kMostBody = 1 << 20;

std::mutex g_mutex;
std::vector<std::thread> g_threads;       // each does one thing; there are never many
std::vector<HINTERNET> g_open_handles;    // closing one ends the call that waits on it
std::atomic<bool> g_stopping{};

template <class Work>
void run(Work work) {
    std::lock_guard lock(g_mutex);
    if (!g_stopping) g_threads.emplace_back(std::move(work));
}

// A handle of WinHTTP that stop() can close under the thread that uses it.
class Handle {
public:
    explicit Handle(HINTERNET handle) : handle_(handle) {
        std::lock_guard lock(g_mutex);
        if (handle_ && g_stopping) { WinHttpCloseHandle(handle_); handle_ = nullptr; }
        if (handle_) g_open_handles.push_back(handle_);
    }
    ~Handle() {
        std::lock_guard lock(g_mutex);
        if (handle_ && std::erase(g_open_handles, handle_)) WinHttpCloseHandle(handle_);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    explicit operator bool() const { return handle_ != nullptr; }
    [[nodiscard]] HINTERNET get() const { return handle_; }

private:
    HINTERNET handle_;
};

std::wstring wide(const std::string& text) {
    std::wstring out(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), static_cast<int>(out.size()));
    return out;
}

Answer failed(const char* step) {
    Answer answer;
    answer.error = std::string(step) + ", error " + std::to_string(GetLastError());
    return answer;
}

Answer get(const std::wstring& url) {
    URL_COMPONENTS parts{sizeof(parts)};
    wchar_t host[256]{}, path[2048]{};
    parts.lpszHostName = host;
    parts.dwHostNameLength = static_cast<DWORD>(std::size(host));
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = static_cast<DWORD>(std::size(path));
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS) return failed("address");
    const Handle session(WinHttpOpen(L"gta6-manual-transmission/" MT_VERSION, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) return failed("open");
    WinHttpSetTimeouts(session.get(), kTimeoutMs, kTimeoutMs, kTimeoutMs, kTimeoutMs);
    const Handle connection(WinHttpConnect(session.get(), host, parts.nPort, 0));
    if (!connection) return failed("connect");
    const Handle request(WinHttpOpenRequest(connection.get(), L"GET", path, nullptr, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
    if (!request) return failed("request");
    if (!WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) return failed("send");
    if (!WinHttpReceiveResponse(request.get(), nullptr)) return failed("answer");
    DWORD status{}, size = sizeof(status);
    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
            &status, &size, WINHTTP_NO_HEADER_INDEX)) return failed("status");
    Answer answer;
    char block[4096];
    for (DWORD got = 0; answer.body.size() < kMostBody; answer.body.append(block, got)) {
        if (!WinHttpReadData(request.get(), block, sizeof(block), &got)) return failed("read");
        if (!got) break;
    }
    answer.status = static_cast<int>(status);
    return answer;
}

} // namespace

void fetch(const std::string& url, std::function<void(const Answer&)> done) {
    run([url = wide(url), done = std::move(done)] {
        const auto answer = get(url);
        if (!g_stopping) done(answer);
    });
}

void open(const std::string& target, std::function<void(bool)> done) {
    run([target = wide(target), done = std::move(done)] {
        const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
        const auto result = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
        if (com) CoUninitialize();
        if (!g_stopping) done(result > 32); // as documented
    });
}

void stop() {
    std::vector<std::thread> threads;
    {
        std::lock_guard lock(g_mutex);
        g_stopping = true;
        // The newest first: a request before its connection.
        for (auto handle = g_open_handles.rbegin(); handle != g_open_handles.rend(); ++handle) WinHttpCloseHandle(*handle);
        g_open_handles.clear();
        threads.swap(g_threads);
    }
    for (auto& thread : threads) thread.join();
}

} // namespace web
