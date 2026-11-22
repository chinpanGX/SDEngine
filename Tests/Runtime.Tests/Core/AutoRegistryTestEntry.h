#pragma once

#include <string>

// AutoRegistry のテストの Entry。登録する側の .cpp が、複数のファイルにまたがって使う。
struct TestEntry
{
    std::string name;
};
