#include "Runtime/PhysicsMaterialLibrary.h"

#include <algorithm>
#include <format>
#include <span>

#include "Asset/PhysicsMaterialFile.h"
#include "Core/Log.h"

namespace SDEngine
{
    PhysicsMaterialLibrary::PhysicsMaterialLibrary(const Asset::AssetRegistry& registry_,
                                                   std::filesystem::path project_root_)
        : registry(registry_), project_root(std::move(project_root_))
    {
        Scene::SetPhysicsMaterialProvider(this);
    }

    PhysicsMaterialLibrary::~PhysicsMaterialLibrary()
    {
        if (Scene::GetPhysicsMaterialProvider() == this)
        {
            Scene::SetPhysicsMaterialProvider(nullptr);
        }
    }

    Result<void> PhysicsMaterialLibrary::StartWatching()
    {
        auto created = FileWatcher::Create(this->project_root / "Assets");
        if (!created)
        {
            return std::unexpected(created.error());
        }
        this->watcher = std::move(*created);
        return {};
    }

    bool PhysicsMaterialLibrary::Update()
    {
        this->changed_keys.clear();
        if (this->watcher)
        {
            // 消えた知らせは使わない。移している途中で、既定の値に落ちるため。
            for (const std::string& path : this->watcher->TakeChangedPaths())
            {
                this->changed_keys.push_back(NormalizePathKey(path));
            }
        }
        bool is_changed = false;
        for (auto& [guid, entry] : this->entries)
        {
            const bool is_file_changed =
                std::ranges::find(this->changed_keys, entry.path_key) != this->changed_keys.end();
            is_changed = this->Refresh(entry, is_file_changed) || is_changed;
        }
        if (is_changed)
        {
            ++this->revision;
        }
        return is_changed;
    }

    Physics::SurfaceMaterial PhysicsMaterialLibrary::Find(const AssetRef& material)
    {
        if (material.guid == Guid{})
        {
            return {};
        }
        const auto [found, is_new] = this->entries.try_emplace(material.guid);
        if (is_new)
        {
            found->second.guid = Asset::AssetGuid(material.guid);
            static_cast<void>(this->Refresh(found->second, false));
            if (found->second.registry_path.empty())
            {
                LogWarning("Physics",
                           std::format("Physics Material を引けない（既定の値で動く）: {}", material.guid.ToString()));
                found->second.is_warned = true;
            }
        }
        return found->second.value;
    }

    uint64_t PhysicsMaterialLibrary::GetRevision() const noexcept
    {
        return this->revision;
    }

    bool PhysicsMaterialLibrary::Refresh(Entry& entry, bool force_load)
    {
        const auto path = this->registry.FindPath(entry.guid);
        if (!path)
        {
            if (entry.registry_path.empty())
            {
                return false;
            }
            // .meta ごと消えた。引けない参照と同じにする。
            LogWarning("Physics", std::format("Physics Material が GUID の表から消えた（既定の値で動く）: {}",
                                              entry.registry_path));
            entry.is_warned = true;
            entry.registry_path.clear();
            entry.path_key.clear();
            const bool is_changed = entry.value != Physics::SurfaceMaterial{};
            entry.value = {};
            return is_changed;
        }
        if (*path != entry.registry_path)
        {
            entry.registry_path = *path;
            const std::filesystem::path full =
                this->project_root / std::filesystem::path(std::u8string(path->begin(), path->end()));
            const std::u8string text = std::filesystem::absolute(full).generic_u8string();
            entry.path_key = NormalizePathKey(std::string(text.begin(), text.end()));
            return this->Load(entry);
        }
        return force_load && this->Load(entry);
    }

    bool PhysicsMaterialLibrary::Load(Entry& entry)
    {
        const std::filesystem::path full =
            this->project_root /
            std::filesystem::path(std::u8string(entry.registry_path.begin(), entry.registry_path.end()));
        const auto loaded = Asset::LoadPhysicsMaterialFile(full);
        if (!loaded)
        {
            // 前の値を使い続ける。保存の途中の壊れた中身で、動きを変えないため。
            if (!entry.is_warned)
            {
                LogWarning("Physics", std::format("Physics Material を読めない（前の値で動く）: {} {}",
                                                  entry.registry_path, loaded.error().message));
                entry.is_warned = true;
            }
            return false;
        }
        entry.is_warned = false;
        // LoadPhysicsMaterial が、値を PhysicsWorld の受ける範囲に収めている。
        const Physics::SurfaceMaterial value{
            .dynamic_friction = loaded->dynamic_friction,
            .static_friction = loaded->static_friction,
            .bounciness = loaded->bounciness,
            .friction_combine = static_cast<Physics::CombineMode>(loaded->friction_combine),
            .bounce_combine = static_cast<Physics::CombineMode>(loaded->bounce_combine),
        };
        const bool is_changed = value != entry.value;
        entry.value = value;
        return is_changed;
    }
}
