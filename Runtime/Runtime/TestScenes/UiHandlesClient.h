#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include <imgui.h>

#include "Core/Guid.h"
#include "EditorLink/UiHandles.h"
#include "RenderPipeline/EditorOverlay/EditorOverlay.h"
#include "RenderPipeline/RenderScene.h"
#include "Scene/Scene.h"

namespace SDEngine::TestScenes
{
    // 画像テストで、Scene View と同じ UI の枠とつまみを描く。入力は渡さない。
    class UiHandlesClient final : public RenderPipeline::IImGuiClient
    {
      public:
        UiHandlesClient(Scene::Scene& scene, const std::vector<Guid>& selection) : scene(scene), selection(selection)
        {
        }

        void BeforeFrame(uint32_t, uint32_t) override
        {
        }

        void Draw(const RenderPipeline::RenderScene& render_scene, uint32_t width, uint32_t height) override
        {
            if (!render_scene.camera)
            {
                return;
            }
            EditorLink::DrawUiOverlay(*ImGui::GetBackgroundDrawList(), this->scene, this->selection,
                                      this->selection.size() == 1 ? std::optional<Guid>(this->selection.front())
                                                                  : std::nullopt,
                                      render_scene.camera->camera, width, height);
        }

      private:
        Scene::Scene& scene;
        const std::vector<Guid>& selection;
    };

    // 枠とつまみを描くもの。要るときだけ、最初の 1 回に作る。要らなければ nullptr。
    [[nodiscard]] inline RenderPipeline::IImGuiClient* GetUiHandlesClient(
        std::unique_ptr<RenderPipeline::IImGuiClient>& client, bool enabled, Scene::Scene& scene,
        const std::vector<Guid>& selection)
    {
        if (enabled && !client)
        {
            client = std::make_unique<UiHandlesClient>(scene, selection);
        }
        return client.get();
    }
}
