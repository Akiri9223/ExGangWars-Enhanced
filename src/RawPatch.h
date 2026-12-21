#pragma once

#include <cstddef>
#include <cstdint>

namespace exgw
{

enum class GameExecutable
{
    Unsupported,
    SA10US,
    SA10EU,
    Other,
};

GameExecutable DetectGameExecutable();

bool PatchBytes(uintptr_t address, const void* data, size_t size);
void NopBytes(uintptr_t address, size_t size);

template <typename T>
void PatchValue(uintptr_t address, T value)
{
    PatchBytes(address, &value, sizeof(T));
}

// Replaces a 5-byte call (0xE8) or jump (0xE9) at address.
bool InjectCall(uintptr_t address, const void* target, bool jump);
bool InjectCall(uintptr_t address, const void* target);

} // namespace exgw
