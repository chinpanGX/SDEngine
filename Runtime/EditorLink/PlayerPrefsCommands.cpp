#include "pch.h"
#include "EditorLink/PlayerPrefsCommands.h"

#include "EditorLink/Protocol/Messages.h"
#include "Scene/PlayerPrefs.h"

namespace SDEngine::EditorLink
{
    void HandlePlayerPrefsMessage(const Envelope& envelope)
    {
        if (envelope.kind == MessageKind::Command && envelope.type == ClearPlayerPrefs::TYPE_NAME)
        {
            Scene::ClearAllPlayerPrefs();
        }
    }
}
