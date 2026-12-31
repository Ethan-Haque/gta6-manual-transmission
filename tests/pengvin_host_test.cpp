// A make-believe PengVIn with a make-believe game: loads the real libgta6_mt.so and checks what it does.
//   pengvin_host_test <library> <case>
#include "config.hpp"
#include "core/pattern.hpp"
#include "game/patterns.hpp"

#include <pengvin_mod.h>

#include <dlfcn.h>
#include <setjmp.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/uio.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#define GAMECALL __attribute__((ms_abi))

namespace {

namespace fs = std::filesystem;

int g_failures = 0;
#define CHECK(cond) \
    do { if (!(cond)) { ++g_failures; std::printf("  FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

const GameAddresses kGame;
fs::path g_data;
std::string g_data_text, g_mod_text, g_host_log;

// ---------- the game ----------

constexpr std::uint32_t kText = 0x1000, kTextSize = 0x8000;
std::uint8_t* g_image{};
std::map<std::string, std::uintptr_t> g_code; // what the patterns stand for

alignas(16) std::uint8_t g_vehicle[0x2000]{};
alignas(16) std::uint8_t g_component[0x400]{}; // the drivetrain
std::uintptr_t g_vtable[2]{};
std::vector<std::uint16_t> g_index_table;
std::uint64_t g_data_table[64]{};
float g_ratios[7]{-3.5f, 3.6f, 2.2f, 1.6f, 1.2f, 1.0f, 0.8f};

template<typename T> T& at(void* base, std::size_t offset) { return *reinterpret_cast<T*>(static_cast<std::uint8_t*>(base) + offset); }
std::uintptr_t gearbox() { return reinterpret_cast<std::uintptr_t>(g_component) + 0x10; }

std::uint8_t* place(std::uint32_t offset, const char* pattern) {
    std::stringstream in(pattern);
    std::string byte;
    auto* const start = g_image + kText + offset;
    for (auto* p = start; in >> byte; ++p) *p = byte == "??" ? 0 : static_cast<std::uint8_t>(std::stoi(byte, nullptr, 16));
    return start;
}
void aim(std::uint8_t* instruction, const std::uint8_t* target) { // call or jmp rel32
    const auto relative = static_cast<std::int32_t>(target - (instruction + 5));
    std::memcpy(instruction + 1, &relative, 4);
}

void build_game() {
    g_image = static_cast<std::uint8_t*>(mmap(nullptr, kGame.image_size, PROT_READ | PROT_WRITE | PROT_EXEC,
        MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
    if (g_image == MAP_FAILED) { std::perror("mmap"); std::exit(2); }
    at<std::uint16_t>(g_image, 0) = 0x5A4D;
    at<std::uint32_t>(g_image, 0x3C) = 0x80;
    auto* const pe = g_image + 0x80;
    at<std::uint32_t>(pe, 0) = 0x4550;
    at<std::uint16_t>(pe, 6) = 1;
    at<std::uint32_t>(pe, 8) = kGame.image_timestamp;
    at<std::uint16_t>(pe, 0x14) = 0xF0;
    at<std::uint32_t>(pe, 0x18 + 0x38) = kGame.image_size;
    auto* const section = pe + 0x18 + 0xF0;
    std::memcpy(section, ".text\0\0", 8);
    at<std::uint32_t>(section, 0x08) = kTextSize;
    at<std::uint32_t>(section, 0x0C) = kText;
    std::memset(g_image + kText, 0xCC, kTextSize);

    using namespace patterns;
    const auto code = [](const char* name, std::uint8_t* p) { g_code[name] = reinterpret_cast<std::uintptr_t>(p); };
    code("clutch", place(0x0400, kUpdateClutchPattern));
    auto* const wrapper = place(0x0800, kUpdateGearPattern);
    auto* const logic = place(0x0A00, "41 57 41 56");
    wrapper[0x55] = 0xE9;
    aim(wrapper + 0x55, logic);
    code("gear", logic);
    code("step", place(0x0C00, kStepVehiclePattern));
    code("brake", place(0x1000, kUpdateBrakesPattern));
    code("engine", place(0x1400, kStepEnginePattern));
    code("match", place(0x1800, kMatchSpeedPattern));
    code("steer", place(0x3000, kSteerWheelsPattern));
    auto* const sound = place(0x1C00, kSoundStatePattern);
    code("sound", sound);
    aim(sound + 0x1A, g_image + kText + 0x2800);

    // The resolver really runs: it calls for the object, then asks it whether it is a vehicle.
    auto* const resolver = place(0x2000, kVehicleResolverPattern);
    auto* const object = place(0x2400, "48 B8 00 00 00 00 00 00 00 00 C3"); // mov rax, imm64; ret
    at<std::uintptr_t>(object, 2) = reinterpret_cast<std::uintptr_t>(g_vehicle);
    aim(resolver + 5, object);
    g_vtable[1] = reinterpret_cast<std::uintptr_t>(place(0x2600, "B0 01 C3")); // mov al, 1; ret
    at<std::uintptr_t>(g_vehicle, 0) = reinterpret_cast<std::uintptr_t>(g_vtable);

    constexpr std::uint32_t kTypes = 20, kEntity = 5;
    at<std::uint32_t>(g_vehicle, kGame.entity_handle_offset) = 0x40000 | kEntity;
    g_index_table.assign(kTypes * (kEntity + 1), 0xFFFF);
    g_index_table[16 + kTypes * kEntity] = 0;
    g_data_table[16 * 2] = reinterpret_cast<std::uintptr_t>(g_component);
    g_data_table[16 * 2 + 1] = sizeof(g_component);
    at<std::uint32_t>(g_image, kGame.component_count_rva) = kTypes;
    at<std::uintptr_t>(g_image, kGame.component_index_table_rva) = reinterpret_cast<std::uintptr_t>(g_index_table.data());
    at<std::uintptr_t>(g_image, kGame.component_data_table_rva) = reinterpret_cast<std::uintptr_t>(g_data_table);

    auto* const box = g_component + 0x10;
    at<std::uintptr_t>(box, 0x28) = reinterpret_cast<std::uintptr_t>(g_ratios);
    at<float>(box, 0x78) = 3.4f;
    at<float>(box, 0x68) = 400.0f;
    at<int>(box, 0xC4) = at<int>(box, 0xCC) = 1;
    at<int>(box, 0xD4) = 7;
    at<int>(box, 0xE4) = 0;
}

// The game's own functions, as reached through the trampolines. They note what they get.
std::vector<double> g_got;
std::string g_called;
template<typename... A> void note(const char* name, A... values) { g_called = name; g_got = {static_cast<double>(values)...}; }

GAMECALL void clutch(std::uintptr_t box, float t, float b, std::uint32_t h, float idle, float max, float engine, float wheel, float dt) {
    note("clutch", box, t, b, h, idle, max, engine, wheel, dt);
}
GAMECALL void gear(std::uintptr_t box, float t, float idle, float max, float engine, std::uint32_t flag, float a, float b,
                   float c, float d, float e, float f, float dt, float g) {
    note("gear", box, t, idle, max, engine, flag, a, b, c, d, e, f, dt, g);
}
GAMECALL bool step(std::uintptr_t mover, std::uintptr_t vehicle, std::uintptr_t input, float speed2, float dt) {
    note("step", mover, vehicle, input, speed2, dt);
    return true;
}
GAMECALL void brake(std::uintptr_t s, float t, float b, float a, float c, float d, float h, float e, float f, std::int32_t special,
                    std::uint32_t g, float dt) {
    note("brake", s, t, b, a, c, d, h, e, f, special, g, dt);
}
GAMECALL void steer(std::uintptr_t s, float angle, float rear, float assist, std::int32_t mode, std::uintptr_t velocities) {
    note("steer", s, angle, rear, assist, mode, velocities);
}
GAMECALL void engine(std::uintptr_t s, float t, float b, float h, float dt) { note("engine", s, t, b, h, dt); }
GAMECALL float match(std::uintptr_t box, float wheel) { note("match", box, wheel); return 123.5f; }
GAMECALL void sound(std::uintptr_t s, std::uintptr_t state) { note("sound", s, state); }

std::map<std::uintptr_t, std::uintptr_t> g_detours;
template<typename F> F detour(const char* name, F) { return reinterpret_cast<F>(g_detours[g_code[name]]); }
#define HOOKED(name) detour(#name, &name)

// ---------- the host ----------

bool g_keys[256]{};
bool g_in_car = true, g_crash = false, g_passenger = false, g_needs_keys = false, g_engine_on = false, g_exiting = false;
std::map<std::uint64_t, int> g_native_calls;
float g_script_scale = 1.0f; // 0.1 with the radio or weapon wheel open

void host_log(std::uintptr_t, pengvin_log_level_t, pengvin_utf8_t m) {
    g_host_log += std::string(reinterpret_cast<const char*>(m.data), m.len) + "\n";
}
bool copy(std::uintptr_t to, std::uintptr_t from, std::size_t size, std::uintptr_t remote) {
    iovec local{reinterpret_cast<void*>(remote == from ? to : from), size}, other{reinterpret_cast<void*>(remote), size};
    const auto n = remote == from ? process_vm_readv(getpid(), &local, 1, &other, 1, 0) : process_vm_writev(getpid(), &local, 1, &other, 1, 0);
    return n == static_cast<ssize_t>(size);
}
bool mem_read(std::uintptr_t a, std::uint8_t* out, std::size_t n) { return copy(reinterpret_cast<std::uintptr_t>(out), a, n, a); }
bool mem_write(std::uintptr_t a, const std::uint8_t* in, std::size_t n) { return copy(a, reinterpret_cast<std::uintptr_t>(in), n, a); }
bool mem_readable(std::uintptr_t a, std::size_t n) { std::vector<std::uint8_t> b(n); return mem_read(a, b.data(), n); }

thread_local sigjmp_buf* g_guard{};
void on_fault(int sig) {
    if (!g_guard) { signal(sig, SIG_DFL); raise(sig); return; }
    siglongjmp(*g_guard, sig);
}
bool run_guarded(std::uintptr_t, pengvin_guarded_fn fn, std::uintptr_t arg, std::uint32_t* sig, std::uintptr_t*) {
    sigjmp_buf buffer;
    auto* const outer = g_guard;
    const int caught = sigsetjmp(buffer, 1);
    if (!caught) { g_guard = &buffer; fn(arg); }
    g_guard = outer;
    if (caught && sig) *sig = static_cast<std::uint32_t>(caught);
    return !caught;
}

bool install_detour(std::uintptr_t, std::uintptr_t target, const std::uint8_t*, std::size_t, std::uintptr_t hook, std::uintptr_t* original) {
    const std::map<std::string, std::uintptr_t> originals{
        {"clutch", reinterpret_cast<std::uintptr_t>(&clutch)}, {"gear", reinterpret_cast<std::uintptr_t>(&gear)},
        {"step", reinterpret_cast<std::uintptr_t>(&step)}, {"brake", reinterpret_cast<std::uintptr_t>(&brake)},
        {"engine", reinterpret_cast<std::uintptr_t>(&engine)}, {"match", reinterpret_cast<std::uintptr_t>(&match)},
        {"sound", reinterpret_cast<std::uintptr_t>(&sound)}, {"steer", reinterpret_cast<std::uintptr_t>(&steer)}};
    for (const auto& [name, address] : g_code) {
        if (address != target) continue;
        *original = originals.at(name);
        g_detours[target] = hook;
        return true;
    }
    return false;
}

bool patch_live(std::uintptr_t, std::uintptr_t address, const std::uint8_t* expected, const std::uint8_t* bytes, std::size_t size) {
    if (std::memcmp(reinterpret_cast<const void*>(address), expected, size) != 0) return false;
    std::memcpy(reinterpret_cast<void*>(address), bytes, size);
    return true;
}

const NativeHashes kNatives;
bool invoke(std::uint64_t hash, const std::uint64_t* args, std::size_t count, std::uint64_t* results, std::size_t cap) {
    ++g_native_calls[hash];
    std::uint64_t out[16]{};
    if (hash == kNatives.player_ped) out[0] = out[1] = 1;
    else if (hash == kNatives.entity_exists) out[0] = count == 2 && args[0] == args[1] && args[0] != 0;
    else if (hash == kNatives.vehicle_ped_is_in) out[0] = out[1] = g_in_car ? 2 : 0;
    else if (hash == kNatives.ped_in_vehicle_seat) out[0] = out[1] = static_cast<std::int32_t>(args[2]) != -1 ? 0 : g_passenger ? 3 : 1;
    else if (hash == kNatives.seat_ped_is_using) out[0] = g_passenger ? 1 : static_cast<std::uint32_t>(-1);
    else if (hash == kNatives.needs_keys) out[0] = g_needs_keys;
    else if (hash == kNatives.engine_running) out[0] = g_engine_on;
    else if (hash == 0x9FEA8FB799F9C643) out[0] = g_exiting; // IS_PED_EXITING_TRANSPORT
    else if (hash == kNatives.script_time_scale) std::memcpy(out, &g_script_scale, sizeof(g_script_scale));
    else if (hash == kNatives.entity_speed && g_crash) *reinterpret_cast<volatile int*>(8) = 1;
    std::memcpy(results, out, cap * 8);
    return true;
}
bool exists(std::uint64_t) { return true; }
std::size_t native_count(std::uintptr_t) { return 6800; }
bool key_state(std::uint8_t vk) { return g_keys[vk]; }
bool focused() { return true; }

// ---------- the overlay ----------

int g_clips{}, g_meshes{};
std::size_t g_triangles{};
std::uint32_t g_canvas{};
bool g_bad_mesh{};
void push_clip(std::uintptr_t, float, float, float w, float h) { ++g_clips; if (w <= 0 || h <= 0) g_bad_mesh = true; }
void pop_clip(std::uintptr_t) { --g_clips; }
std::uint32_t canvas_create(std::uintptr_t, std::uint32_t w, std::uint32_t h) { return w && h ? ++g_canvas : 0; }
std::int32_t canvas_update(std::uintptr_t, std::uint32_t id, const std::uint8_t* rgba, std::size_t len, std::uint32_t stride) {
    std::size_t lit = 0;
    for (std::size_t i = 3; i < len; i += 4) lit += rgba[i] != 0;
    return id == g_canvas && len % stride == 0 && lit > 1000 ? 0 : -1;
}
void canvas_destroy(std::uintptr_t, std::uint32_t) {}
void draw_mesh(std::uintptr_t, std::uint32_t canvas, const pengvin_mesh_vertex_t* v, std::size_t vertices, const std::uint32_t* index, std::size_t indices) {
    ++g_meshes;
    g_triangles += indices / 3;
    if (canvas != g_canvas || g_clips != 1 || indices % 3) g_bad_mesh = true;
    for (std::size_t i = 0; i < indices; ++i) {
        if (index[i] >= vertices) { g_bad_mesh = true; return; }
        const auto& p = v[index[i]];
        if (!std::isfinite(p.x) || p.u < 0 || p.u > 1 || p.v < 0 || p.v > 1 || p.a < 0 || p.a > 1) g_bad_mesh = true;
    }
}

std::uint32_t g_extras = 0, g_taken = 0; // held on the first pad besides its buttons; what the mod took of it
std::uint32_t pad_extras(std::uintptr_t, std::uint32_t slot) { return slot == 0 ? g_extras : 0; }
struct Shake { std::uint32_t slot, low, high, ms; };
std::vector<Shake> g_shakes;
bool rumble_motors(std::uintptr_t, std::uint32_t slot, std::uint16_t low, std::uint16_t high, std::uint32_t ms) {
    g_shakes.push_back({slot, low, high, ms});
    return true;
}
std::vector<std::pair<int, bool>> g_injected;
bool inject_key(std::uintptr_t, std::uint8_t vk, bool down) { g_injected.emplace_back(vk, down); return true; }

// ---------- the internet and the desktop ----------

std::string g_url, g_headers, g_reply;
int g_gets = 0, g_http_error = 0;
std::uint32_t g_status = 200;
std::int64_t http_get(std::uintptr_t, const pengvin_http_get_t* request) {
    ++g_gets;
    g_url.assign(reinterpret_cast<const char*>(request->url.data), request->url.len);
    g_headers.assign(reinterpret_cast<const char*>(request->headers.data), request->headers.len);
    std::thread([done = request->done, user = request->user] {
        pengvin_http_answer_t answer{};
        answer.error = g_http_error;
        answer.status = g_http_error ? 0 : g_status;
        answer.body = reinterpret_cast<const std::uint8_t*>(g_reply.data());
        answer.len = g_reply.size();
        done(user, 1, &answer);
    }).detach();
    return 1;
}

std::vector<std::string> g_program;
std::uint32_t g_program_flags = 0;
bool g_no_opener = false;
std::int32_t run_program(std::uintptr_t, const pengvin_program_run_t* run, pengvin_program_started_t* started) {
    g_program.assign(run->argv, run->argv + run->argc);
    g_program_flags = run->flags;
    int output[2], errors[2];
    if (pipe(output) || pipe(errors)) return EMFILE;
    if (g_no_opener && write(output[1], "missing\n", 8) != 8) return EIO;
    close(output[1]);
    close(errors[1]);
    started->output = output[0];
    started->errors = errors[0];
    return 0;
}

pengvin_host_api_t g_host{};
pengvin_mod_callbacks_t g_callbacks{};

pengvin_utf8_t view(const std::string& s) { return {reinterpret_cast<const std::uint8_t*>(s.data()), s.size()}; }

void build_host() {
    g_host.abi_version = PENGVIN_MOD_ABI_VERSION;
    g_host.size = sizeof(g_host);
    g_host.title_base = reinterpret_cast<std::uintptr_t>(g_image);
    g_host.title_image_size = kGame.image_size;
    g_host.title_timestamp = kGame.image_timestamp;
    g_host.data_dir = view(g_data_text);
    g_host.mod_dir = view(g_mod_text);
    g_host.log = &host_log;
    g_host.natives.exists = &exists;
    g_host.natives.invoke = &invoke;
    g_host.natives_ext.count = &native_count;
    g_host.memory.read = &mem_read;
    g_host.memory.write = &mem_write;
    g_host.memory.is_readable = &mem_readable;
    g_host.memory_ext.run_guarded = &run_guarded;
    g_host.memory_ext.patch_live = &patch_live;
    g_host.hooks.install_detour = &install_detour;
    g_host.input.is_key_down = &key_state;
    g_host.input.window_focused = &focused;
    g_host.input_ext.inject_key = &inject_key;
    g_host.input_more.pad_extras = &pad_extras;
    g_host.input_more.rumble = &rumble_motors;
    g_host.http.get = &http_get;
    g_host.programs.run = &run_program;
    g_callbacks.size = sizeof(g_callbacks);
}

bool start(const char* library) {
    void* const handle = dlopen(library, RTLD_NOW | RTLD_LOCAL);
    if (!handle) { std::printf("%s\n", dlerror()); std::exit(2); }
    const auto entry = reinterpret_cast<pengvin_mod_entry_fn>(dlsym(handle, PENGVIN_MOD_ENTRY_SYMBOL));
    if (!entry) { std::printf("no entry\n"); std::exit(2); }
    return entry(&g_host, &g_callbacks);
}

void settings(int stage, const char* more = "") {
    std::ofstream(g_data / "mt.ini") << "[general]\nenabled = true\nmenu_hint_shown = true\n[pengvin]\nstage = " << stage << "\n" << more;
}

std::string mod_log() {
    std::ifstream in(g_data / "mt.log");
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

float g_revs = 110.0f; // of an engine that idles at 100 and reaches 700

// One frame: the pads are read, the physics step the car, the scripts run.
pengvin_pad_t frame(pengvin_pad_t pad = {}, bool connected = true) {
    for (std::uint32_t slot = 0; slot < 4; ++slot) {
        pengvin_pad_t none{};
        const auto taken = g_callbacks.on_gamepad(0, slot, slot == 0 && connected, slot == 0 ? &pad : &none);
        if (slot == 0) g_taken = taken;
    }
    if (g_detours.count(g_code["clutch"])) HOOKED(clutch)(gearbox(), 0.0f, 0.0f, 0u, 100.0f, 700.0f, g_revs, 0.0f, 0.007f);
    g_callbacks.tick(0, 0, 0.007, true);
    std::this_thread::sleep_for(std::chrono::milliseconds(7));
    return pad;
}

void frames(int count, pengvin_pad_t pad = {}, bool connected = true) { for (int i = 0; i < count; ++i) frame(pad, connected); }

// What the physics are told when the game has made these pedals.
struct Pedals { float throttle, brake; };
Pedals physics(float throttle, float brake) {
    alignas(16) std::uint8_t mover[64]{}, input[128]{};
    at<std::uintptr_t>(mover, 8) = reinterpret_cast<std::uintptr_t>(g_vehicle) | 3;
    at<float>(input, 0x10) = throttle;
    at<float>(input, 0x14) = brake;
    HOOKED(step)(reinterpret_cast<std::uintptr_t>(mover), 1, reinterpret_cast<std::uintptr_t>(input), 0.0f, 0.007f);
    return {at<float>(input, 0x10), at<float>(input, 0x14)};
}

// What the wheels are told when the game steers like this: steering, rear steering, assist, mode.
std::vector<double> wheels(float angle, float rear, float assist, int mode) {
    alignas(16) std::uint8_t simulation[0x100]{};
    at<std::uintptr_t>(simulation, 8) = reinterpret_cast<std::uintptr_t>(g_vehicle) | 3;
    HOOKED(steer)(reinterpret_cast<std::uintptr_t>(simulation), angle, rear, assist, mode, 77);
    CHECK(g_called == "steer" && g_got.size() == 6 && g_got[5] == 77);
    return {g_got.begin() + 1, g_got.begin() + 5};
}

// Whether the gear is the mod's: then the game's own shift logic is left out.
int held_gear() {
    g_called.clear();
    HOOKED(gear)(gearbox(), 0.5f, 100, 700, 300, 0u, 0, 0, 0, 0, 0, 0, 0.007f, 0);
    return g_called.empty() ? at<int>(g_component + 0x10, 0xC4) : -99;
}

// ---------- the cases ----------

void refused(const char* library, const char* why) {
    CHECK(!start(library));
    CHECK(g_host_log.find(why) != std::string::npos);
    CHECK(g_detours.empty());
    CHECK(!g_callbacks.tick);
    if (g_failures) std::printf("host log: %s\n", g_host_log.c_str());
}

void arguments(const char* library) {
    settings(3);
    CHECK(start(library));
    CHECK(g_detours.size() == 8);
    const auto got = [](const char* name, std::vector<double> want) {
        if (g_called == name && g_got == want) return true;
        std::printf("  %s called, got:", g_called.c_str());
        for (const double v : g_got) std::printf(" %g", v);
        std::printf("\n");
        return false;
    };
    HOOKED(clutch)(0, 1, 2, 3u, 4, 5, 6, 7, 8);
    CHECK(got("clutch", {0, 1, 2, 3, 4, 5, 6, 7, 8}));
    HOOKED(gear)(1000, 1, 2, 3, 4, 5u, 6, 7, 8, 9, 10, 11, 12, 13);
    CHECK(got("gear", {1000, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13}));
    CHECK(HOOKED(step)(1, 2, 3, 4, 5));
    CHECK(got("step", {1, 2, 3, 4, 5}));
    HOOKED(brake)(0, 1, 2, 3, 4, 5, 6, 7, 8, -9, 10u, 11);
    CHECK(got("brake", {0, 1, 2, 3, 4, 5, 6, 7, 8, -9, 10, 11}));
    HOOKED(steer)(0, 1, 2, 3, -4, 5);
    CHECK(got("steer", {0, 1, 2, 3, -4, 5}));
    HOOKED(engine)(0, 1, 2, 3, 4);
    CHECK(got("engine", {0, 1, 2, 3, 4}));
    CHECK(HOOKED(match)(1, 2) == 123.5f);
    CHECK(got("match", {1, 2}));
    HOOKED(sound)(1, 2);
    CHECK(got("sound", {1, 2}));
}

void look(const char* library) {
    settings(1);
    CHECK(start(library));
    CHECK(g_detours.empty());
    std::vector<std::uint8_t> before(g_component, g_component + sizeof(g_component));
    g_callbacks.tick(0, 0, 0.007, false); // no player yet
    CHECK(g_native_calls.empty());
    pengvin_pad_t pad{};
    pad.buttons = PENGVIN_PAD_B;
    pad.right_trigger = 0.5f;
    const auto after = frame(pad);
    CHECK(after.buttons == PENGVIN_PAD_B && after.right_trigger == 0.5f);
    CHECK(!g_callbacks.on_key(0, 'Z', true, 0, 0));
    CHECK(!g_callbacks.on_mouse(0, 0, 0, 0, 120));
    CHECK(std::memcmp(before.data(), g_component, sizeof(g_component)) == 0);
    CHECK(mod_log().find("Object found, drivetrain found, gear 1") != std::string::npos);
}

constexpr const char* kAutoClutch = "[gearbox]\nauto_clutch = true\n[keyboard]\nauto_clutch = true\n";

pengvin_overlay_t surface() {
    pengvin_overlay_t o{};
    o.size = sizeof(o);
    o.width = 1920;
    o.height = 1080;
    o.push_clip = &push_clip;
    o.pop_clip = &pop_clip;
    o.canvas_create = &canvas_create;
    o.canvas_update = &canvas_update;
    o.canvas_destroy = &canvas_destroy;
    o.draw_mesh = &draw_mesh;
    return o;
}

// The pedals and shift buttons, here without the gauge: nothing else is on the screen.
void inputs(const char* library) {
    settings(3, "[hud]\nenabled = false\ninputs = true\n");
    CHECK(start(library));
    frames(20);
    const auto o = surface();
    const auto drawn = [&](const pengvin_pad_t& pad) {
        for (int i = 0; i < 40; ++i) { frame(pad); g_callbacks.overlay(0, &o); }
        g_triangles = 0;
        g_callbacks.overlay(0, &o);
        return g_triangles;
    };
    const auto still = drawn({});
    CHECK(still > 50);
    pengvin_pad_t gas{};
    gas.right_trigger = 0.6f;
    CHECK(drawn(gas) > still);
    pengvin_pad_t brake{};
    brake.left_trigger = 0.8f; // standing, the game does not get it
    CHECK(drawn(brake) > still);
    pengvin_pad_t clutch{};
    clutch.buttons = PENGVIN_PAD_LEFT_SHOULDER;
    CHECK(drawn(clutch) > still);
    CHECK(drawn({}) == still);
    CHECK(!g_bad_mesh && g_clips == 0);
    g_in_car = false;
    CHECK(drawn({}) == 0);
    g_callbacks.shutdown(0);
}

// Stage 2 draws nothing, so there must not be a menu that takes buttons unseen.
void controller(const char* library) {
    settings(2, kAutoClutch);
    CHECK(start(library));
    frames(20);
    const auto o = surface();
    g_callbacks.overlay(0, &o);
    CHECK(g_canvas == 0 && g_meshes == 0);
    pengvin_pad_t open{};
    open.buttons = PENGVIN_PAD_VIEW | PENGVIN_PAD_Y;
    frames(60, open);
    frames(5);
    pengvin_pad_t down{};
    down.buttons = PENGVIN_PAD_DPAD_DOWN;
    CHECK(frame(down).buttons == down.buttons);
    pengvin_pad_t b{};
    b.buttons = PENGVIN_PAD_B;
    frames(5, b);
    frames(60);
    CHECK(held_gear() == 2);
    CHECK(!g_callbacks.on_key(0, 'Z', true, 0, 0)); // keys come with stage 4
}

void drive(const char* library) {
    settings(3, kAutoClutch);
    CHECK(start(library));
    frames(20);
    pengvin_pad_t b{};
    b.buttons = PENGVIN_PAD_B | PENGVIN_PAD_Y;
    pengvin_pad_t got = b;
    for (int i = 0; i < 5; ++i) got = frame(b);
    CHECK(got.buttons == PENGVIN_PAD_Y); // B shifts, Y is the game's
    frames(60);
    CHECK(held_gear() == 2); // the car starts in first
    frames(5, b);
    frames(60);
    CHECK(held_gear() == 3);

    pengvin_pad_t gas{};
    gas.right_trigger = 0.6f;
    frames(5, gas);
    CHECK(frame(gas).right_trigger == 0.6f);
    CHECK(std::fabs(physics(0.6f, 0.0f).throttle - 0.6f) < 1e-3f);
    pengvin_pad_t brake{};
    brake.left_trigger = 0.8f;
    frames(5, brake);
    CHECK(frame(brake).left_trigger == 0.0f); // standing, the game would reverse on it
    CHECK(physics(0.0f, 0.0f).brake > 0.7f);

    const auto o = surface();
    for (int i = 0; i < 40; ++i) { frame(); g_callbacks.overlay(0, &o); }
    CHECK(g_canvas == 1);
    CHECK(mod_log().find("(segoeui.ttf)") != std::string::npos); // the font inside the library, not ImGui's own
    CHECK(g_meshes > 0 && g_triangles > 100);
    CHECK(!g_bad_mesh && g_clips == 0);
    const auto gauge = g_triangles / 40;
    pengvin_pad_t open{};
    open.buttons = PENGVIN_PAD_VIEW | PENGVIN_PAD_Y;
    frames(120, open);
    frames(5);
    g_triangles = 0;
    for (int i = 0; i < 40; ++i) { frame(); g_callbacks.overlay(0, &o); }
    CHECK(g_triangles / 40 != gauge); // the menu is drawn too
    CHECK(!g_bad_mesh && g_clips == 0);
    pengvin_pad_t down{};
    down.buttons = PENGVIN_PAD_DPAD_DOWN;
    frames(3, down);
    CHECK(frame(down).buttons == 0); // and takes the buttons that work it
    frames(5);
    frames(5, b); // back, which closes it
    frames(5);
    CHECK(frame(down).buttons == down.buttons);
    frames(5);

    CHECK(wheels(0.5f, 0.25f, 0.125f, 2) == (std::vector<double>{0.5, 0.25, 0.125, 2})); // the driver's
    g_in_car = false;
    frames(5);
    CHECK(frame(b).buttons == b.buttons); // on foot all of it is the game's
    CHECK(held_gear() == 3); // the car stays as it was left, or the game would drive it off by itself
    frames(200);
    for (const int mode : {0, 1}) { // and nothing steers it, the game's assist neither
        const auto got = wheels(-1.0f, 0.5f, 0.875f, mode);
        CHECK(std::abs(got[0]) < 0.01 && got[1] == 0 && got[2] == 0 && got[3] == 1);
    }
    g_in_car = true;
    frames(5);
    CHECK(wheels(-1.0f, 0.0f, 0.5f, 2) == (std::vector<double>{-1, 0, 0.5, 2})); // back in: the driver's at once
    CHECK(g_shakes.empty()); // for all the shifting: rumble is stage 4
    g_callbacks.shutdown(0);
}

pengvin_pad_t pad_of(std::uint32_t buttons) { pengvin_pad_t p{}; p.buttons = buttons; return p; }

bool menu_open() { // it takes the D-pad
    const bool open = frame(pad_of(PENGVIN_PAD_DPAD_DOWN)).buttons == 0;
    frames(3);
    return open;
}

// A DualSense whose touchpad is View: Create comes only as an extra button, and changes the camera unless blocked.
void create(const char* library) {
    settings(3, kAutoClutch);
    CHECK(start(library));
    frames(20);
    CHECK(!menu_open());

    g_extras = PENGVIN_PAD_EXTRA_CREATE;
    CHECK(frame().buttons == 0 && g_taken == UINT32_MAX);
    CHECK(frame().buttons == 0 && g_taken == 0); // blocked only once
    for (int i = 0; i < 5; ++i) CHECK(frame(pad_of(PENGVIN_PAD_B)).buttons == PENGVIN_PAD_B && g_taken == 0);
    g_extras = 0;
    frames(60);
    CHECK(held_gear() == 1); // that B was the game's

    g_extras = PENGVIN_PAD_EXTRA_CREATE;
    frames(5);
    for (int i = 0; i < 10; ++i) CHECK(frame(pad_of(PENGVIN_PAD_Y)).buttons == 0);
    g_extras = 0;
    CHECK(frame().buttons == 0); // used, so no tap
    frames(5);
    CHECK(menu_open());
    frames(5, pad_of(PENGVIN_PAD_B));
    frames(5);
    CHECK(!menu_open());

    g_extras = PENGVIN_PAD_EXTRA_CREATE;
    frames(5);
    g_extras = 0;
    CHECK(g_injected.empty());
    for (int i = 0; i < 40; ++i) CHECK(frame().buttons == 0); // a tap is no View, which opens the map
    CHECK((g_injected == std::vector<std::pair<int, bool>>{{'V', true}, {'V', false}}));
    frames(5, pad_of(PENGVIN_PAD_VIEW)); // the touchpad's is
    CHECK(frame().buttons == PENGVIN_PAD_VIEW);
    frames(40);
    CHECK(g_injected.size() == 2);

    g_extras = PENGVIN_PAD_EXTRA_CREATE; // other pads: View and Create are one button
    for (int i = 0; i < 5; ++i) CHECK(frame(pad_of(PENGVIN_PAD_VIEW)).buttons == 0 && g_taken == 0);
    g_extras = 0;
    frames(40);

    g_in_car = false;
    frames(5);
    g_extras = PENGVIN_PAD_EXTRA_CREATE;
    CHECK(frame().buttons == 0 && g_taken == 0); // on foot it is PengVIn's
    g_in_car = true;
    frames(5);
    CHECK(frame().buttons == 0 && g_taken == 0); // and stays so until it is let go
    g_extras = 0;
    CHECK(frame().buttons == 0);
}

// In the back of a taxi: nobody has left its driver's seat before, and it is not the player who sits there.
void passenger(const char* library) {
    g_passenger = true;
    settings(3, kAutoClutch);
    CHECK(start(library));
    frames(20);
    pengvin_pad_t pad{};
    pad.buttons = PENGVIN_PAD_B;
    pad.left_trigger = 0.8f;
    pad.right_trigger = 0.6f;
    for (int i = 0; i < 5; ++i) {
        const auto got = frame(pad);
        CHECK(got.buttons == pad.buttons && got.left_trigger == pad.left_trigger && got.right_trigger == pad.right_trigger);
    }
    frames(60);
    CHECK(held_gear() == -99); // the game's own
    CHECK(physics(0.4f, 0.0f).throttle == 0.4f);

    g_passenger = false; // over to the wheel
    frames(20);
    pad = {};
    pad.buttons = PENGVIN_PAD_B;
    frames(5, pad);
    frames(60);
    CHECK(held_gear() == 2);

    g_passenger = true; // and back
    frames(60);
    CHECK(frame(pad).buttons == pad.buttons);
    CHECK(held_gear() == -99);
    CHECK(mod_log().find("the car is theirs") != std::string::npos);
    g_callbacks.shutdown(0);
}

// A parked car that has to be hotwired: the game does that, with all of its buttons, and only then the mod drives.
void locked(const char* library) {
    g_needs_keys = true;
    settings(3, "[gearbox]\nauto_clutch = false\n");
    CHECK(start(library));
    frames(20);
    pengvin_pad_t pad{};
    pad.buttons = PENGVIN_PAD_B | PENGVIN_PAD_X | PENGVIN_PAD_LEFT_SHOULDER | PENGVIN_PAD_DPAD_RIGHT;
    pad.right_trigger = 0.6f;
    for (int i = 0; i < 5; ++i) {
        const auto got = frame(pad);
        CHECK(got.buttons == pad.buttons && got.right_trigger == pad.right_trigger);
    }
    frames(300); // the mod would long have started it
    CHECK(g_native_calls[kNatives.set_engine_on] == 0);
    CHECK(held_gear() == -99);
    CHECK(physics(0.4f, 0.0f).throttle == 0.4f);
    CHECK(mod_log().find("has to be stolen first") != std::string::npos);

    g_engine_on = true; // hotwired; the game may go on to say that it needs keys
    frames(20);
    CHECK(mod_log().find("The car is stolen: engine running") != std::string::npos);
    CHECK(mod_log().find("after the start: mode") != std::string::npos);
    pad = {};
    pad.buttons = PENGVIN_PAD_B;
    CHECK(frame(pad).buttons == 0);
    g_engine_on = false; // a stall does not lock it again
    frames(20);
    CHECK(frame(pad).buttons == 0);
    g_callbacks.shutdown(0);
}

void keyboard(const char* library) {
    settings(4, kAutoClutch);
    CHECK(start(library));
    g_keys['W'] = true; // tells that the keyboard is used
    frames(5, {}, false);
    g_keys['W'] = false;
    frames(60, {}, false);
    CHECK(mod_log().find("Driving with the keyboard") != std::string::npos);

    CHECK(g_callbacks.on_key(0, 'Z', true, 0, 0));  // neutral
    CHECK(!g_callbacks.on_key(0, 'Z', false, 0, 0));
    CHECK(!g_callbacks.on_key(0, 'E', true, 0, 0)); // gets the player out
    CHECK(!g_callbacks.on_key(0, 'Q', true, 0, 0));
    CHECK(!g_callbacks.on_key(0, 'W', true, 0, 0));
    CHECK(!g_callbacks.on_mouse(0, 1, 5, 5, 0));
    CHECK(g_callbacks.on_mouse(0, 0, 0, 0, 120));
    frames(60, {}, false);
    CHECK(held_gear() == 2);
    CHECK(g_callbacks.on_mouse(0, 0, 0, 0, 1)); // whole notches count too
    frames(60, {}, false);
    CHECK(held_gear() == 3);

    g_script_scale = 0.1f; // the radio is open: the wheel and the keys are the game's
    frames(3, {}, false);
    CHECK(!g_callbacks.on_mouse(0, 0, 0, 0, 1));
    CHECK(!g_callbacks.on_mouse(0, 0, 0, 0, -1));
    CHECK(!g_callbacks.on_key(0, 'Z', true, 0, 0));
    g_keys['Z'] = true;
    frames(20, {}, false);
    g_script_scale = 1.0f; // closed with the key still down, which is no press now
    frames(60, {}, false);
    g_keys['Z'] = false;
    CHECK(held_gear() == 3);
    CHECK(g_callbacks.on_mouse(0, 0, 0, 0, -1));
    frames(60, {}, false);
    CHECK(held_gear() == 1); // standing, one shift down goes straight there
    for (int i = 0; i < 2; ++i) { CHECK(g_callbacks.on_mouse(0, 0, 0, 0, 1)); frames(60, {}, false); }
    CHECK(held_gear() == 3);

    g_keys['W'] = true;
    frames(3, {}, false);
    const auto soon = physics(1.0f, 0.0f);
    CHECK(soon.throttle > 0.0f && soon.throttle < 0.6f); // eased in
    frames(80, {}, false);
    CHECK(physics(1.0f, 0.0f).throttle > 0.95f);
    CHECK(physics(0.0f, 0.0f).throttle < 0.01f); // the game took the controls away
    g_keys['W'] = false;

    g_keys['S'] = true;
    frames(40, {}, false);
    const auto stopped = physics(-1.0f, 0.0f); // the game wants to reverse
    CHECK(stopped.throttle == 0.0f && stopped.brake == 1.0f);
    CHECK(held_gear() == 3);
    g_keys['S'] = false;

    // Into R: 2, 1, N, R. W then drives backwards.
    for (int i = 0; i < 4; ++i) { g_callbacks.on_mouse(0, 0, 0, 0, -120); frames(60, {}, false); }
    g_keys['W'] = true;
    frames(80, {}, false);
    CHECK(physics(1.0f, 0.0f).throttle < -0.95f);
    CHECK(held_gear() == 0);
    g_keys['W'] = false;

    g_in_car = false;
    frames(5, {}, false);
    CHECK(!g_callbacks.on_key(0, 'Z', true, 0, 0));
    CHECK(!g_callbacks.on_mouse(0, 0, 0, 0, 120));
}

// W also starts the engine. Getting out, the game stops the engine first and counts the player as in the car for a second more.
void getting_out(const char* library) {
    settings(4, "[controls]\nlayout = 5\nengine_start = W\n[gearbox]\nauto_clutch = false\n[keyboard]\nauto_clutch = false\n");
    CHECK(start(library));
    using Keys = std::vector<std::pair<int, bool>>;
    const auto press = [](std::uint16_t repeats = 0) { g_keys['W'] = true; return g_callbacks.on_key(0, 'W', true, repeats, 0); };
    const auto let_go = [] { g_keys['W'] = false; g_callbacks.on_key(0, 'W', false, 0, 0); };
    const auto get_out = [] { g_exiting = true; g_revs = 0.0f; frames(20, {}, false); };
    const auto get_in = [] {
        g_in_car = g_exiting = false;
        frames(5, {}, false);
        g_in_car = true;
        g_revs = 110.0f;
        frames(20, {}, false);
    };
    CHECK(!press());
    frames(20, {}, false);

    // Held since before: a repeat is no new press.
    get_out();
    for (std::uint16_t i = 1; i < 5; ++i) CHECK(!press(i));
    CHECK(g_injected.empty()); // the game has had it all along
    let_go();
    get_in();

    // Pressed meanwhile, and long enough for the mod to find the engine off.
    get_out();
    CHECK(!press());
    const int starts = g_native_calls[kNatives.set_engine_on];
    frames(170, {}, false);
    CHECK(g_native_calls[kNatives.set_engine_on] == starts);
    let_go();
    CHECK(!g_callbacks.on_key(0, 'Z', true, 0, 0)); // the other keys are the game's as well
    CHECK(!g_callbacks.on_mouse(0, 0, 0, 0, 120));
    CHECK(mod_log().find("it waits for the start key") == std::string::npos);
    get_in();
    CHECK(g_callbacks.on_key(0, 'Z', true, 0, 0)); // the mod's again

    // It has started the engine, so the game never got it: now it does.
    g_revs = 0.0f;
    frames(5, {}, false);
    CHECK(press());
    frames(5, {}, false);
    g_revs = 110.0f;
    frames(20, {}, false);
    CHECK(g_injected.empty());
    get_out();
    CHECK((g_injected == Keys{{'W', true}}));
    g_in_car = false;
    frames(5, {}, false);
    CHECK((g_injected == Keys{{'W', true}}));
    let_go();
    CHECK((g_injected == Keys{{'W', true}, {'W', false}}));
    CHECK(!press());
    let_go();
    CHECK(g_injected.size() == 2);

    // The native may tell nothing. Then it comes back once the player is out.
    get_in();
    g_injected.clear();
    g_revs = 0.0f;
    frames(5, {}, false);
    CHECK(press());
    frames(5, {}, false);
    CHECK(g_injected.empty());
    g_in_car = false;
    frames(5, {}, false);
    CHECK((g_injected == Keys{{'W', true}}));
    g_crash = g_in_car = true; // and not even a fault of the mod leaves it held
    frame({}, false);
    g_crash = false;
    let_go();
    CHECK((g_injected == Keys{{'W', true}, {'W', false}}));
}

// With the radio or weapon wheel open the buttons are the game's, but not a clutch held since before.
void open_wheel(const char* library) {
    settings(3, "[gearbox]\nauto_clutch = false\n");
    CHECK(start(library));
    frames(20);
    pengvin_pad_t clutch{}, both{};
    clutch.buttons = PENGVIN_PAD_LEFT_SHOULDER;
    both.buttons = PENGVIN_PAD_LEFT_SHOULDER | PENGVIN_PAD_B;
    frames(5, clutch);
    CHECK(frame(both).buttons == 0);
    frames(5, clutch);
    g_script_scale = 0.1f;
    frames(3, clutch);
    CHECK(frame(both).buttons == PENGVIN_PAD_B);
    frames(3);
    CHECK(frame(both).buttons == both.buttons); // pressed anew
    g_script_scale = 1.0f;
    frames(3);
    CHECK(frame(both).buttons == 0);
    CHECK(mod_log().find("wheel open 1") != std::string::npos);
    g_callbacks.shutdown(0);
}

void fault(const char* library) {
    settings(4, kAutoClutch);
    CHECK(start(library));
    frames(20);
    g_crash = true;
    frame();
    g_crash = false;
    CHECK(g_host_log.find("crashed") != std::string::npos);
    g_native_calls.clear();
    pengvin_pad_t b{};
    b.buttons = PENGVIN_PAD_B;
    CHECK(frame(b).buttons == PENGVIN_PAD_B);
    CHECK(g_native_calls.empty());
    CHECK(!g_callbacks.on_key(0, 'Z', true, 0, 0));
    std::this_thread::sleep_for(std::chrono::milliseconds(600));
    CHECK(held_gear() == -99); // the car is the game's again
    g_callbacks.shutdown(0);
}

// The controller's effects, as the game makes them and PengVIn's own function gets them.
struct PadEffect;
using KindFn = GAMECALL std::int32_t (*)(const PadEffect*);
struct PadEffect { const KindFn* table; std::uint32_t target, unknown; std::uint8_t values[16]; std::int32_t kind; };
struct PadEffects { const PadEffect* const* items; std::uint32_t count; };
GAMECALL std::int32_t pad_effect_kind(const PadEffect* e) { return e->kind; }
constexpr KindFn kPadEffectTable[2]{nullptr, &pad_effect_kind};
constexpr std::uint32_t kL2 = 2, kR2 = 3;
struct Sent { std::uint32_t target; int kind, a, b, c; bool operator==(const Sent&) const = default; };
std::vector<Sent> g_sent;
GAMECALL void send_effects(void* pad, const PadEffects* list) {
    const bool own = !pad; // sent by the mod itself, which must not be for anything but the gas trigger
    CHECK(own || pad == g_vehicle);
    g_sent.clear();
    for (std::uint32_t i = 0; i < list->count; ++i) {
        const auto* e = list->items[i];
        CHECK(!own || e->target == kR2);
        g_sent.push_back({e->target, e->table[1](e), e->values[0], e->values[1], e->values[2]});
    }
}
std::uintptr_t& effects_slot() { return at<std::uintptr_t>(g_image, kGame.pad_effects_slot_rva); }
std::vector<Sent> game_effects(const std::vector<PadEffect>& effects) {
    std::vector<const PadEffect*> items;
    for (const auto& e : effects) items.push_back(&e);
    const PadEffects list{items.data(), static_cast<std::uint32_t>(items.size())};
    reinterpret_cast<GAMECALL void (*)(void*, const PadEffects*)>(effects_slot())(g_vehicle, &list);
    return g_sent;
}

void triggers(const char* library) {
    const auto pengvins = reinterpret_cast<std::uintptr_t>(&send_effects);
    effects_slot() = pengvins;
    settings(4, kAutoClutch);
    CHECK(start(library));
    CHECK(effects_slot() != pengvins);
    const PadEffect brake{kPadEffectTable, kL2, 0, {1, 2}, 3}, gas{kPadEffectTable, kR2, 0, {4, 5}, 3};
    const Sent brake_sent{kL2, 3, 1, 2, 0}, gas_sent{kR2, 3, 4, 5, 0};
    g_in_car = false;
    frames(10);
    CHECK(game_effects({brake, gas}) == (std::vector{brake_sent, gas_sent})); // on foot nothing is added
    CHECK(game_effects({}).empty());

    g_sent.clear();
    g_in_car = true;
    frames(20);
    CHECK(g_sent.empty()); // nothing to tell: the trigger stays the game's
    CHECK(game_effects({brake, gas}) == (std::vector{brake_sent, gas_sent}));
    CHECK(game_effects({brake}) == std::vector{brake_sent});
    pengvin_pad_t pressed{};
    pressed.right_trigger = 0.8f;
    g_revs = 698.0f; // at the limiter; the game is silent all the while
    frames(5, pressed); // soon the mod simulates the engine itself, which slows down
    CHECK(g_sent.size() == 1 && g_sent[0].kind == 5 && g_sent[0].b == 1 && g_sent[0].c > 0);
    const Sent own = g_sent[0];
    CHECK(game_effects({brake, gas}) == (std::vector{brake_sent, gas_sent, own})); // ours comes last, the brake is the game's
    g_revs = 110.0f;
    frames(20);
    CHECK(g_sent == std::vector{gas_sent}); // it ends, and the game has back what it wanted last

    g_revs = 698.0f;
    frames(5, pressed);
    CHECK(g_sent.size() == 1 && g_sent[0].kind == 5);
    g_in_car = false;
    frames(10);
    CHECK(g_sent == std::vector{gas_sent}); // left in the middle of it
    CHECK(game_effects({}).empty());
    g_in_car = true;
    frames(20);
    frames(5, pressed);
    CHECK(g_sent.size() == 1 && g_sent[0].kind == 5);
    std::this_thread::sleep_for(std::chrono::milliseconds(900)); // the tick stands still
    CHECK(g_sent == std::vector{gas_sent});
    g_callbacks.shutdown(0);
}

// A gear that goes in is felt for a moment. PengVIn ends it by itself should the tick stand still.
void rumble(const char* library) {
    settings(4, kAutoClutch);
    CHECK(start(library));
    frames(60);
    CHECK(g_shakes.empty()); // nothing to tell: the motors stay the game's
    frames(5, pad_of(PENGVIN_PAD_B));
    frames(120);
    CHECK(held_gear() == 2);
    CHECK(g_shakes.size() > 1);
    int stops = 0;
    for (const auto& s : g_shakes) {
        CHECK(s.slot == 0);
        if (s.low || s.high) CHECK(s.ms == 500);
        else { ++stops; CHECK(s.ms == 0); }
    }
    CHECK(stops == 1 && !g_shakes.empty() && g_shakes.back().ms == 0);
    g_shakes.clear();
    frames(60);
    CHECK(g_shakes.empty());
    g_callbacks.shutdown(0);
}

// A PengVIn that has not put its own function there would not send anything.
void triggers_unsent(const char* library) {
    const auto games = reinterpret_cast<std::uintptr_t>(g_image) + kGame.pad_effects_handler_rva;
    effects_slot() = games;
    settings(4, kAutoClutch);
    CHECK(start(library));
    CHECK(effects_slot() == games);
    CHECK(mod_log().find("does not bring them") != std::string::npos);
}

std::string saved() {
    std::ifstream in(g_data / "mt.ini");
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}
bool logged(const char* text) { return mod_log().find(text) != std::string::npos; }

void update_new(const char* library) {
    g_reply = R"({"tag_name":"v99.0.0"})";
    settings(3, kAutoClutch);
    CHECK(start(library));
    CHECK(g_gets == 0); // not before the player is there
    frames(20);
    CHECK(g_url == "https://api.github.com/repos/Ethan-Haque/gta6-manual-transmission/releases/latest");
    CHECK(g_headers.rfind("User-Agent: gta6-manual-transmission/", 0) == 0);
    CHECK(logged("the latest version is 99.0.0"));
    const auto o = surface();
    const auto drawn = [&] {
        for (int i = 0; i < 60; ++i) { frame(); g_callbacks.overlay(0, &o); }
        g_triangles = 0;
        g_callbacks.overlay(0, &o);
        return g_triangles;
    };
    const auto with_tip = drawn();
    for (int i = 0; i < 1700 && saved().find("update_told = 99.0.0") == std::string::npos; ++i) frame();
    CHECK(saved().find("update_told = 99.0.0") != std::string::npos); // told, and only once
    CHECK(drawn() < with_tip);
    CHECK(g_gets == 1);
    g_callbacks.shutdown(0);
}

void update_same(const char* library) {
    g_reply = R"({"tag_name":"v0.0.1"})"; // older even
    settings(3, kAutoClutch);
    CHECK(start(library));
    frames(200);
    CHECK(g_gets == 1 && logged("the latest version is 0.0.1"));
    g_callbacks.shutdown(0);
    CHECK(saved().find("update_told = 0") == std::string::npos);
}

void update_failed(const char* library) {
    g_http_error = -ETIMEDOUT;
    settings(3, kAutoClutch);
    CHECK(start(library));
    frames(200);
    CHECK(g_gets == 1 && logged("Update check failed"));
    pengvin_pad_t b{};
    b.buttons = PENGVIN_PAD_B;
    frames(5, b);
    frames(60);
    CHECK(held_gear() == 2); // it drives all the same
}

void update_off(const char* library) {
    std::ofstream(g_data / "mt.ini") << "[general]\ncheck_updates = false\nmenu_hint_shown = true\n[pengvin]\nstage = 3\n";
    CHECK(start(library));
    frames(60);
    CHECK(g_gets == 0);
}

// From the first page: up to Updates and Feedback, and there up past Open Log Folder and the idea to the problem.
void feedback(const char* library) {
    g_reply = R"({"tag_name":"v0.0.1"})";
    settings(3, kAutoClutch);
    CHECK(start(library));
    frames(20);
    const auto tap = [](std::uint32_t button) { frames(3, pad_of(button)); frames(3); };
    const auto pick = [&](int up) {
        frames(5, pad_of(PENGVIN_PAD_VIEW | PENGVIN_PAD_Y));
        frames(5);
        tap(PENGVIN_PAD_DPAD_UP);
        tap(PENGVIN_PAD_A);
        for (int i = 0; i < up; ++i) tap(PENGVIN_PAD_DPAD_UP);
        g_program.clear();
        tap(PENGVIN_PAD_A);
        frames(10);
        CHECK(!menu_open());
        return g_program.empty() ? std::string{} : g_program.back();
    };
    const auto problem = pick(3);
    CHECK(problem.find("/issues/new?template=bug.yml&version=") != std::string::npos);
    CHECK(g_program_flags == PENGVIN_PROGRAM_NETWORK);
    CHECK(pick(2).find("/issues/new?template=idea.yml") != std::string::npos);
    CHECK(pick(1) == g_data_text);
    CHECK(!logged("could not open"));
    g_no_opener = true;
    pick(3);
    CHECK(logged("could not open"));
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    setvbuf(stdout, nullptr, _IONBF, 0);
    for (const int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE}) {
        struct sigaction action{};
        action.sa_handler = &on_fault;
        action.sa_flags = SA_NODEFER;
        sigaction(sig, &action, nullptr);
    }
    char folder[] = "/tmp/mt-test-XXXXXX";
    if (!mkdtemp(folder)) return 2;
    g_data = folder;
    g_data_text = g_data.string();
    g_mod_text = g_data_text; // nothing of the mod lies there: the library has to do as a single file
    build_game();
    build_host();
    const std::string name = argv[2];
    if (name == "refuse_abi") { g_host.abi_version = 2; CHECK(!start(argv[1])); CHECK(!g_callbacks.tick); }
    else if (name == "refuse_old") { g_host.size = offsetof(pengvin_host_api_t, http); refused(argv[1], "too old"); }
    else if (name == "refuse_image") { at<std::uint32_t>(g_image, 0x88) ^= 1; refused(argv[1], "another build"); }
    else if (name == "refuse_code") { *reinterpret_cast<std::uint8_t*>(g_code["engine"]) = 0x90; refused(argv[1], "engine step"); }
    else if (name == "look") look(argv[1]);
    else if (name == "arguments") arguments(argv[1]);
    else if (name == "controller") controller(argv[1]);
    else if (name == "drive") drive(argv[1]);
    else if (name == "inputs") inputs(argv[1]);
    else if (name == "create") create(argv[1]);
    else if (name == "passenger") passenger(argv[1]);
    else if (name == "locked") locked(argv[1]);
    else if (name == "keyboard") keyboard(argv[1]);
    else if (name == "getting_out") getting_out(argv[1]);
    else if (name == "open_wheel") open_wheel(argv[1]);
    else if (name == "fault") fault(argv[1]);
    else if (name == "rumble") rumble(argv[1]);
    else if (name == "triggers") triggers(argv[1]);
    else if (name == "triggers_unsent") triggers_unsent(argv[1]);
    else if (name == "update_new") update_new(argv[1]);
    else if (name == "update_same") update_same(argv[1]);
    else if (name == "update_failed") update_failed(argv[1]);
    else if (name == "update_off") update_off(argv[1]);
    else if (name == "feedback") feedback(argv[1]);
    else return 2;
    if (g_failures) std::printf("--- mt.log\n%s", mod_log().c_str());
    std::error_code error;
    fs::remove_all(g_data, error);
    std::printf("%s: %d failed checks\n", name.c_str(), g_failures);
    fflush(stdout);
    _exit(g_failures ? 1 : 0); // the library's threads go on, as in the game
}
