#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Core/Reflection/ValueTypes.h"
#include "EditorLink/Protocol/Envelope.h"

namespace SDEngine::Scene
{
    class AudioOutput;
}

namespace SDEngine::EditorLink
{
    // エディタの Audio Mixer のパネルへ、グループごとの鳴っている大きさを送る。メインスレッドだけで使う。
    // 購読があるあいだだけ送る。パネルを閉じているときに、通信を使わないため。
    class AudioMeterService
    {
      public:
        using Clock = std::chrono::steady_clock;
        using SendFunction = std::function<void(const Envelope&)>;
        // 送る間隔の下限。表示には足り、128 個のグループでも通信が詰まらない。
        static constexpr std::chrono::milliseconds MIN_INTERVAL{100};

        // output は、呼ぶ側が持ち続ける。
        AudioMeterService(SendFunction send, Scene::AudioOutput& output);

        // SubscribeAudioMeters なら処理して true。ほかは何もせず false。
        // 空の GUID は、購読を止める。GUID を読めなければ、警告を出して購読を止める。
        bool HandleMessage(const Envelope& envelope);

        // フレームの終わり（AudioOutput::Advance のあと）に毎回呼ぶ。購読のあとの初めの 1 回は、すぐに送る。
        // その Audio Mixer を使っていなければ、空の並びを 1 回だけ送る。
        void Update(Clock::time_point now);

      private:
        struct Subscription
        {
            std::string guid_text;
            AssetRef reference;
        };

        // file_ids と peaks を書き直す。その Audio Mixer を使っていなければ、2 つを空にして偽。
        // AudioEngine が無いときは、作らずに偽を返す。
        bool TakePeaks();

        SendFunction send;
        Scene::AudioOutput* output;
        std::optional<Subscription> subscription;
        std::optional<Clock::time_point> last_sent;
        // 空の並びを送ったあと。続けては送らない。
        bool is_empty_sent = false;
        // 送るたびに確保し直さないための入れ物。
        std::vector<int64_t> file_ids;
        std::vector<float> peaks;
    };
}
