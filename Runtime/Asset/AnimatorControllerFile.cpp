#include "pch.h"
#include "Asset/AnimatorControllerFile.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <optional>
#include <sstream>
#include <unordered_map>

#include <ryml_std.hpp>

#include "Asset/SettingsYaml.h"
#include "Asset/YamlDocuments.h"

namespace SDEngine::Asset
{
    namespace
    {
        constexpr int32_t CONTROLLER_CLASS_ID = 91;
        constexpr int32_t BLEND_TREE_CLASS_ID = 206;
        constexpr int32_t STATE_TRANSITION_CLASS_ID = 1101;
        constexpr int32_t STATE_CLASS_ID = 1102;
        constexpr int32_t STATE_MACHINE_CLASS_ID = 1107;
        constexpr int32_t ENTRY_TRANSITION_CLASS_ID = 1109;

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

        // 番号を引く前の条件。
        struct RawCondition
        {
            std::string parameter;
            AnimatorConditionDesc desc;
        };

        // 種類に合う比べ方か。
        bool IsModeOf(AnimatorConditionMode mode, AnimatorParameterType type)
        {
            using enum AnimatorConditionMode;
            switch (type)
            {
            case AnimatorParameterType::Float:
                return mode == Greater || mode == Less;
            case AnimatorParameterType::Int:
                return mode == Greater || mode == Less || mode == Equals || mode == NotEqual;
            case AnimatorParameterType::Bool:
                return mode == If || mode == IfNot;
            case AnimatorParameterType::Trigger:
                return mode == If;
            }
            return false;
        }

