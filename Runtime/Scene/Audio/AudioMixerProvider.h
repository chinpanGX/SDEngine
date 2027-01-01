#pragma once

#include <memory>

#include "Asset/AudioMixerFile.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // Scene の層のシステムが、Audio Mixer のアセットを引く入口。Scene はファイルを探す層に依存できないため、
    // 実体は呼び出し側（Runtime.exe の AudioMixerLibrary、テスト）が作ってここに置く。
    // 触るのは、システムを動かすスレッド（メインスレッド）だけ。
    class IAudioMixerProvider
    {
      public:
        virtual ~IAudioMixerProvider() = default;

        // reference は、GUID だけを見る。引けなければ nullptr。一度引けたものも、GUID が表から外れたら nullptr。
        // 中身が変わると、別のポインタを返す。中身が同じあいだは、ヒープを確保しない。
        [[nodiscard]] virtual std::shared_ptr<const Asset::AudioMixerDesc> FindAudioMixer(
            const AssetRef& reference) = 0;
    };

    // nullptr なら、Audio Mixer は引けない。呼び出し側が所有し、外す前に nullptr を入れる。
    void SetAudioMixerProvider(IAudioMixerProvider* provider) noexcept;
    [[nodiscard]] IAudioMixerProvider* GetAudioMixerProvider() noexcept;
}
