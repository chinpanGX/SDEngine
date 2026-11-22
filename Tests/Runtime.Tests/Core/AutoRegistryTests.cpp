#include <algorithm>
#include <string_view>

#include <doctest/doctest.h>

#include "Core/AutoRegistry.h"
#include "Core/AutoRegistryTestEntry.h"

namespace
{
    // 登録の順とは逆の名前を、別のファイル（DummyAutoRegistration.cpp）の登録と合わせて置く。
    SDENGINE_AUTO_REGISTER(TestEntry, ZetaEntry, {.name = "ZetaEntry"});
    SDENGINE_AUTO_REGISTER(TestEntry, AlphaEntry, {.name = "AlphaEntry"});
}

TEST_CASE("AutoRegistry returns entries sorted by name regardless of registration order")
{
    const auto entries = SDEngine::AutoRegistry<TestEntry>::GetEntries();
    REQUIRE(entries.size() >= 2);
    CHECK(std::ranges::is_sorted(entries, {}, &TestEntry::name));
}

TEST_CASE("entries registered in this file are found")
{
    const auto entries = SDEngine::AutoRegistry<TestEntry>::GetEntries();
    CHECK(std::ranges::find(entries, std::string_view("ZetaEntry"), &TestEntry::name) != entries.end());
    CHECK(std::ranges::find(entries, std::string_view("AlphaEntry"), &TestEntry::name) != entries.end());
}
