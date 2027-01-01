#pragma once

namespace SDEngine::Scene
{
    // 近づくと集められる物の見本。集めるのは CheckpointSaveSystem。
    struct Collectible
    {
        // 集められる水平の距離（m）。
        float radius = 0.75f;
    };
}
