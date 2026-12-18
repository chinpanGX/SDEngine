#include <cstdint>

#include <Windows.h>

namespace
{
    // 定数に畳まれない値にする。この DLL の初期化が済む前に読むと、0 が返る。
    const uint32_t INITIALIZED_VALUE = GetCurrentProcessId();
}

extern "C" __declspec(dllexport) uint32_t ScriptLoadOrderBValue()
{
    return INITIALIZED_VALUE;
}
