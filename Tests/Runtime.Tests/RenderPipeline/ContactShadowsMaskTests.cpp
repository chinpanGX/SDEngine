#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/ImageFile.h"
#include "Common/ChildProcess.h"
#include "Common/TestFiles.h"
#include "Common/Tolerances.h"

namespace
{
    // test_contact_shadows.scene と同じ値。カメラは (0, 1, -4.5) から 12° 下を向き、縦の視野角 30°、640×360。
    constexpr uint32_t WIDTH = 640;
    constexpr uint32_t HEIGHT = 360;
    constexpr float CAMERA_Y = 1.0f;
    constexpr float CAMERA_Z = -4.5f;
    constexpr float PITCH_RADIANS = 12.0f * 3.14159265f / 180.0f;
    constexpr float TAN_HALF_FOV = 0.26794919f; // tan(15°)
    // 箱は一辺 0.4 m で、中心の x が -1、0、1（z = 0、底面は y = 0）。
    constexpr std::array<float, 3> BOX_CENTERS_X = {-1.0f, 0.0f, 1.0f};
    constexpr float BOX_HALF = 0.2f;
    constexpr float BOX_HEIGHT = 0.4f;
    // 受け入れ条件の接地部: 箱の底面の縁から 0.1 m 以内の床。
    constexpr float CONTACT_DISTANCE = 0.1f;

    enum class PixelClass
    {
        Contact,
        Outside,
    };

    // 光線と軸に沿った箱の交差。当たれば入る距離を返す。
    float IntersectBox(const std::array<float, 3>& origin, const std::array<float, 3>& direction, float center_x)
    {
        const std::array<float, 3> low = {center_x - BOX_HALF, 0.0f, -BOX_HALF};
        const std::array<float, 3> high = {center_x + BOX_HALF, BOX_HEIGHT, BOX_HALF};
        float near_t = 0.0f;
        float far_t = std::numeric_limits<float>::max();
        for (size_t axis = 0; axis < 3; ++axis)
        {
            const float inverse = 1.0f / direction[axis];
            float t0 = (low[axis] - origin[axis]) * inverse;
            float t1 = (high[axis] - origin[axis]) * inverse;
            if (t0 > t1)
            {
                std::swap(t0, t1);
            }
            near_t = std::max(near_t, t0);
            far_t = std::min(far_t, t1);
        }
        return near_t <= far_t ? near_t : std::numeric_limits<float>::max();
    }

    // 画素の中心を通る光線で、床（y = 0）が見えていて、箱の底面の縁から CONTACT_DISTANCE 以内なら Contact。
    // 深度バッファの代わりに、既知のカメラと箱から床の位置を求める（深度から復元するのと同じ位置）。
    PixelClass Classify(uint32_t x, uint32_t y)
    {
        const float ndc_x = (static_cast<float>(x) + 0.5f) / WIDTH * 2.0f - 1.0f;
        const float ndc_y = 1.0f - (static_cast<float>(y) + 0.5f) / HEIGHT * 2.0f;
        const float view_x = ndc_x * TAN_HALF_FOV * WIDTH / HEIGHT;
        const float view_y = ndc_y * TAN_HALF_FOV;
        // x 軸まわりに PITCH だけ下を向ける（Unity の左手系。前は +z）。
        const float cosine = std::cos(PITCH_RADIANS);
        const float sine = std::sin(PITCH_RADIANS);
        const std::array<float, 3> direction = {view_x, view_y * cosine - sine, view_y * sine + cosine};
        const std::array<float, 3> origin = {0.0f, CAMERA_Y, CAMERA_Z};
        if (direction[1] >= 0.0f)
        {
            return PixelClass::Outside;
        }
        const float floor_t = -origin[1] / direction[1];
        float nearest_distance = std::numeric_limits<float>::max();
        for (const float center_x : BOX_CENTERS_X)
        {
            if (IntersectBox(origin, direction, center_x) < floor_t)
            {
                return PixelClass::Outside;
            }
            const float floor_x = origin[0] + direction[0] * floor_t;
            const float floor_z = origin[2] + direction[2] * floor_t;
            const float dx = std::max(std::abs(floor_x - center_x) - BOX_HALF, 0.0f);
            const float dz = std::max(std::abs(floor_z) - BOX_HALF, 0.0f);
            nearest_distance = std::min(nearest_distance, std::sqrt(dx * dx + dz * dz));
        }
        return nearest_distance <= CONTACT_DISTANCE ? PixelClass::Contact : PixelClass::Outside;
    }

