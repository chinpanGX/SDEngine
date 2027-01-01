#include "pch.h"
#include "Scene/SceneLoadOperation.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include "Core/Async.h"
#include "Core/OperationCanceledException.h"

namespace SDEngine::Scene
{
    float SceneLoadOperation::GetProgress() const noexcept
    {
        return this->progress;
    }

    bool SceneLoadOperation::IsDone() const noexcept
    {
        return this->is_done;
    }

    bool SceneLoadOperation::IsFailed() const noexcept
    {
        return this->is_failed;
    }

    bool SceneLoadOperation::IsSceneActivationAllowed() const noexcept
    {
        return this->is_activation_allowed;
    }

    void SceneLoadOperation::SetSceneActivationAllowed(bool is_allowed) noexcept
    {
        this->is_activation_allowed = is_allowed;
    }

    Task<void> SceneLoadOperation::Wait(std::shared_ptr<SceneLoadOperation> operation, FrameTiming timing,
                                        std::stop_token stop_token)
    {
        // シーンはフレームの先頭で作るので、段階ごとに見れば、作ったフレームのうちに再開できる。
        while (!operation->is_done)
        {
            if (operation->is_canceled)
            {
                throw OperationCanceledException();
            }
            if (operation->is_failed)
            {
                throw std::runtime_error(operation->error);
            }
            co_await Async::NextFrame(timing, stop_token);
        }
    }

    void SceneLoadOperation::RaiseProgress(float value) noexcept
    {
        this->progress = std::max(this->progress, value);
    }

    void SceneLoadOperation::Complete() noexcept
    {
        this->progress = 1.0f;
        this->is_done = true;
    }

    void SceneLoadOperation::Fail(std::string message)
    {
        this->error = std::move(message);
        this->is_failed = true;
    }

    void SceneLoadOperation::Cancel() noexcept
    {
        this->is_failed = true;
        this->is_canceled = true;
    }
}
