#include "pch.h"
#include "Scene/SceneHolder.h"

#include "Core/Assert.h"

namespace SDEngine::Scene
{
    SceneHolder::SceneHolder(std::unique_ptr<Scene> initial) : scene(std::move(initial))
    {
        Check(this->scene != nullptr, "SceneHolder に null の Scene を渡した");
    }

    Scene& SceneHolder::Get() noexcept
    {
        return *this->scene;
    }

    void SceneHolder::Replace(std::unique_ptr<Scene> replacement)
    {
        Check(replacement != nullptr, "SceneHolder::Replace に null の Scene を渡した");
        this->scene = std::move(replacement);
        ++this->replace_count;
    }

    uint32_t SceneHolder::GetReplaceCount() const noexcept
    {
        return this->replace_count;
    }
}
