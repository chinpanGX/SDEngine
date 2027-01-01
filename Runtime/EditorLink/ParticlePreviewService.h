#pragma once

#include <chrono>
#include <functional>
#include <optional>
#include <span>

#include "Core/Guid.h"
#include "EditorLink/Protocol/Envelope.h"
#include "Scene/Particles/ParticlePreview.h"

namespace SDEngine::EditorLink
{
    // エディタの試し再生の小さな窓と、ランタイムの ParticlePreview をつなぐ。メインスレッドだけで使う。
    // 命令を ParticlePreview に渡し、状態をエディタへ送る。
    class ParticlePreviewService
    {
      public:
        using Clock = std::chrono::steady_clock;
        using SendFunction = std::function<void(const Envelope&)>;
        // 時刻だけが変わったときに送る間隔の下限。表示には足り、通信が詰まらない。
        static constexpr std::chrono::milliseconds MIN_INTERVAL{100};

        explicit ParticlePreviewService(SendFunction send);

        // 自分の命令なら処理して true。読めない本文と、知らない action は、警告を出して true。
        bool HandleMessage(const Envelope& envelope);

        // 毎フレーム、SystemRunner::Run の前に呼ぶ。
        // fixed_delta_seconds があれば、now から求めた経過時間の代わりに使う（撮影のとき）。
        // 組があるか、状態、速さが変わったらすぐ送る。時刻だけなら、MIN_INTERVAL に 1 回まで送る。
        void Update(Scene::Scene& scene, std::span<const Guid> selection, bool is_stopped, Clock::time_point now,
                    std::optional<float> fixed_delta_seconds = std::nullopt);

      private:
        struct State
        {
            bool is_active = false;
            Scene::ParticlePlayState play_state = Scene::ParticlePlayState::Stopped;
            float speed = 1.0f;
            bool operator==(const State&) const = default;
        };

        SendFunction send;
        Scene::ParticlePreview preview;
        std::optional<Clock::time_point> last_update;
        std::optional<Clock::time_point> last_sent;
        // 前に送った値。エディタの初めの表示（窓なし、速さ 1）と同じ値で始める。
        State sent_state;
        float sent_time = 0.0f;
    };
}
