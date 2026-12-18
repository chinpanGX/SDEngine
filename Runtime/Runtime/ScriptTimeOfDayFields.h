#pragma once

#include <string_view>

// Runtime.exe が Time Of Day を触るときの、型情報の名前。
// Runtime.exe は Time Of Day の C++ の型を知らず、名前で値を読み書きする（Scene/NamedFieldAccess.h）。
namespace SDEngine::TimeOfDayFields
{
    inline constexpr std::string_view COMPONENT = "TimeOfDay";
    inline constexpr std::string_view TIME = "time";
    inline constexpr std::string_view DAY_LENGTH = "dayLength";
}
