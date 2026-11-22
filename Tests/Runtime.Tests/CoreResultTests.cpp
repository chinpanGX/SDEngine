#include <cstdint>
#include <expected>
#include <type_traits>

#include <doctest/doctest.h>

#include "Core/Result.h"

namespace
{
    SDEngine::Result<int32_t> Fail()
    {
        return std::unexpected(E_FAIL);
    }

    SDEngine::Result<void> Succeed()
    {
        return {};
    }
}

// Result は std::expected の別名で、失敗の理由は既定で HRESULT（D-ENG-33）。型で決まるので、ビルドの時点で確かめる。
static_assert(std::is_same_v<SDEngine::Result<int32_t>, std::expected<int32_t, HRESULT>>);
static_assert(std::is_same_v<SDEngine::Result<int32_t, float>, std::expected<int32_t, float>>);

TEST_CASE("Result carries the HRESULT of a failure")
{
    const SDEngine::Result<int32_t> result = Fail();

    REQUIRE_FALSE(result.has_value());
    CHECK(result.error() == E_FAIL);
}

TEST_CASE("Result<void> reports success without a value")
{
    CHECK(Succeed().has_value());
}
