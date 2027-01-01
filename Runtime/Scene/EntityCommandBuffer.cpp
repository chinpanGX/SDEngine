#include "pch.h"
#include "Scene/EntityCommandBuffer.h"

#include "Asset/PrefabExpander.h"
#include "Core/Log.h"
#include "Core/Reflection/ClassId.h"
#include "Core/TerminateHandler.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/Transform.h"

namespace SDEngine::Scene
{
    namespace
    {
        // 生成の fileID の始まり。シーンのファイルの fileID（GUID の下位やハッシュ）と重なりにくい、決まった値。
        // 重なっても、Flush が同じ GUID を見つけて、その生成を断る。
        constexpr uint64_t INSTANCE_FILE_ID_BASE = 0x5344'494e'5354'0000;

        // 1 つの PrefabInstance だけを持つシーンのファイル。上書きは無い。シーンの読み込みと同じ展開を通すため、
        // 読み込みが読むのと同じ形の文にする。
        constexpr std::string_view INSTANCE_YAML_FORMAT =
            "%YAML 1.1\n"
            "%TAG !u! tag:unity3d.com,2011:\n"
            "--- !u!1001 &{}\n"
            "PrefabInstance:\n"
            "  serializedVersion: 2\n"
            "  m_Modification:\n"
            "    serializedVersion: 3\n"
            "    m_TransformParent: {{fileID: 0}}\n"
            "    m_Modifications: []\n"
            "    m_RemovedComponents: []\n"
            "    m_RemovedGameObjects: []\n"
            "    m_AddedGameObjects: []\n"
            "    m_AddedComponents: []\n"
            "  m_SourcePrefab: {{fileID: 100100000, guid: {}, type: 3}}\n";

        bool IsClass(const Asset::SceneDocumentData& document, ClassId class_id)
        {
            return document.class_id == static_cast<int32_t>(class_id);
        }

        // 展開した Prefab の根の GameObject の GUID を、Instantiate が先に返した GUID に替える。
        // 根は、親の無い Transform の持ち主。1 つに決まらなければ false。
        bool RenameRoot(Asset::SceneFileData& file, const Guid& root_guid)
        {
            std::optional<int64_t> root_file_id;
            for (const Asset::SceneDocumentData& document : file.documents)
            {
                if (IsClass(document, ClassId::Transform) && document.father.value_or(0) == 0)
                {
                    if (root_file_id || !document.game_object)
                    {
                        return false;
                    }
                    root_file_id = document.game_object;
                }
            }
            for (Asset::SceneDocumentData& document : file.documents)
            {
                if (root_file_id && IsClass(document, ClassId::GameObject) && document.file_id == *root_file_id)
                {
                    document.entity_guid = root_guid.ToString();
                    return true;
                }
            }
            return false;
        }
    }

    Guid EntityCommandBuffer::Instantiate(const Guid& prefab, const Vector3& position, const Quaternion& rotation,
                                          const Guid& parent)
    {
        const auto instance_file_id = static_cast<int64_t>(INSTANCE_FILE_ID_BASE + this->next_instance);
        ++this->next_instance;
        // 根の GUID は、Prefab を読まなくても決まる値にする（Prefab を読むのは Flush のとき）。
        const Guid entity = Asset::PrefabEntityGuid(instance_file_id, 0);
        this->instantiates.push_back({.instance_file_id = instance_file_id,
                                      .entity = entity,
                                      .prefab = prefab,
                                      .position = position,
                                      .rotation = rotation,
                                      .parent = parent,
                                      .load_index = std::nullopt});
        return entity;
    }

    void EntityCommandBuffer::AssignUnmarked(uint32_t load_index) noexcept
    {
        for (InstantiateCommand& command : this->instantiates)
        {
            if (!command.load_index.has_value())
            {
                command.load_index = load_index;
            }
        }
    }

    void EntityCommandBuffer::Destroy(const Guid& entity)
    {
        this->destroys.push_back(entity);
    }

    void EntityCommandBuffer::Flush(Scene& scene, const Asset::PrefabTextSource& prefabs,
                                    const Asset::ScriptTypeSource& scripts)
    {
        if (this->instantiates.empty() && this->destroys.empty())
        {
            return;
        }

        for (const InstantiateCommand& command : this->instantiates)
        {
            this->created.clear();
            std::string failure;
            // Prefab のファイルを読む境目。想定外の例外（ryml、nlohmann、標準ライブラリ）は、ここで捕まえて、
            // その生成だけを捨てる（1 つの壊れた Prefab で、フレームを止めないため）。
            try
            {
                const std::string text =
                    std::format(INSTANCE_YAML_FORMAT, command.instance_file_id, command.prefab.ToString());
                auto file = Asset::ParseSceneYaml(text, prefabs, scripts);
                if (!file)
                {
                    failure = file.error().message;
                }
                else if (!RenameRoot(*file, command.entity))
                {
                    failure = "Prefab の根のエンティティが 1 つに決まらない";
                }
                else
                {
                    // BuildWorld は、失敗すると作りかけを残す。先に GUID の重なりを断り、失敗したら作った分を消す。
                    for (const Asset::SceneDocumentData& document : file->documents)
                    {
                        if (!IsClass(document, ClassId::GameObject))
                        {
                            continue;
                        }
                        const auto guid = Guid::Parse(document.entity_guid.value_or(std::string()));
                        if (!guid || scene.FindEntity(*guid))
                        {
                            failure = "同じ GUID のエンティティがある、または GUID の形でない";
                            break;
                        }
                        this->created.push_back(*guid);
                    }
                    if (failure.empty())
                    {
                        if (const auto built = BuildWorld(scene, *file); !built)
                        {
                            failure = built.error().message;
                        }
                    }
                    else
                    {
                        // まだ何も作っていないので、消すものは無い。
                        this->created.clear();
                    }
                }
            }
            catch (const std::bad_alloc&)
            {
                throw;
            }
            catch (...)
            {
                failure = DescribeException(std::current_exception());
            }

            if (!failure.empty())
            {
                for (const Guid& guid : this->created)
                {
                    // 親を消すと子孫も消えるので、1 つずつ探し直す。
                    if (const auto entity = scene.FindEntity(guid))
                    {
                        scene.DestroyEntity(*entity);
                    }
                }
                LogError(std::format("Prefab {} を生成できない: {}", command.prefab.ToString(), failure));
                continue;
            }

            const Entity root = *scene.FindEntity(command.entity);
            Transform& transform = root.Get<Transform>();
            transform.local_position = command.position;
            transform.local_rotation = command.rotation;
            // 親につなぐ前に付ける。親があれば、SetParent が親の印に替える。親が無くなっていれば、頼まれたときの
            // 今のシーンに入る。
            if (command.load_index.has_value())
            {
                Scene::MarkLoadIndex(root, *command.load_index);
            }
            if (command.parent != Guid())
            {
                const auto parent = scene.FindEntity(command.parent);
                // SetParent が断るのは、parent に、この生成の根や子孫を渡したときだけ。
                if (!parent || !scene.SetParent(root, *parent, UINT32_MAX))
                {
                    LogWarning(std::format("生成の親 {} を親にできない。根に置く", command.parent.ToString()));
                }
            }
        }

        for (const Guid& guid : this->destroys)
        {
            if (const auto entity = scene.FindEntity(guid))
            {
                scene.DestroyEntity(*entity);
            }
        }
        // 容量は残す（次のフレームの生成と削除で、確保し直さないため）。
        this->instantiates.clear();
        this->destroys.clear();
        this->created.clear();
    }
}
