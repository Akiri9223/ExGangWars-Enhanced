#include "RawPatch.h"

#include <windows.h>

#include <cstring>

namespace exgw
{

namespace
{
uintptr_t ModuleBase()
{
    return reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
}

uint32_t ReadU32(uintptr_t address)
{
    if (address == 0)
        return 0;
    return *reinterpret_cast<const uint32_t*>(address);
}

// The ExGangWars/ModUtils fingerprint addresses are absolute VAs for the
// 0x400000-based executable, not RVAs. Convert them before adding the actual
// module base.
uint32_t ReadU32FromBase(uintptr_t base, uintptr_t absoluteAddress)
{
    if (base == 0)
        return 0;
    return ReadU32(absoluteAddress - 0x400000u + base);
}
} // namespace

GameExecutable DetectGameExecutable()
{
    const uintptr_t base = ModuleBase();
    if (!base)
        return GameExecutable::Unsupported;

    // These fingerprints match ModUtils' 1.0 version checks. The user's
    // executable is 1.0 US; we deliberately refuse to patch the other builds.
    // The constants below are absolute VAs for the stock 0x400000 image base.
    if (ReadU32FromBase(base, 0x82457C) == 0x94BF)
        return GameExecutable::SA10US;
    if (ReadU32FromBase(base, 0x8245BC) == 0x94BF)
        return GameExecutable::SA10EU;

    if (ReadU32FromBase(base, 0x8252FC) == 0x94BF ||
        ReadU32FromBase(base, 0x82533C) == 0x94BF ||
        ReadU32FromBase(base, 0x85EC4A) == 0x94BF ||
        ReadU32FromBase(base, 0x858D21) == 0x3539F633 ||
        ReadU32FromBase(base, 0x858D51) == 0x3539F633 ||
        ReadU32FromBase(base, 0x858C61) == 0x3539F633 ||
        ReadU32FromBase(base, 0x858501) == 0x3539F633)
    {
        return GameExecutable::Other;
    }

    return GameExecutable::Unsupported;
}

bool PatchBytes(uintptr_t address, const void* data, size_t size)
{
    if (!address || !data || !size)
        return false;

    DWORD oldProtection = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(address), size,
                        PAGE_EXECUTE_READWRITE, &oldProtection))
    {
        return false;
    }

    std::memcpy(reinterpret_cast<void*>(address), data, size);
    VirtualProtect(reinterpret_cast<void*>(address), size, oldProtection, &oldProtection);
    return true;
}

void NopBytes(uintptr_t address, size_t size)
{
    if (!address || !size)
        return;

    DWORD oldProtection = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(address), size,
                        PAGE_EXECUTE_READWRITE, &oldProtection))
    {
        return;
    }

    std::memset(reinterpret_cast<void*>(address), 0x90, size);
    VirtualProtect(reinterpret_cast<void*>(address), size, oldProtection, &oldProtection);
}

bool InjectCall(uintptr_t address, const void* target, bool jump)
{
    if (!address || !target)
        return false;

    const auto relative = static_cast<int32_t>(
        reinterpret_cast<intptr_t>(target) - static_cast<intptr_t>(address + 5));
    const uint8_t opcode = jump ? 0xE9 : 0xE8;

    uint8_t bytes[5];
    bytes[0] = opcode;
    std::memcpy(bytes + 1, &relative, sizeof(relative));
    return PatchBytes(address, bytes, sizeof(bytes));
}

bool InjectCall(uintptr_t address, const void* target)
{
    return InjectCall(address, target, false);
}

} // namespace exgw
