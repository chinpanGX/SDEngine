#include "pch.h"
#include "EditorLink/PlayEntityEdits.h"

#include <format>

#include "Core/Log.h"
#include "EditorLink/Protocol/Messages.h"
#include "EditorLink/SceneCommandApplier.h"
#include "Scene/Scene.h"

namespace SDEngine::EditorLink
{
    void ApplyPlayEntityEdit(Scene::Scene& scene, const EditPlayEntity& message, Scene::PlayState state)
    {
        if (state == Scene::PlayState::Stopped)
        {
            return;
        }
        const SceneCommandApplier applier;
        for (const BatchItem& item : message.commands)
        {
            if (item.type != SetFields::TYPE_NAME && item.type != AddComponent::TYPE_NAME &&
                item.type != RemoveComponent::TYPE_NAME)
            {
                LogWarning(std::format("[EditorLink] EditPlayEntity に入れられない命令を捨てた: {}", item.type));
                continue;
            }
            Envelope envelope;
            envelope.kind = MessageKind::Command;
            envelope.type = item.type;
            envelope.body = item.body;
            static_cast<void>(applier.Apply(scene, envelope, ApplyFailureLog::None));
        }
    }
}
