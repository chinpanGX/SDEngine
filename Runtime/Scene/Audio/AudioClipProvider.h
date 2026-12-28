#pragma once

#include <cstdint>
#include <memory>
#include <string_view>

#include "Audio/AudioClipData.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    enum class AudioClipState : uint8_t
    {
        Loading,
        Ready,
        Failed,
    };

    // 参照の先に音が無いときの、失敗の理由。
    inline constexpr std::string_view AUDIO_CLIP_NOT_FOUND = "音が見つからない";

    struct AudioClipLookup
    {
        AudioClipState state = AudioClipState::Failed;
        // Ready のときだけ入る。
        std::shared_ptr<const Audio::AudioClipData> clip;
        // Failed の理由。文字列リテラルだけを指すので、寿命は切れない。Ready と Loading では空。
        std::string_view error;
    };

    // Scene の層のシステムとスクリプトが、音のアセットを引く入口。Scene はファイルの読み込みを持つ層に
    // 依存できないため、実体は呼び出し側（Runtime.exe の AudioClipLibrary、テスト）が作ってここに置く。
    // 触るのは、システムを動かすスレッド（メインスレッド）だけ。
    class IAudioClipProvider
    {
      public:
        virtual ~IAudioClipProvider() = default;

        // 初めて引いた音は、読み始めて Loading を返す。読み終わるまで、フレームごとに引き直す。
        // 2 回目からは、ヒープを確保しない。同じ参照には、同じ clip を返す。
        [[nodiscard]] virtual AudioClipLookup Find(const AssetRef& reference) = 0;
    };

    // nullptr なら、音は引けない。呼び出し側が所有し、外す前に nullptr を入れる。
    void SetAudioClipProvider(IAudioClipProvider* provider) noexcept;
    [[nodiscard]] IAudioClipProvider* GetAudioClipProvider() noexcept;
}
