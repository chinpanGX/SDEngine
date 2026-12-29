#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "Asset/Font/TextLayout.h"
#include "Core/Guid.h"
#include "Core/Input.h"
#include "Core/Reflection/ValueTypes.h"
#include "Core/TextBoundary.h"
#include "Scene/Entity.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    struct InputField;
    struct Text;
    struct UiInputFieldDraw;

    // Input Field の字を並べ、ずらす量、選択とカーソルの四角を決めて、Text Component の UiInputFieldDraw に書く。
    // 変換中の文字は、カーソルの所に下線つきで並べる。入力中は、候補の窓を出す位置も窓に頼む。
    // 並べ直すのは、文字、フォント、大きさ、揃えのどれかが変わったときだけ。停止中も動く。
    class UiInputFieldLayoutSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;

      private:
        // request は、窓に頼むカーソルの位置の書き先。入力が渡されないフレームは nullptr。
        void UpdateField(Scene& scene, Entity entity, bool shows_caret, float unscaled_delta_seconds,
                         TextInputRequest* request);
        // 並べる文字が前と違えば真。composition が空でなければ、文字の replaced の範囲を composition に替えて並べる。
        bool UpdateLayout(UiInputFieldDraw& draw, const InputField& field, const Text& text, Vector2 size,
                          std::string_view composition, TextRange replaced);

        Asset::TextLayouter layouter;
        // 毎フレーム確保しないように、使い回す。
        std::vector<Guid> changed;
        std::vector<uint32_t> boundaries;
        std::string masked;
        // 変換中の文字をつないだ、並べる文字。
        std::string composed;
    };
}
