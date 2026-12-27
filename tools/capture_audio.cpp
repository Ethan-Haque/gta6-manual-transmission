// Records the sound of one program, and nothing else that plays, to a WAV file (16 bit stereo, 48 kHz).
//   capture_audio <process id> <file.wav> <seconds>
// A line with q ends it early. Prints the time of the first sample in seconds since 1970, to line it up with a film.
#include <Windows.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

constexpr DWORD kRate = 48000, kFrame = 4;
std::atomic<bool> g_stop{false};

class Activated : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                      Microsoft::WRL::FtmBase, IActivateAudioInterfaceCompletionHandler> {
public:
    HANDLE done{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    STDMETHODIMP ActivateCompleted(IActivateAudioInterfaceAsyncOperation*) override {
        SetEvent(done);
        return S_OK;
    }
};

int fail(const char* what, HRESULT hr) {
    std::fprintf(stderr, "%s failed (0x%08lX).\n", what, static_cast<unsigned long>(hr));
    return 1;
}

double unix_time() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); }

double counter_seconds() {
    LARGE_INTEGER now{}, frequency{};
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    return static_cast<double>(now.QuadPart) / static_cast<double>(frequency.QuadPart);
}

bool write_wav(const wchar_t* path, const std::vector<std::uint8_t>& sound) {
    std::FILE* file = nullptr;
    if (_wfopen_s(&file, path, L"wb") != 0 || !file) return false;
    const auto u32 = [file](std::uint32_t v) { std::fwrite(&v, 4, 1, file); };
    const auto u16 = [file](std::uint16_t v) { std::fwrite(&v, 2, 1, file); };
    const auto bytes = static_cast<std::uint32_t>(sound.size());
    std::fwrite("RIFF", 1, 4, file); u32(36 + bytes);
    std::fwrite("WAVEfmt ", 1, 8, file); u32(16); u16(1); u16(2); u32(kRate); u32(kRate * kFrame); u16(kFrame); u16(16);
    std::fwrite("data", 1, 4, file); u32(bytes);
    const bool ok = std::fwrite(sound.data(), 1, sound.size(), file) == sound.size();
    return std::fclose(file) == 0 && ok;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    const DWORD pid = argc == 4 ? std::wcstoul(argv[1], nullptr, 10) : 0;
    const double seconds = argc == 4 ? std::wcstod(argv[3], nullptr) : 0.0;
    if (!pid || !(seconds > 0.0 && seconds <= 900.0)) {
        std::fprintf(stderr, "usage: capture_audio <process id> <file.wav> <seconds, up to 900>\n");
        return 2;
    }
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr)) return fail("CoInitializeEx", hr);

    AUDIOCLIENT_ACTIVATION_PARAMS parameters{};
    parameters.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    parameters.ProcessLoopbackParams.TargetProcessId = pid;
    parameters.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
    PROPVARIANT variant{};
    variant.vt = VT_BLOB;
    variant.blob.cbSize = sizeof(parameters);
    variant.blob.pBlobData = reinterpret_cast<BYTE*>(&parameters);

    const auto handler = Microsoft::WRL::Make<Activated>();
    ComPtr<IActivateAudioInterfaceAsyncOperation> operation;
    hr = ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient), &variant, handler.Get(), &operation);
    if (FAILED(hr)) return fail("ActivateAudioInterfaceAsync", hr);
    if (WaitForSingleObject(handler->done, 5000) != WAIT_OBJECT_0) return fail("Activation", E_FAIL);
    HRESULT activated = E_FAIL;
    ComPtr<IUnknown> unknown;
    hr = operation->GetActivateResult(&activated, &unknown);
    if (FAILED(hr) || FAILED(activated)) return fail("Activation", FAILED(hr) ? hr : activated);
    ComPtr<IAudioClient> client;
    if (FAILED(hr = unknown.As(&client))) return fail("IAudioClient", hr);

    WAVEFORMATEX format{WAVE_FORMAT_PCM, 2, kRate, kRate * kFrame, kFrame, 16, 0};
    hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM, 2000000, 0, &format, nullptr);
    if (FAILED(hr)) return fail("Initialize", hr);
    const HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    client->SetEventHandle(ready);
    ComPtr<IAudioCaptureClient> capture;
    if (FAILED(hr = client->GetService(IID_PPV_ARGS(&capture)))) return fail("GetService", hr);

    // Placed by the time each packet was made, so that a gap stays a gap and the sound does not drift from the picture.
    const double offset = unix_time() - counter_seconds();
    const auto wanted = static_cast<std::size_t>(seconds * kRate) * kFrame;
    std::vector<std::uint8_t> sound(wanted, 0);
    if (FAILED(hr = client->Start())) return fail("Start", hr);
    const double began = counter_seconds();
    std::printf("%.6f\n", began + offset);
    std::fflush(stdout);
    std::thread([] {
        for (int c; (c = std::getchar()) != EOF;)
            if (c == 'q') { g_stop = true; return; }
    }).detach();
    std::size_t end = 0;
    while (!g_stop && counter_seconds() - began < seconds + 0.2) {
        WaitForSingleObject(ready, 100);
        UINT32 waiting = 0;
        while (SUCCEEDED(capture->GetNextPacketSize(&waiting)) && waiting) {
            BYTE* data{};
            UINT32 frames{};
            DWORD flags{};
            UINT64 at{};
            if (FAILED(capture->GetBuffer(&data, &frames, &flags, nullptr, &at))) break;
            const double when = static_cast<double>(at) / 1e7 - began; // the counter in 100 ns
            const auto place = when > 0.0 ? static_cast<std::size_t>(when * kRate) * kFrame : 0;
            // Next to the last packet unless it is really elsewhere: the times are a little uneven.
            if (place > end + kRate / 20 * kFrame) end = place;
            const std::size_t bytes = static_cast<std::size_t>(frames) * kFrame;
            if (when >= -0.02 && !(flags & AUDCLNT_BUFFERFLAGS_SILENT) && end + bytes <= sound.size())
                std::memcpy(sound.data() + end, data, bytes);
            if (when >= -0.02) end += bytes;
            capture->ReleaseBuffer(frames);
        }
    }
    client->Stop();
    const auto recorded = static_cast<std::size_t>((counter_seconds() - began) * kRate) * kFrame;
    if (recorded < sound.size()) sound.resize(recorded);
    if (!write_wav(argv[2], sound)) {
        std::fprintf(stderr, "Could not write the file.\n");
        return 1;
    }
    std::fflush(nullptr);
    std::_Exit(0); // the thread may still wait for a line
}