    float Luminance(const uint8_t* pixel)
    {
        return 0.2126f * pixel[0] + 0.7152f * pixel[1] + 0.0722f * pixel[2];
    }

    SDEngine::Asset::LoadedImage Render(const std::vector<std::string>& extra_arguments,
                                        const std::filesystem::path& png_path)
    {
        using namespace SDEngine;
        std::vector<std::string> arguments = {"--scene",         "test_contact_shadows", "--capture",
                                              png_path.string(), "--debug-layer",        "--gpu-validation"};
        arguments.insert(arguments.end(), extra_arguments.begin(), extra_arguments.end());
        const auto result = Tests::RunChildProcess(Tests::RuntimeExePath(), arguments);
        INFO(result.output);
        REQUIRE(result.exit_code == 0);
        auto image = Asset::LoadImagePng(png_path);
        REQUIRE(image.has_value());
        REQUIRE(image->width == WIDTH);
        REQUIRE(image->height == HEIGHT);
        return std::move(*image);
    }
}

// Contact Shadows (b)。test_contact_shadows を Contact Shadows 入と切で描いて読み戻す。切は、シーンの Global
// Volume の Profile（Contact Shadows だけを持つ）を外した複製を --scene-file で描く。マスクは、床（y =
// 0）の画素のうち、 箱の底面の縁から 0.1 m 以内のもの。マスクの中の平均輝度が 入 <
// 切、マスクの外の差が画像テストの行の範囲内。
TEST_CASE("contact shadows darken only the contact mask")
{
    using namespace SDEngine;
    REQUIRE_MESSAGE(std::filesystem::exists(Tests::RuntimeExePath()),
                    "Runtime.exe がまだビルドされていない: " << Tests::RuntimeExePath().string());
    const std::filesystem::path root = Tests::FindRepositoryRoot();
    const std::filesystem::path directory = Tests::MakeTemporaryDirectory();

    std::string scene_text = Tests::ReadAllBytes(root / "Tests" / "Scenes" / "test_contact_shadows.scene");
    const std::string profile_line = "m_Profile: \"Tests/Scenes/test_contact_shadows.volumeprofile\"";
    const size_t profile_at = scene_text.find(profile_line);
    REQUIRE(profile_at != std::string::npos);
    scene_text.replace(profile_at, profile_line.size(), "m_Profile: \"\"");
    const std::filesystem::path off_scene = directory / "test_contact_shadows_off.scene";
    {
        std::ofstream stream(off_scene, std::ios::binary);
        stream << scene_text;
    }

    const auto on = Render({}, directory / "on.png");
    const auto off = Render({"--scene-file", off_scene.string()}, directory / "off.png");

    double contact_on = 0.0;
    double contact_off = 0.0;
    uint32_t contact_count = 0;
    double outside_error_sum = 0.0;
    int outside_error_max = 0;
    uint32_t outside_count = 0;
    for (uint32_t y = 0; y < HEIGHT; ++y)
    {
        for (uint32_t x = 0; x < WIDTH; ++x)
        {
            const size_t offset = (static_cast<size_t>(y) * WIDTH + x) * 4;
            if (Classify(x, y) == PixelClass::Contact)
            {
                contact_on += Luminance(&on.pixels[offset]);
                contact_off += Luminance(&off.pixels[offset]);
                ++contact_count;
                continue;
            }
            for (size_t channel = 0; channel < 3; ++channel)
            {
                const int error = std::abs(static_cast<int>(on.pixels[offset + channel]) -
                                           static_cast<int>(off.pixels[offset + channel]));
                outside_error_sum += error;
                outside_error_max = std::max(outside_error_max, error);
            }
            ++outside_count;
        }
    }
    REQUIRE(contact_count > 0);
    REQUIRE(outside_count > 0);
    contact_on /= contact_count;
    contact_off /= contact_count;
    const double outside_mean = outside_error_sum / (outside_count * 3.0);
    MESSAGE("接地部の画素: " << contact_count << "、平均輝度 入: " << contact_on << "、切: " << contact_off);
    MESSAGE("接地部の外の差 平均: " << outside_mean << "、最大: " << outside_error_max);
    CHECK(contact_on < contact_off);
    CHECK(outside_mean <= Tests::GetTolerance("image_test.mean_absolute_error"));
    CHECK(outside_error_max <= Tests::GetTolerance("image_test.max_error"));
}
