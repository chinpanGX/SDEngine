#include "pch.h"
#include "Asset/AudioMixerFile.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <optional>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include <ryml_std.hpp>

#include "Asset/SettingsYaml.h"
#include "Asset/YamlDocuments.h"

namespace SDEngine::Asset
{
    namespace
    {
        constexpr int32_t CONTROLLER_CLASS_ID = 241;
        constexpr int32_t GROUP_CLASS_ID = 243;
        constexpr int32_t SNAPSHOT_CLASS_ID = 245;

        struct ParsedDocument
        {
            uint32_t line = 0;
            YamlDocumentHeader header;
            c4::yml::Tree tree;

            [[nodiscard]] c4::yml::ConstNodeRef GetBody() const
            {
                return this->tree.rootref().first_child();
            }
        };

        // 値を読む関数は、読めないときに既定の値を返し、最初のエラーだけを覚える（項目ごとに確かめずに、終わりに
        // 1 回だけ見る）。
        class Reader
        {
          public:
            Result<AudioMixerFile, AudioMixerError> Read(std::string_view yaml)
            {
                if (this->ReadDocuments(yaml))
                {
                    this->ReadController();
                }
                if (this->error)
                {
                    return std::unexpected(std::move(*this->error));
                }
                return std::move(this->file);
            }

          private:
            bool ReadDocuments(std::string_view yaml)
            {
                const auto sources = SplitYamlDocuments(yaml);
                if (!sources)
                {
                    return this->Fail(sources.error().line, sources.error().message);
                }
                for (const YamlDocument& source : *sources)
                {
                    // rapidyaml のエラーは例外で来る。この関数の中で捕まえてエラーに変える。
                    try
                    {
                        ParsedDocument document{
                            .line = source.line,
                            .header = source.header,
                            .tree = c4::yml::parse_in_arena(ToSubstr(source.body)),
                        };
                        const c4::yml::ConstNodeRef root = document.tree.rootref();
                        if (!root.is_map() || root.num_children() != 1 || !root.first_child().is_map())
                        {
                            return this->Fail(source.line, "ドキュメントは、最上位の鍵が 1 つの辞書でなければならない");
                        }
                        if (!this->documents.try_emplace(source.header.file_id, std::move(document)).second)
                        {
                            return this->Fail(source.line,
                                              std::format("fileID が重なっている: {}", source.header.file_id));
                        }
                    }
                    catch (const c4::yml::ExceptionBasic&)
                    {
                        return this->Fail(source.line, "ドキュメントが YAML として読めない");
                    }
                    if (source.header.class_id == CONTROLLER_CLASS_ID)
                    {
                        if (this->controller != nullptr)
                        {
                            return this->Fail(source.line, "AudioMixerController のドキュメントが 2 つ以上ある");
                        }
                        this->controller = &this->documents.at(source.header.file_id);
                    }
                }
                return this->controller != nullptr || this->Fail(0, "AudioMixerController のドキュメントが無い");
            }

            void ReadController()
            {
                const c4::yml::ConstNodeRef body = this->controller->GetBody();
                const uint32_t controller_line = this->controller->line;
                this->line = controller_line;
                const int64_t master_id = this->ReadReference(body, "m_MasterGroup");
                const ParsedDocument* master = this->Find(master_id, GROUP_CLASS_ID);
                if (master == nullptr)
                {
                    this->Fail(controller_line,
                               std::format("m_MasterGroup: fileID {} の AudioMixerGroupController が無い", master_id));
                    return;
                }
                this->ReadGroups(*master);

                this->line = controller_line;
                std::unordered_set<int64_t> read_snapshots;
                for (const int64_t id : this->ReadReferenceList(*this->controller, "m_Snapshots"))
                {
                    const ParsedDocument* snapshot = this->Find(id, SNAPSHOT_CLASS_ID);
                    if (snapshot != nullptr && read_snapshots.insert(id).second)
                    {
                        this->ReadSnapshot(*snapshot);
                    }
                }
                this->line = controller_line;
                if (this->file.desc.snapshots.empty())
                {
                    this->Fail(controller_line, "m_Snapshots が指す AudioMixerSnapshotController が 1 つも無い");
                    return;
                }

                const int64_t start_id = this->ReadReference(body, "m_StartSnapshot");
                const auto start =
                    std::ranges::find(this->file.desc.snapshots, start_id, &AudioMixerSnapshotDesc::file_id);
                if (start == this->file.desc.snapshots.end())
                {
                    this->Warn(
                        std::format("m_StartSnapshot: fileID {} の Snapshot が無い。初めの Snapshot を使う", start_id));
                }
                else
                {
                    this->file.desc.start_snapshot = static_cast<int32_t>(start - this->file.desc.snapshots.begin());
                }

                for (const c4::yml::ConstNodeRef element : this->ReadMaps(body, "m_ExposedParameters"))
                {
                    this->ReadExposedParameter(element);
                }
            }

