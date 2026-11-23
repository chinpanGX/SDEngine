#include <algorithm>
#include <string_view>

#include <doctest/doctest.h>

#include "Core/AutoRegistry.h"
#include "Core/AutoRegistryTestEntry.h"

// 受け入れ条件 2（FR-EDT-11）。登録を足すのに、このファイル 1 つだけで足りる（.vcxproj の 1 行は数えない。D-EDT-17）。
// ほかのファイルは、このダミーの名前を知らない。
namespace
{
    SDENGINE_AUTO_REGISTER(TestEntry, DummyEntry, {.name = "DummyEntry"});
}

TEST_CASE("an entry registered in one new file appears in the registry")
{
    const auto entries = SDEngine::AutoRegistry<TestEntry>::GetEntries();
    CHECK(std::ranges::find(entries, std::string_view("DummyEntry"), &TestEntry::name) != entries.end());
}
