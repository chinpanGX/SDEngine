#pragma once

#include <memory>
#include <stop_token>
#include <string>

#include "Core/FrameTiming.h"
#include "Core/Task.h"

namespace SDEngine::Scene
{
    // LoadSceneAsync が返す、裏で読むシーンの 1 件。メインスレッドだけで使う。
    // UnloadSceneAsync も、閉じる 1 件として返す。閉じ終えたら IsDone が真になり、Wait で待てる。
    // 閉じる依頼では、SetSceneActivationAllowed は効かない。
    class SceneLoadOperation
    {
      public:
        // 0〜1。減らない。エンティティを作る前は 0.9 以下。
        [[nodiscard]] float GetProgress() const noexcept;
        // エンティティを作り終えたら真。
        [[nodiscard]] bool IsDone() const noexcept;
        // 読めなかったか、再生が止まった。
        [[nodiscard]] bool IsFailed() const noexcept;
        [[nodiscard]] bool IsSceneActivationAllowed() const noexcept;
        // 既定は真。偽のあいだは、読み終えてもエンティティを作らない。真にした次のフレームの先頭で作る。
        void SetSceneActivationAllowed(bool is_allowed) noexcept;
        // co_await SceneLoadOperation::Wait(operation);
        // 何人でも待てる。読めなければ std::runtime_error、再生が止まれば OperationCanceledException を投げる。
        // 待っているあいだ依頼を残すために、持ち主を値で受ける。
        [[nodiscard]] static Task<void> Wait(std::shared_ptr<SceneLoadOperation> operation,
                                             FrameTiming timing = FrameTiming::Simulation,
                                             std::stop_token stop_token = {});

      private:
        friend class SceneManager;

        void RaiseProgress(float value) noexcept;
        void Complete() noexcept;
        void Fail(std::string message);
        void Cancel() noexcept;

        std::string error;
        float progress = 0.0f;
        bool is_done = false;
        bool is_failed = false;
        bool is_canceled = false;
        bool is_activation_allowed = true;
    };
}
