#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "Asset/Font/TextLayout.h"
#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"
#include "Scene/Entity.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    struct InputField;
    struct Text;
    struct UiInputFieldDraw;

    // Input Field の字を並べ、ずらす量、選択とカーソルの四角を決めて、Text Component の UiInputFieldDraw に書く。
    // 並べ直すのは、文字、フォント、大きさ、揃えのどれかが変わったときだけ。停止中も動く。
    class UiInputFieldLayoutSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;

      private:
        void UpdateField(Scene& scene, Entity entity, bool shows_caret, float unscaled_delta_seconds);
        // 文字が前と違えば真。
        bool UpdateLayout(UiInputFieldDraw& draw, const InputField& field, const Text& text, Vector2 size);

        Asset::TextLayouter layouter;
        // 毎フレーム確保しないように、使い回す。
        std::vector<Guid> changed;
        std::vector<uint32_t> boundaries;
        std::string masked;
    };
}
