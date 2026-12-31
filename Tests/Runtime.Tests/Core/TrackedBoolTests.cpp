#include <utility>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Core/Reflection/FieldJson.h"
#include "Core/Reflection/TrackedBool.h"

using SDEngine::TrackedBool;

TEST_CASE("tracked bool: only a change takes a new number")
{
    const uint64_t start = TrackedBool::GetLatestRevision();
    TrackedBool on = true;
    TrackedBool off = false;
    const TrackedBool initial;
    CHECK(on);
    CHECK_FALSE(off);
    CHECK_FALSE(initial);
    CHECK(on.GetRevision() == 0);
    CHECK(off.GetRevision() == 0);
    CHECK(TrackedBool::GetLatestRevision() == start);

    // 同じ値では、番号が変わらない。
    on = true;
    CHECK(on.GetRevision() == 0);
    CHECK(TrackedBool::GetLatestRevision() == start);

    on = false;
    const uint64_t first = on.GetRevision();
    CHECK_FALSE(on);
    CHECK(first > start);
    off = true;
    const uint64_t second = off.GetRevision();
    CHECK(off);
    CHECK(second > first);

    // コピー構築とムーブ代入は、番号を運ぶ。
    const TrackedBool copied(off);
    CHECK(copied);
    CHECK(copied.GetRevision() == second);
    TrackedBool moved = false;
    moved = TrackedBool(off);
    CHECK(moved);
    CHECK(moved.GetRevision() == second);

    // コピー代入は、値が変わるときだけ、新しい番号を取る。コピー元の番号は使わない。
    TrackedBool target = true;
    target = off;
    CHECK(target.GetRevision() == 0);
    target = on;
    CHECK_FALSE(target);
    CHECK(target.GetRevision() > second);

    const uint64_t before_mark = TrackedBool::GetLatestRevision();
    target.MarkChanged();
    CHECK_FALSE(target);
    CHECK(target.GetRevision() == before_mark + 1);
    CHECK(TrackedBool::GetLatestRevision() == before_mark + 1);

    CHECK(SDEngine::FieldTraits<TrackedBool>::TYPE == SDEngine::FieldType::Bool);
    CHECK(SDEngine::FieldToJson(TrackedBool(true)) == nlohmann::json(true));
    CHECK(SDEngine::FieldToJson(TrackedBool(false)) == nlohmann::json(false));
    TrackedBool read = false;
    REQUIRE(SDEngine::FieldFromJson(nlohmann::json(false), read).has_value());
    CHECK(read.GetRevision() == 0);
    REQUIRE(SDEngine::FieldFromJson(nlohmann::json(true), read).has_value());
    CHECK(read);
    CHECK(read.GetRevision() > before_mark + 1);
    CHECK_FALSE(SDEngine::FieldFromJson(nlohmann::json(1), read).has_value());
}
