#include "CheckpointSaveSystem.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <utility>

#include "CheckpointSaver.h"
#include "Collectible.h"
#include "Core/Log.h"
#include "Core/TaskVoid.h"
#include "Scene/Entity.h"
#include "Scene/SaveFile.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/Transform.h"

namespace SDEngine::Scene
{
    SDENGINE_SYSTEM(CheckpointSaveSystem, FrameTiming::Simulation, .after = {"CharacterWalkSystem"})

    namespace
    {
        // 失敗は SaveFile がログに出すので、結果を使わない。
        TaskVoid SaveCheckpoint(std::string save_name, CheckpointData progress)
        {
            static_cast<void>(co_await SaveFile::WriteAsync(std::move(save_name), std::move(progress)));
        }
    }

    void CheckpointSaveSystem::Update(SystemContext& context)
    {
        context.scene.ForEach<CheckpointSaver>([&](Entity player) {
            CheckpointSaver& saver = player.Get<CheckpointSaver>();
            auto& collected = saver.progress.collected;
            const Vector3 position = player.Read<Transform>().local_position;
            const uint32_t previous_count = static_cast<uint32_t>(collected.size());
            // Character Controller と、Rigidbody の無い Trigger の組では知らせが出ないので、距離で調べる。
            context.scene.ForEach<Collectible>([&](Entity item) {
                const Vector3& item_position = item.Read<Transform>().local_position;
                const float distance = std::hypot(item_position.x - position.x, item_position.z - position.z);
                const EntityRef reference{item.GetGuid()};
                // Destroy はあとで反映されるので、読み込んだフレームには、前に集めた物がまだ見える。
                if (distance > item.Read<Collectible>().radius || std::ranges::contains(collected, reference))
                {
                    return;
                }
                collected.push_back(reference);
                context.scene.Destroy(reference.guid);
            });
            if (static_cast<uint32_t>(collected.size()) == previous_count)
            {
                return;
            }
            saver.progress.position = position;
            // 書き終わるのを待つと、集めたフレームが止まる。
            SaveCheckpoint(saver.save_name, saver.progress).Forget();
            LogInfo(std::format("Checkpoint: 集めた 数 {}", collected.size()));
        });
    }
}
