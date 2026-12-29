#include "core/memory.hpp"

#include "core/fault_guard.hpp"
#include "core/image_match.hpp"

#include <Windows.h>
#include <TlHelp32.h>

#include <cstring>

namespace memory {
namespace {

bool header_matches(std::uintptr_t base, std::uint32_t timestamp, std::uint32_t size) {
    MEMORY_BASIC_INFORMATION region{};
    if (!VirtualQuery(reinterpret_cast<const void*>(base), &region, sizeof(region)) ||
        region.State != MEM_COMMIT || region.AllocationBase != reinterpret_cast<void*>(base) ||
        (region.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    bool ok = false;
    fault_guard::guarded([&] {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0 || dos->e_lfanew > 0xF00) return;
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        ok = nt->Signature == IMAGE_NT_SIGNATURE &&
            nt->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC &&
            is_game_image(nt->FileHeader.TimeDateStamp, nt->OptionalHeader.SizeOfImage, timestamp, size);
    });
    return ok;
}

std::uintptr_t find_base(std::uint32_t timestamp, std::uint32_t size) {
    if (const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
        snapshot != INVALID_HANDLE_VALUE) {
        MODULEENTRY32W module{sizeof(module)};
        for (BOOL more = Module32FirstW(snapshot, &module); more; more = Module32NextW(snapshot, &module)) {
            const auto base = reinterpret_cast<std::uintptr_t>(module.modBaseAddr);
            if (header_matches(base, timestamp, size)) {
                CloseHandle(snapshot);
                return base;
            }
        }
        CloseHandle(snapshot);
    }
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    auto address = reinterpret_cast<std::uintptr_t>(info.lpMinimumApplicationAddress);
    const auto maximum = reinterpret_cast<std::uintptr_t>(info.lpMaximumApplicationAddress);
    MEMORY_BASIC_INFORMATION region{};
    while (address < maximum && VirtualQuery(reinterpret_cast<const void*>(address), &region, sizeof(region))) {
        const auto base = reinterpret_cast<std::uintptr_t>(region.BaseAddress);
        if (region.State == MEM_COMMIT && base == reinterpret_cast<std::uintptr_t>(region.AllocationBase) &&
            header_matches(base, timestamp, size)) return base;
        const auto next = base + region.RegionSize;
        if (next <= address) break;
        address = next;
    }
    return 0;
}

} // namespace

Image find_game_image(std::uint32_t timestamp, std::uint32_t size) {
    Image image;
    image.base = find_base(timestamp, size);
    if (!image.base) return image;
    image.size = size;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image.base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(image.base + dos->e_lfanew);
    const auto* sections = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (std::memcmp(sections[i].Name, ".text", 5) == 0) {
            image.text_start = image.base + sections[i].VirtualAddress;
            const auto text_size = sections[i].Misc.VirtualSize ? sections[i].Misc.VirtualSize : sections[i].SizeOfRawData;
            image.text_end = image.text_start + text_size;
            break;
        }
    }
    return image;
}

bool read(std::uintptr_t address, void* out, std::size_t size) noexcept {
    if (!address) return false;
    return fault_guard::guarded([&] { std::memcpy(out, reinterpret_cast<const void*>(address), size); });
}

bool write(std::uintptr_t address, const void* in, std::size_t size) noexcept {
    if (!address) return false;
    MEMORY_BASIC_INFORMATION region{};
    if (!VirtualQuery(reinterpret_cast<const void*>(address), &region, sizeof(region)) ||
        region.State != MEM_COMMIT ||
        !(region.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_WRITECOPY)) ||
        (region.Protect & PAGE_GUARD)) return false;
    return fault_guard::guarded([&] { std::memcpy(reinterpret_cast<void*>(address), in, size); });
}

bool executable(std::uintptr_t address) noexcept {
    MEMORY_BASIC_INFORMATION info{};
    return address && VirtualQuery(reinterpret_cast<const void*>(address), &info, sizeof(info)) &&
        info.State == MEM_COMMIT && !(info.Protect & (PAGE_GUARD | PAGE_NOACCESS)) &&
        (info.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}

} // namespace memory
