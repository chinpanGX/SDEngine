#include "pch.h"

#include "RenderPipeline/EditorOverlay/IconRenderer.h"

#include <cfloat>
#include <cmath>

#include <imgui.h>

#include "Core/Log.h"
#include "Core/StringConversion.h"
#include "RenderPipeline/EditorOverlay/EditorOverlayColors.h"
#include "RenderPipeline/ImGui/ImGuiRenderer.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        // Material Symbols Outlined のコードポイント: lightbulb、videocam、tune（Volume の設定を表す）。
        constexpr uint32_t LIGHT_CODEPOINT = 0xE0F0;
        constexpr uint32_t CAMERA_CODEPOINT = 0xE04B;
        constexpr uint32_t VOLUME_CODEPOINT = 0xE429;
        // volume_up と hearing。
        constexpr uint32_t AUDIO_SOURCE_CODEPOINT = 0xE050;
        constexpr uint32_t AUDIO_LISTENER_CODEPOINT = 0xE023;

        // 視点からこれより近い点（ビュー空間の奥行き）は描かない。
        constexpr float MIN_DEPTH = 1e-4f;
    }

    std::filesystem::path GetIconFontPath()
    {
        std::wstring path(260, L'\0');
        for (;;)
        {
            const DWORD size = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
            if (size == 0)
            {
                return {};
            }
            if (size < path.size())
            {
                path.resize(size);
                return std::filesystem::path(path).parent_path() / "Fonts" / "MaterialSymbolsOutlined.ttf";
            }
            path.resize(path.size() * 2);
        }
    }

    IconRenderer::IconRenderer(ImGuiRenderer& imgui_, const std::filesystem::path& font_path) : imgui(imgui_)
    {
        std::error_code error;
        if (!std::filesystem::exists(font_path, error))
        {
            LogWarning(
                std::format("アイコンのフォントが無い（字形の代わりに四角を描く）: {}", ToUtf8(font_path.wstring())));
            return;
        }
        ImGui::SetCurrentContext(this->imgui.GetContext());
        const std::string utf8_path = ToUtf8(font_path.wstring());
        this->font = ImGui::GetIO().Fonts->AddFontFromFileTTF(utf8_path.c_str(), ICON_SIZE);
        if (this->font == nullptr)
        {
            LogWarning(std::format("アイコンのフォントを読めない（字形の代わりに四角を描く）: {}", utf8_path));
        }
    }

    uint32_t IconRenderer::GetCodepoint(OverlayIconKind kind) noexcept
    {
        switch (kind)
        {
        case OverlayIconKind::Light:
            return LIGHT_CODEPOINT;
        case OverlayIconKind::Camera:
            return CAMERA_CODEPOINT;
        case OverlayIconKind::AudioSource:
            return AUDIO_SOURCE_CODEPOINT;
        case OverlayIconKind::AudioListener:
            return AUDIO_LISTENER_CODEPOINT;
        case OverlayIconKind::Volume:
            break;
        }
        return VOLUME_CODEPOINT;
    }

    std::string_view IconRenderer::GetGlyph(OverlayIconKind kind) noexcept
    {
        switch (kind)
        {
        case OverlayIconKind::Light:
            return "\xEE\x83\xB0";
        case OverlayIconKind::Camera:
            return "\xEE\x81\x8B";
        case OverlayIconKind::AudioSource:
            return "\xEE\x81\x90";
        case OverlayIconKind::AudioListener:
            return "\xEE\x80\xA3";
        case OverlayIconKind::Volume:
            break;
        }
        return "\xEE\x90\xA9";
    }

    bool IconRenderer::HasGlyph(OverlayIconKind kind) const
    {
        if (this->font == nullptr)
        {
            return false;
        }
        ImGui::SetCurrentContext(this->imgui.GetContext());
        return this->font->IsGlyphInFont(static_cast<ImWchar>(GetCodepoint(kind)));
    }

    bool IconRenderer::ProjectToScreen(const RenderScene& scene, const Float3& world, uint32_t width, uint32_t height,
                                       float& screen_x, float& screen_y)
    {
        if (!scene.camera || width == 0 || height == 0)
        {
            return false;
        }
        const float aspect = static_cast<float>(width) / static_cast<float>(height);
        const Matrix4x4 view_projection = scene.camera->camera.GetViewProjectionMatrix(aspect);
        const auto& m = view_projection.m;
        // 行ベクトル: clip = (world, 1) * ViewProj。
        const float clip_x = world.x * m[0][0] + world.y * m[1][0] + world.z * m[2][0] + m[3][0];
        const float clip_y = world.x * m[0][1] + world.y * m[1][1] + world.z * m[2][1] + m[3][1];
        const float clip_w = world.x * m[0][3] + world.y * m[1][3] + world.z * m[2][3] + m[3][3];
        if (clip_w <= MIN_DEPTH)
        {
            return false;
        }
        screen_x = (clip_x / clip_w * 0.5f + 0.5f) * static_cast<float>(width);
        screen_y = (0.5f - clip_y / clip_w * 0.5f) * static_cast<float>(height);
        return true;
    }

    uint32_t IconRenderer::Draw(const RenderScene& scene, uint32_t width, uint32_t height) const
    {
        if (!scene.camera)
        {
            return 0;
        }
        ImGui::SetCurrentContext(this->imgui.GetContext());
        ImDrawList* draw_list = ImGui::GetBackgroundDrawList();
        const ImU32 color = IM_COL32(ICON_COLOR.r, ICON_COLOR.g, ICON_COLOR.b, ICON_COLOR.a);
        const ImU32 shadow = IM_COL32(0, 0, 0, 160);
        uint32_t count = 0;
        const auto draw = [&](OverlayIconKind kind, const Float3& position) {
            float x = 0.0f;
            float y = 0.0f;
            if (!ProjectToScreen(scene, position, width, height, x, y))
            {
                return;
            }
            if (this->font != nullptr)
            {
                const std::string_view glyph = GetGlyph(kind);
                const char* begin = glyph.data();
                const char* end = glyph.data() + glyph.size();
                const ImVec2 size = this->font->CalcTextSizeA(ICON_SIZE, FLT_MAX, 0.0f, begin, end);
                const ImVec2 origin(std::round(x - size.x * 0.5f), std::round(y - size.y * 0.5f));
                draw_list->AddText(this->font, ICON_SIZE, ImVec2(origin.x + 1.0f, origin.y + 1.0f), shadow, begin, end);
                draw_list->AddText(this->font, ICON_SIZE, origin, color, begin, end);
            }
            else
            {
                const float half = ICON_SIZE * 0.25f;
                draw_list->AddRectFilled(ImVec2(x - half, y - half), ImVec2(x + half, y + half), color);
            }
            ++count;
        };
        for (const RenderLight& light : scene.lights)
        {
            draw(OverlayIconKind::Light, light.position);
        }
        for (const RenderCameraEntry& entry : scene.cameras)
        {
            draw(OverlayIconKind::Camera, entry.position);
        }
        for (const VolumeInput& volume : scene.volumes)
        {
            draw(OverlayIconKind::Volume,
                 {volume.local_to_world.m[3][0], volume.local_to_world.m[3][1], volume.local_to_world.m[3][2]});
        }
        // 同じ位置にある別のエンティティのアイコンは、ずらさずに重ねる。ID バッファと同じ順に描く。
        for (const RenderAudioIcon& icon : scene.audio_icons)
        {
            draw(icon.kind == RenderAudioIconKind::Source ? OverlayIconKind::AudioSource
                                                          : OverlayIconKind::AudioListener,
                 icon.position);
        }
        return count;
    }
}