            // Master から、m_Children の順に、深さを先に回る。深い木でも止まらないよう、再帰を使わない。
            void ReadGroups(const ParsedDocument& master)
            {
                struct Pending
                {
                    const ParsedDocument* document = nullptr;
                    int32_t parent = -1;
                };
                std::vector<Pending> pending{{.document = &master}};
                std::unordered_set<int64_t> visited;
                while (!pending.empty())
                {
                    const Pending next = pending.back();
                    pending.pop_back();
                    const ParsedDocument& document = *next.document;
                    const c4::yml::ConstNodeRef body = document.GetBody();
                    this->line = document.line;
                    if (!visited.insert(document.header.file_id).second)
                    {
                        this->Warn(std::format("グループ {} は、2 つの親を持つか、輪になっている。後の親の子から外す",
                                               this->ReadString(body, "m_Name")));
                        continue;
                    }
                    const auto index = static_cast<int32_t>(this->file.desc.groups.size());
                    this->file.desc.groups.push_back({
                        .file_id = document.header.file_id,
                        .name = this->ReadString(body, "m_Name"),
                        .parent = next.parent,
                        .is_muted = this->ReadBool(body, "m_Mute"),
                        .is_solo = this->ReadBool(body, "m_Solo"),
                        .is_bypassed = this->ReadBool(body, "m_BypassEffects"),
                    });
                    this->volume_guids.push_back(this->ReadString(body, "m_Volume"));

                    const std::vector<int64_t> children = this->ReadReferenceList(document, "m_Children");
                    for (auto child = children.rbegin(); child != children.rend(); ++child)
                    {
                        if (const ParsedDocument* found = this->Find(*child, GROUP_CLASS_ID))
                        {
                            pending.push_back({.document = found, .parent = index});
                        }
                        else
                        {
                            this->Warn(std::format("グループ {} の子（fileID {}）が無い。子から外す",
                                                   this->file.desc.groups[index].name, *child));
                        }
                    }
                }
            }

            void ReadSnapshot(const ParsedDocument& document)
            {
                const c4::yml::ConstNodeRef body = document.GetBody();
                this->line = document.line;
                AudioMixerSnapshotDesc snapshot{
                    .file_id = document.header.file_id,
                    .name = this->ReadString(body, "m_Name"),
                    .volumes = std::vector<float>(this->file.desc.groups.size(), 0.0f),
                };
                if (IsContainer(body, "m_FloatValues"))
                {
                    const c4::yml::ConstNodeRef values = body["m_FloatValues"];
                    if (!values.is_map())
                    {
                        this->Fail(this->line, "m_FloatValues が辞書でない");
                        return;
                    }
                    for (size_t index = 0; index < this->volume_guids.size(); ++index)
                    {
                        // 鍵は、グループの m_Volume の GUID。鍵が無ければ 0 dB。
                        const std::string& guid = this->volume_guids[index];
                        if (guid.empty() || !values.has_child(ToSubstr(guid)))
                        {
                            continue;
                        }
                        const auto volume = ReadFloat(values, guid, 0.0f);
                        if (!volume)
                        {
                            this->Fail(this->line, std::format("m_FloatValues の {} が有限の数でない", guid));
                            return;
                        }
                        snapshot.volumes[index] = std::clamp(*volume, MIN_MIXER_VOLUME, MAX_MIXER_VOLUME);
                    }
                }
                else if (!GetText(body, "m_FloatValues").empty())
                {
                    this->Fail(this->line, "m_FloatValues が辞書でない");
                    return;
                }
                this->file.desc.snapshots.push_back(std::move(snapshot));
            }

            void ReadExposedParameter(c4::yml::ConstNodeRef element)
            {
                std::string name = this->ReadString(element, "name");
                const std::string guid = this->ReadString(element, "guid");
                const auto volume = std::ranges::find(this->volume_guids, guid);
                // ピッチや加工の値は使わない。
                if (guid.empty() || volume == this->volume_guids.end())
                {
                    return;
                }
                if (std::ranges::contains(this->file.desc.exposed_parameters, name,
                                          &AudioMixerExposedParameterDesc::name))
                {
                    this->Warn(std::format("同じ名前の m_ExposedParameters がある: {}。初めのものを使う", name));
                    return;
                }
                this->file.desc.exposed_parameters.push_back({
                    .name = std::move(name),
                    .group = static_cast<int32_t>(volume - this->volume_guids.begin()),
                });
            }