        // 値を読む関数は、読めないときに既定の値を返し、最初のエラーだけを覚える（項目ごとに確かめずに、終わりに
        // 1 回だけ見る）。
        class Reader
        {
          public:
            Result<AnimatorControllerFile, AnimatorControllerError> Read(std::string_view yaml)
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
                            return this->Fail(source.line, "AnimatorController のドキュメントが 2 つ以上ある");
                        }
                        this->controller = &this->documents.at(source.header.file_id);
                    }
                }
                return this->controller != nullptr || this->Fail(0, "AnimatorController のドキュメントが無い");
            }

            void ReadController()
            {
                const c4::yml::ConstNodeRef body = this->controller->GetBody();
                this->line = this->controller->line;
                for (const c4::yml::ConstNodeRef element : this->ReadMaps(body, "m_AnimatorParameters"))
                {
                    this->ReadParameter(element);
                }
                const auto layers = this->ReadMaps(body, "m_AnimatorLayers");
                if (layers.size() > 1)
                {
                    this->Warn("2 つ目以降のレイヤーは使わない");
                }
                if (layers.empty())
                {
                    this->Warn("状態が無い");
                    return;
                }
                const int64_t id = this->ReadReference(layers.front(), "m_StateMachine");
                const ParsedDocument* state_machine = this->Find(id, STATE_MACHINE_CLASS_ID);
                if (state_machine == nullptr)
                {
                    this->Fail(this->line, std::format("m_StateMachine: fileID {} の AnimatorStateMachine が無い", id));
                    return;
                }
                this->ReadStateMachine(*state_machine);
            }

            void ReadParameter(c4::yml::ConstNodeRef element)
            {
                AnimatorParameterDesc parameter;
                parameter.name = this->ReadString(element, "m_Name");
                parameter.type = this->ReadEnum(element, "m_Type", AnimatorParameterType::Float, {1, 3, 4, 9});
                parameter.default_float = this->ReadNumber(element, "m_DefaultFloat", 0.0f);
                parameter.default_int = this->ReadInt(element, "m_DefaultInt", 0);
                parameter.default_bool = this->ReadBool(element, "m_DefaultBool", false);
                if (this->FindParameter(parameter.name) >= 0)
                {
                    this->Warn(std::format("同じ名前のパラメータ {} がある（先のものを使う）", parameter.name));
                    return;
                }
                this->file.desc.parameters.push_back(std::move(parameter));
            }

            void ReadStateMachine(const ParsedDocument& document)
            {
                const c4::yml::ConstNodeRef body = document.GetBody();
                this->line = document.line;
                // 遷移は、後ろにある状態も指す。先に全部の状態に番号を付ける。
                std::vector<const ParsedDocument*> states;
                for (const c4::yml::ConstNodeRef element : this->ReadMaps(body, "m_ChildStates"))
                {
                    const int64_t id = this->ReadReference(element, "m_State");
                    const ParsedDocument* state = this->Find(id, STATE_CLASS_ID);
                    if (state == nullptr)
                    {
                        this->Warn(std::format("m_ChildStates: fileID {} の AnimatorState が無い", id));
                    }
                    else if (!this->state_indices.try_emplace(id, static_cast<int32_t>(states.size())).second)
                    {
                        this->Warn(std::format("m_ChildStates: fileID {} の AnimatorState が 2 つ以上ある", id));
                    }
                    else
                    {
                        states.push_back(state);
                        this->file.desc.ids.states.push_back(id);
                    }
                }
                if (this->ReadList(body, "m_ChildStateMachines").size() > 0)
                {
                    this->Warn("Sub-State Machine は使わない");
                }
                this->file.desc.any_state_transitions =
                    this->ReadTransitions(document, "m_AnyStateTransitions", "Any State",
                                          this->file.desc.ids.any_state_transitions);
                this->ReadEntryTransitions(document);
                for (const ParsedDocument* state : states)
                {
                    this->file.desc.states.push_back(this->ReadState(*state));
                }

                this->line = document.line;
                const int64_t default_id = this->ReadReference(body, "m_DefaultState");
                if (states.empty())
                {
                    this->Warn("状態が無い");
                    return;
                }
                const auto found = this->state_indices.find(default_id);
                if (found == this->state_indices.end())
                {
                    this->Warn(std::format("m_DefaultState: fileID {} の状態が無い（{} を既定の状態にする）",
                                           default_id, this->file.desc.states.front().name));
                }
                this->file.desc.default_state = found == this->state_indices.end() ? 0 : found->second;
            }

            AnimatorStateDesc ReadState(const ParsedDocument& document)
            {
                const c4::yml::ConstNodeRef body = document.GetBody();
                this->line = document.line;
                AnimatorStateDesc state;
                state.name = this->ReadString(body, "m_Name");
                state.motion = this->ReadMotion(body, state.name);
                state.speed = this->ReadNumber(body, "m_Speed", state.speed);
                state.loop = this->ReadBool(body, "m_Loop", state.loop);
                const std::string speed_parameter = this->ReadString(body, "m_SpeedParameter");
                if (this->ReadBool(body, "m_SpeedParameterActive", false))
                {
                    const int32_t index = this->FindParameter(speed_parameter);
                    if (index >= 0 && this->file.desc.parameters[index].type == AnimatorParameterType::Float)
                    {
                        state.speed_parameter = index;
                    }
                    else
                    {
                        this->Warn(std::format("状態 {}: Speed に掛ける Float のパラメータ {} が無い", state.name,
                                               speed_parameter));
                    }
                }
                state.transitions =
                    this->ReadTransitions(document, "m_Transitions", std::format("状態 {}", state.name),
                                          this->file.desc.ids.state_transitions.emplace_back());
                return state;
            }

            AssetRef ReadMotion(c4::yml::ConstNodeRef state, const std::string& state_name)
            {
                const int64_t file_id = this->ReadReference(state, "m_Motion");
                if (!IsContainer(state, "m_Motion"))
                {
                    return {};
                }
                const c4::yml::ConstNodeRef motion = state["m_Motion"];
                if (!motion.is_map())
                {
                    return {}; // ReadReference がエラーにしている。
                }
                static_cast<void>(this->ReadInt(motion, "type", 0));
                const std::string guid_text = this->ReadString(motion, "guid");
                if (!guid_text.empty())
                {
                    const auto guid = Guid::Parse(guid_text);
                    if (!guid)
                    {
                        this->Fail(this->line, std::format("m_Motion の guid が GUID の形でない: {}", guid_text));
                        return {};
                    }
                    return AssetRef{.guid = *guid, .file_id = file_id};
                }
                if (this->Find(file_id, BLEND_TREE_CLASS_ID) != nullptr)
                {
                    this->Warn(std::format("状態 {}: Blend Tree はまだ使えない（Motion を空にする）", state_name));
                }
                else if (file_id != 0)
                {
                    this->Warn(std::format("状態 {}: m_Motion: fileID {} の Motion が無い", state_name, file_id));
                }
                return {};
            }

            // ids には、残した遷移の fileID を、返す並びと同じ順に入れる。
            std::vector<AnimatorTransitionDesc> ReadTransitions(const ParsedDocument& owner, std::string_view key,
                                                                const std::string& owner_name,
                                                                std::vector<int64_t>& ids)
            {
                std::vector<AnimatorTransitionDesc> transitions;
                int32_t number = 0;
                for (const int64_t id : this->ReadReferenceList(owner, key))
                {
                    const std::string name = std::format("{} の遷移 {}", owner_name, ++number);
                    const ParsedDocument* document = this->Find(id, STATE_TRANSITION_CLASS_ID);
                    if (document == nullptr)
                    {
                        this->Warn(std::format("{}: {}: fileID {} の AnimatorStateTransition が無い", name, key, id));
                    }
                    else if (auto transition = this->ReadTransition(*document, name))
                    {
                        transitions.push_back(std::move(*transition));
                        ids.push_back(id);
                    }
                }
                return transitions;
            }

            std::optional<AnimatorTransitionDesc> ReadTransition(const ParsedDocument& document,
                                                                 const std::string& name)
            {
                const c4::yml::ConstNodeRef body = document.GetBody();
                this->line = document.line;
                AnimatorTransitionDesc transition;
                transition.has_exit_time = this->ReadBool(body, "m_HasExitTime", transition.has_exit_time);
                transition.exit_time = this->ReadNumber(body, "m_ExitTime", transition.exit_time);
                transition.has_fixed_duration =
                    this->ReadBool(body, "m_HasFixedDuration", transition.has_fixed_duration);
                transition.duration =
                    std::max(this->ReadNumber(body, "m_TransitionDuration", transition.duration), 0.0f);
                transition.offset = std::max(this->ReadNumber(body, "m_TransitionOffset", transition.offset), 0.0f);
                transition.interruption_source =
                    this->ReadEnum(body, "m_InterruptionSource", TransitionInterruptionSource::None, {0, 1, 2, 3, 4});
                transition.ordered_interruption =
                    this->ReadBool(body, "m_OrderedInterruption", transition.ordered_interruption);
                transition.can_transition_to_self =
                    this->ReadBool(body, "m_CanTransitionToSelf", transition.can_transition_to_self);
                const auto conditions = this->ReadConditions(body);
                const int64_t destination = this->ReadReference(body, "m_DstState");
                if (!this->ReadBool(body, "m_IsExit", false))
                {
                    const auto index = this->FindDestination(destination, name);
                    if (!index)
                    {
                        return std::nullopt;
                    }
                    transition.destination = *index;
                }
                if (conditions.empty() && !transition.has_exit_time)
                {
                    this->Warn(std::format("{}: 条件も Exit Time も無い（使わない）", name));
                    return std::nullopt;
                }
                transition.conditions = this->ResolveConditions(conditions, name);
                return transition;
            }

            void ReadEntryTransitions(const ParsedDocument& owner)
            {
                constexpr std::string_view KEY = "m_EntryTransitions";
                int32_t number = 0;
                for (const int64_t id : this->ReadReferenceList(owner, KEY))
                {
                    const std::string name = std::format("Entry の遷移 {}", ++number);
                    const ParsedDocument* document = this->Find(id, ENTRY_TRANSITION_CLASS_ID);
                    if (document == nullptr)
                    {
                        this->Warn(std::format("{}: {}: fileID {} の AnimatorTransition が無い", name, KEY, id));
                        continue;
                    }
                    this->line = document->line;
                    const auto conditions = this->ReadConditions(document->GetBody());
                    if (const auto index =
                            this->FindDestination(this->ReadReference(document->GetBody(), "m_DstState"), name))
                    {
                        this->file.desc.entry_transitions.push_back(
                            {.destination = *index, .conditions = this->ResolveConditions(conditions, name)});
                    }
                }
            }

            std::vector<RawCondition> ReadConditions(c4::yml::ConstNodeRef body)
            {
                std::vector<RawCondition> conditions;
                for (const c4::yml::ConstNodeRef element : this->ReadMaps(body, "m_Conditions"))
                {
                    RawCondition condition;
                    condition.parameter = this->ReadString(element, "m_ConditionEvent");
                    condition.desc.mode =
                        this->ReadEnum(element, "m_ConditionMode", AnimatorConditionMode::If, {1, 2, 3, 4, 6, 7});
                    condition.desc.threshold = this->ReadNumber(element, "m_EventTreshold", 0.0f);
                    conditions.push_back(std::move(condition));
                }
                return conditions;
            }

            std::vector<AnimatorConditionDesc> ResolveConditions(const std::vector<RawCondition>& conditions,
                                                                 const std::string& transition_name)
            {
                std::vector<AnimatorConditionDesc> resolved;
                for (const RawCondition& condition : conditions)
                {
                    AnimatorConditionDesc desc = condition.desc;
                    const int32_t index = this->FindParameter(condition.parameter);
                    if (index < 0)
                    {
                        this->Warn(std::format("{}: パラメータ {} が無い", transition_name, condition.parameter));
                    }
                    else if (!IsModeOf(desc.mode, this->file.desc.parameters[index].type))
                    {
                        this->Warn(std::format("{}: 比べ方がパラメータ {} の種類に合わない", transition_name,
                                               condition.parameter));
                    }
                    else
                    {
                        desc.parameter = index;
                    }
                    resolved.push_back(desc);
                }
                return resolved;
            }

            std::optional<int32_t> FindDestination(int64_t id, const std::string& transition_name)
            {
                const auto found = this->state_indices.find(id);
                if (found == this->state_indices.end())
                {
                    this->Warn(std::format("{}: m_DstState: fileID {} の状態が無い（使わない）", transition_name, id));
                    return std::nullopt;
                }
                return found->second;
            }

            [[nodiscard]] int32_t FindParameter(std::string_view name) const
            {
                const auto& parameters = this->file.desc.parameters;
                const auto found = std::ranges::find(parameters, name, &AnimatorParameterDesc::name);
                return found == parameters.end() ? -1 : static_cast<int32_t>(found - parameters.begin());
            }

            // その fileID のドキュメントが無いときと、クラス ID が違うときは nullptr。
            [[nodiscard]] const ParsedDocument* Find(int64_t id, int32_t class_id) const
            {
                const auto found = this->documents.find(id);
                return id != 0 && found != this->documents.end() && found->second.header.class_id == class_id
                           ? &found->second
                           : nullptr;
            }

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

            float ReadNumber(c4::yml::ConstNodeRef map, std::string_view key, float fallback)
            {
                const auto value = ReadFloat(map, key, fallback);
                if (!value)
                {
                    this->Fail(this->line, std::format("{} が有限の数でない", key));
                }
                return value.value_or(fallback);
            }

            int32_t ReadInt(c4::yml::ConstNodeRef map, std::string_view key, int32_t fallback)
            {
                if (!IsContainer(map, key) && GetText(map, key).empty())
                {
                    return fallback;
                }
                const auto value = IsContainer(map, key) ? std::nullopt : Asset::ReadNumber<int32_t>(map, key);
                if (!value)
                {
                    this->Fail(this->line, std::format("{} が整数でない", key));
                }
                return value.value_or(fallback);
            }

            bool ReadBool(c4::yml::ConstNodeRef map, std::string_view key, bool fallback)
            {
                return this->ReadInt(map, key, fallback ? 1 : 0) != 0;
            }

            template <typename T>
            T ReadEnum(c4::yml::ConstNodeRef map, std::string_view key, T fallback,
                       std::initializer_list<int32_t> known)
            {
                const int32_t value = this->ReadInt(map, key, static_cast<int32_t>(fallback));
                if (std::ranges::find(known, value) == known.end())
                {
                    this->Fail(this->line, std::format("{} が知らない番号: {}", key, value));
                    return fallback;
                }
                return static_cast<T>(value);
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
                    this->error = AnimatorControllerError{.message = std::move(message), .line = error_line};
                }
                return false;
            }

            std::unordered_map<int64_t, ParsedDocument> documents;
            const ParsedDocument* controller = nullptr;
            std::unordered_map<int64_t, int32_t> state_indices;
            // 読んでいるドキュメントの区切りの行。
            uint32_t line = 0;
            AnimatorControllerFile file;
            std::optional<AnimatorControllerError> error;
        };
    }

    Result<AnimatorControllerFile, AnimatorControllerError> LoadAnimatorController(std::string_view yaml)
    {
        return Reader().Read(yaml);
    }

    Result<AnimatorControllerFile, AnimatorControllerError> LoadAnimatorControllerFile(
        const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            return std::unexpected(AnimatorControllerError{.message = "ファイルを開けない"});
        }
        std::ostringstream buffer;
        buffer << file.rdbuf();
        return LoadAnimatorController(buffer.str());
    }
}
