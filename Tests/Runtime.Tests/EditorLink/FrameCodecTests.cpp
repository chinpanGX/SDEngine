#include <cstdint>
#include <cstring>
#include <ranges>
#include <span>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "EditorLink/Protocol/FrameCodec.h"

namespace
{
    std::vector<uint8_t> HeaderOnly(uint32_t length)
    {
        std::vector<uint8_t> bytes(4);
        std::memcpy(bytes.data(), &length, 4);
        return bytes;
    }
}

TEST_CASE("a frame delivered one byte at a time is decoded once complete")
{
    const std::vector<uint8_t> bytes =
        SDEngine::EditorLink::FrameWriter::Encode(R"({"kind":"evt","type":"Bye","body":{}})");
    SDEngine::EditorLink::FrameReader reader;
    uint32_t frames = 0;
    for (const auto& [index, byte] : std::views::enumerate(bytes))
    {
        auto result = reader.Feed(std::span<const uint8_t>(bytes).subspan(static_cast<uint32_t>(index), 1));
        REQUIRE(result.has_value());
        frames += static_cast<uint32_t>(result->size());
    }
    CHECK(frames == 1);
}

TEST_CASE("the length is a little endian uint32 of the body bytes, and the body is the UTF-8 JSON")
{
    const std::string json = R"({"a":"日本語"})";
    const std::vector<uint8_t> bytes = SDEngine::EditorLink::FrameWriter::Encode(json);
    REQUIRE(bytes.size() == 4 + json.size());
    CHECK(bytes[0] == json.size());
    CHECK(bytes[1] == 0);
    CHECK(bytes[2] == 0);
    CHECK(bytes[3] == 0);
    CHECK(std::string(bytes.begin() + 4, bytes.end()) == json);
}

TEST_CASE("several frames in one receive are all returned, in order, and a partial one waits")
{
    std::vector<uint8_t> bytes = SDEngine::EditorLink::FrameWriter::Encode("{\"n\":1}");
    const std::vector<uint8_t> second = SDEngine::EditorLink::FrameWriter::Encode("{\"n\":2}");
    const std::vector<uint8_t> third = SDEngine::EditorLink::FrameWriter::Encode("{\"n\":3}");
    bytes.insert(bytes.end(), second.begin(), second.end());
    bytes.insert(bytes.end(), third.begin(), third.begin() + 5);

    SDEngine::EditorLink::FrameReader reader;
    auto first_result = reader.Feed(bytes);
    REQUIRE(first_result.has_value());
    REQUIRE(first_result->size() == 2);
    CHECK((*first_result)[0] == "{\"n\":1}");
    CHECK((*first_result)[1] == "{\"n\":2}");

    auto rest = reader.Feed(std::span<const uint8_t>(third).subspan(5));
    REQUIRE(rest.has_value());
    REQUIRE(rest->size() == 1);
    CHECK((*rest)[0] == "{\"n\":3}");
}

TEST_CASE("a zero length or an oversized frame is an error")
{
    {
        SDEngine::EditorLink::FrameReader reader;
        const auto result = reader.Feed(HeaderOnly(0));
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error() == SDEngine::EditorLink::FrameError::ZeroLength);
    }
    {
        SDEngine::EditorLink::FrameReader reader;
        const auto result = reader.Feed(HeaderOnly(SDEngine::EditorLink::MAX_FRAME_BODY_BYTES + 1));
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error() == SDEngine::EditorLink::FrameError::TooLarge);
    }
    {
        // 上限ちょうどは、本文が届くのを待つだけで、エラーにしない。
        SDEngine::EditorLink::FrameReader reader;
        const auto result = reader.Feed(HeaderOnly(SDEngine::EditorLink::MAX_FRAME_BODY_BYTES));
        REQUIRE(result.has_value());
        CHECK(result->empty());
    }
}

TEST_CASE("a body with a BOM is an error")
{
    std::vector<uint8_t> bytes = HeaderOnly(5);
    bytes.insert(bytes.end(), {0xEF, 0xBB, 0xBF, '{', '}'});
    SDEngine::EditorLink::FrameReader reader;
    const auto result = reader.Feed(bytes);
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error() == SDEngine::EditorLink::FrameError::BomPresent);
}

TEST_CASE("after an error the reader keeps returning the same error")
{
    SDEngine::EditorLink::FrameReader reader;
    REQUIRE_FALSE(reader.Feed(HeaderOnly(0)).has_value());
    const std::vector<uint8_t> good = SDEngine::EditorLink::FrameWriter::Encode("{}");
    const auto result = reader.Feed(good);
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error() == SDEngine::EditorLink::FrameError::ZeroLength);
}
