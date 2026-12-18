#include <cstdint>

extern "C" __declspec(dllimport) uint32_t ScriptLoadOrderBValue();

namespace
{
    // この DLL の初期化のときに、参照する DLL から読んだ値。参照する DLL が先に初期化されていれば、0 でない。
    const uint32_t VALUE_SEEN_AT_LOAD = ScriptLoadOrderBValue();
}

extern "C" __declspec(dllexport) uint32_t ScriptLoadOrderAValueSeenAtLoad()
{
    return VALUE_SEEN_AT_LOAD;
}
