#include "CheckpointLoadSystem.h"

#include <format>
#include <utility>

#include "CheckpointSaver.h"
#include "Core/Log.h"
#include "Scene/Entity.h"
#include "Scene/SaveFile.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/Transform.h"

namespace SDEngine::Scene
{
    // Character Controller の体は、初めての物理の刻みで Transform の位置に作られる。それより前に位置を戻す。
    SDENGINE_SYSTEM(CheckpointLoadSystem, FrameTiming::Initialization)

    void CheckpointLoadSystem::Update(SystemContext& context)
    {
        context.scene.ForEach<CheckpointSaver>([&](Entity entity) {
            if (entity.Read<CheckpointSaver>().is_loaded)
            {
                return;
            }
            CheckpointSaver& saver = entity.Get<CheckpointSaver>();
            saver.is_loaded = true;
            auto save = SaveFile::Read<CheckpointData>(saver.save_name);
            if (!save)
            {
                LogInfo("Checkpoint: 初めから始める");
                return;
            }
            saver.progress = std::move(save->value);
            const Vector3& position = saver.progress.position;
            entity.Get<Transform>().local_position = position;
            for (const EntityRef& item : saver.progress.collected)
            {
                // シーンから無くなった物は、消す相手が無い。
                if (context.scene.FindEntity(item.guid))
                {
                    context.scene.Destroy(item.guid);
                }
            }
            LogInfo(std::format("Checkpoint: 続きから始める 位置 ({:.3f}, {:.3f}, {:.3f}) 数 {}", position.x,
                                position.y, position.z, saver.progress.collected.size()));
        });
    }
}
