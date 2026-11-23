#include "pch.h"

#include "EditorLink/ViewOptions.h"

namespace SDEngine::EditorLink
{
    void ViewOptions::Apply(const SetViewOptions& message) noexcept
    {
        this->show_grid = message.gizmos.grid;
        this->show_icons = message.gizmos.icons;
        this->show_volume = message.gizmos.volume;
    }
}