            const ParsedDocument* Find(int64_t file_id, int32_t class_id) const
            {
                const auto found = this->documents.find(file_id);
                return file_id != 0 && found != this->documents.end() && found->second.header.class_id == class_id
                           ? &found->second
                           : nullptr;
            }

            // 無い項目と空の項目は、空の並び。
            std::vector<c4::yml::ConstNodeRef> ReadList(c4::yml::ConstNodeRef map, std::string_view key)
            {
                if (!IsContainer(map, key))
                {
                    if (!GetText(map, key).empty())
                    {
                        this->Fail(this->line, std::format("{} が並びでない", key));
                    }
                    return {};
                }
                const c4::yml::ConstNodeRef list = map[ToSubstr(key)];
                if (!list.is_seq())
                {
                    this->Fail(this->line, std::format("{} が並びでない", key));
                    return {};
                }
                std::vector<c4::yml::ConstNodeRef> items;
                for (const c4::yml::ConstNodeRef item : list.children())
                {
                    items.push_back(item);
                }
                return items;
            }

            std::vector<c4::yml::ConstNodeRef> ReadMaps(c4::yml::ConstNodeRef map, std::string_view key)
            {
                auto items = this->ReadList(map, key);
                if (!std::ranges::all_of(items, [](c4::yml::ConstNodeRef item) { return item.is_map(); }))
                {
                    this->Fail(this->line, std::format("{} の要素が辞書でない", key));
                    return {};
                }
                return items;
            }

            std::vector<int64_t> ReadReferenceList(const ParsedDocument& owner, std::string_view key)
            {
                this->line = owner.line;
                std::vector<int64_t> ids;
                for (const c4::yml::ConstNodeRef item : this->ReadList(owner.GetBody(), key))
                {
                    ids.push_back(this->ParseReference(item, key));
                }
                return ids;
            }

            // 無い項目と空の項目は 0。
            int64_t ReadReference(c4::yml::ConstNodeRef map, std::string_view key)
            {
                if (!IsContainer(map, key) && GetText(map, key).empty())
                {
                    return 0;
                }
                return this->ParseReference(map[ToSubstr(key)], key);
            }

            int64_t ParseReference(c4::yml::ConstNodeRef node, std::string_view key)
            {
                if (node.is_map() && !GetText(node, "fileID").empty())
                {
                    if (const auto id = Asset::ReadNumber<int64_t>(node, "fileID"))
                    {
                        return *id;
                    }
                }
                this->Fail(this->line, std::format("{} が {{fileID: <整数>}} の形でない", key));
                return 0;
            }

            std::string ReadString(c4::yml::ConstNodeRef map, std::string_view key)
            {
                if (IsContainer(map, key))
                {
                    this->Fail(this->line, std::format("{} が 1 つの値でない", key));
                    return {};
                }
                return std::string(GetText(map, key));
            }

            // 無い項目と空の項目は偽。
            bool ReadBool(c4::yml::ConstNodeRef map, std::string_view key)
            {
                const auto value = IsContainer(map, key) ? std::nullopt : Asset::ReadNumber<int32_t>(map, key);
                if (!value)
                {
                    this->Fail(this->line, std::format("{} が整数でない", key));
                }
                return value.value_or(0) != 0;
            }

            void Warn(std::string message)
            {
                this->file.warnings.push_back(std::move(message));
            }

            // 最初のエラーだけを残す。いつも false を返す。
            bool Fail(uint32_t error_line, std::string message)
            {
                if (!this->error)
                {
                    this->error = AudioMixerError{.message = std::move(message), .line = error_line};
                }
                return false;
            }

            std::unordered_map<int64_t, ParsedDocument> documents;
            const ParsedDocument* controller = nullptr;
            // groups と同じ並びの、m_Volume の GUID。Snapshot と名前を付けた音量が、この鍵でグループを指す。
            std::vector<std::string> volume_guids;
            // 読んでいるドキュメントの区切りの行。
            uint32_t line = 0;
            AudioMixerFile file;
            std::optional<AudioMixerError> error;
        };
    }

    Result<AudioMixerFile, AudioMixerError> LoadAudioMixer(std::string_view yaml)
    {
        return Reader().Read(yaml);
    }

    Result<AudioMixerFile, AudioMixerError> LoadAudioMixerFile(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            return std::unexpected(AudioMixerError{.message = "ファイルを開けない"});
        }
        std::ostringstream buffer;
        buffer << file.rdbuf();
        return LoadAudioMixer(buffer.str());
    }
}
