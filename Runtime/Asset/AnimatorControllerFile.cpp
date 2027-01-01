#include "pch.h"
#include "Asset/AnimatorControllerFile.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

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
        // BlendTreeType に無い種類。
        constexpr int32_t DIRECT_BLEND_TYPE = 4;
        // 0 のままだと、1 周の長さが無限になる。Unity と同じ値。
        constexpr float MIN_CHILD_SPEED = 0.01f;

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

        // m_Motion と m_Mask の値。どちらも空なら、何も指していない。
        struct RawReference
        {
            AssetRef asset;
            // 同じファイルの中の番号。
            int64_t local_id = 0;
        };

        // これから読む木と、その添字を入れる先の子。
        struct PendingBlendTree
        {
            int64_t id = 0;
            // 外の木と、捨てる木では -1。
            int32_t parent = -1;
            size_t child = 0;
            // 使えない木の下にある。
            bool is_discarded = false;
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
                if (layers.empty())
                {
                    this->Warn("状態が無い");
                    return;
                }
                this->ReadBaseLayer(layers.front());
                for (const c4::yml::ConstNodeRef element : std::span(layers).subspan(1))
                {
                    this->line = this->controller->line;
                    this->ReadUpperLayer(element);
                }
            }

            void ReadBaseLayer(c4::yml::ConstNodeRef element)
            {
                int32_t synced_layer = -1;
                const AnimatorLayerDesc settings = this->ReadLayerSettings(element, synced_layer);
                this->file.desc.base_mask = settings.mask;
                if (settings.blending == AnimatorLayerBlending::Additive)
                {
                    this->Warn("Base Layer の Blending は Override にする");
                }
                if (synced_layer >= 0)
                {
                    this->Warn("Base Layer の Sync は使えない");
                }
                const int64_t id = this->ReadReference(element, "m_StateMachine");
                const ParsedDocument* state_machine = this->Find(id, STATE_MACHINE_CLASS_ID);
                if (state_machine == nullptr)
                {
                    this->Fail(this->line, std::format("m_StateMachine: fileID {} の AnimatorStateMachine が無い", id));
                    return;
                }
                this->used_layer_ids.insert(id);
                AnimatorLayerDesc layer = this->ReadStateMachine(*state_machine);
                this->file.desc.states = std::move(layer.states);
                this->file.desc.any_state_transitions = std::move(layer.any_state_transitions);
                this->file.desc.entry_transitions = std::move(layer.entry_transitions);
                this->file.desc.default_state = layer.default_state;
                this->file.desc.ids = std::move(layer.ids);
            }

            // 使えないレイヤーも足す。除くと、後ろのレイヤーの番号がずれるため。
            void ReadUpperLayer(c4::yml::ConstNodeRef element)
            {
                int32_t synced_layer = -1;
                AnimatorLayerDesc layer = this->ReadLayerSettings(element, synced_layer);
                this->warning_prefix = std::format("レイヤー {}: ", layer.name);
                const int64_t id = this->ReadReference(element, "m_StateMachine");
                const ParsedDocument* state_machine = this->Find(id, STATE_MACHINE_CLASS_ID);
                // 1 つの状態の並びを多くのレイヤーが指すファイルで、読む量が掛け算で増えるのを防ぐ。
                const bool is_first_use = state_machine != nullptr && this->used_layer_ids.insert(id).second;
                if (synced_layer >= 0)
                {
                    this->Warn("Sync は使えない");
                    if (is_first_use)
                    {
                        // 使わなくても読むのは、値の形の違いを、どこにあってもエラーにするため。
                        const size_t warning_count = this->file.warnings.size();
                        const size_t tree_count = this->file.desc.blend_trees.size();
                        static_cast<void>(this->ReadStateMachine(*state_machine));
                        this->file.warnings.resize(warning_count);
                        this->file.desc.blend_trees.resize(tree_count);
                    }
                }
                else if (state_machine == nullptr)
                {
                    this->Warn(std::format("m_StateMachine: fileID {} の AnimatorStateMachine が無い", id));
                }
                else if (!is_first_use)
                {
                    this->Warn(std::format("m_StateMachine: fileID {} は、ほかのレイヤーが使っている", id));
                }
                else
                {
                    AnimatorLayerDesc read = this->ReadStateMachine(*state_machine);
                    read.name = std::move(layer.name);
                    read.weight = layer.weight;
                    read.blending = layer.blending;
                    read.mask = layer.mask;
                    layer = std::move(read);
                }
                this->file.desc.upper_layers.push_back(std::move(layer));
                this->warning_prefix.clear();
            }

            // 状態のほかの項目。
            AnimatorLayerDesc ReadLayerSettings(c4::yml::ConstNodeRef element, int32_t& synced_layer)
            {
                AnimatorLayerDesc layer;
                layer.name = this->ReadString(element, "m_Name");
                layer.weight = this->ReadNumber(element, "m_DefaultWeight", layer.weight);
                layer.blending = this->ReadEnum(element, "m_BlendingMode", AnimatorLayerBlending::Override, {0, 1});
                layer.mask = this->ReadAssetReference(element, "m_Mask").asset;
                synced_layer = this->ReadInt(element, "m_SyncedLayerIndex", -1);
                return layer;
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

            // 返す値の、名前、重み、Blending、Mask は既定の値。
            AnimatorLayerDesc ReadStateMachine(const ParsedDocument& document)
            {
                AnimatorLayerDesc layer;
                // 別のレイヤーの状態へは遷移できない。
                this->state_indices.clear();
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
                    else if (!this->used_layer_ids.insert(id).second)
                    {
                        this->Warn(std::format("m_ChildStates: fileID {} の AnimatorState が 2 つ以上ある", id));
                    }
                    else
                    {
                        this->state_indices.emplace(id, static_cast<int32_t>(states.size()));
                        states.push_back(state);
                        layer.ids.states.push_back(id);
                    }
                }
                if (this->ReadList(body, "m_ChildStateMachines").size() > 0)
                {
                    this->Warn("Sub-State Machine は使わない");
                }
                layer.any_state_transitions = this->ReadTransitions(document, "m_AnyStateTransitions", "Any State",
                                                                    layer.ids.any_state_transitions);
                layer.entry_transitions = this->ReadEntryTransitions(document);
                for (const ParsedDocument* state : states)
                {
                    layer.states.push_back(this->ReadState(*state, layer.ids.state_transitions.emplace_back()));
                }

                this->line = document.line;
                const int64_t default_id = this->ReadReference(body, "m_DefaultState");
                if (states.empty())
                {
                    // 作った直後の上のレイヤーは空なので、知らせない。
                    if (this->warning_prefix.empty())
                    {
                        this->Warn("状態が無い");
                    }
                    return layer;
                }
                const auto found = this->state_indices.find(default_id);
                if (found == this->state_indices.end())
                {
                    this->Warn(std::format("m_DefaultState: fileID {} の状態が無い（{} を既定の状態にする）",
                                           default_id, layer.states.front().name));
                }
                layer.default_state = found == this->state_indices.end() ? 0 : found->second;
                return layer;
            }

            AnimatorStateDesc ReadState(const ParsedDocument& document, std::vector<int64_t>& transition_ids)
            {
                const c4::yml::ConstNodeRef body = document.GetBody();
                this->line = document.line;
                AnimatorStateDesc state;
                state.name = this->ReadString(body, "m_Name");
                this->ReadMotion(body, state);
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
                state.transitions = this->ReadTransitions(document, "m_Transitions", std::format("状態 {}", state.name),
                                                          transition_ids);
                return state;
            }

            void ReadMotion(c4::yml::ConstNodeRef body, AnimatorStateDesc& state)
            {
                const RawReference motion = this->ReadAssetReference(body, "m_Motion");
                state.motion = motion.asset;
                if (this->Find(motion.local_id, BLEND_TREE_CLASS_ID) != nullptr)
                {
                    state.blend_tree = this->ReadBlendTrees(motion.local_id, state.name);
                }
                else if (motion.local_id != 0)
                {
                    this->Warn(
                        std::format("状態 {}: m_Motion: fileID {} の Motion が無い", state.name, motion.local_id));
                }
            }

            RawReference ReadAssetReference(c4::yml::ConstNodeRef map, std::string_view key)
            {
                const int64_t file_id = this->ReadReference(map, key);
                if (!IsContainer(map, key))
                {
                    return {};
                }
                const c4::yml::ConstNodeRef reference = map[ToSubstr(key)];
                if (!reference.is_map())
                {
                    return {}; // ReadReference がエラーにしている。
                }
                static_cast<void>(this->ReadInt(reference, "type", 0));
                const std::string guid_text = this->ReadString(reference, "guid");
                if (guid_text.empty())
                {
                    return {.local_id = file_id};
                }
                const auto guid = Guid::Parse(guid_text);
                if (!guid)
                {
                    this->Fail(this->line, std::format("{} の guid が GUID の形でない: {}", key, guid_text));
                    return {};
                }
                return {.asset = {.guid = *guid, .file_id = file_id}};
            }

            // root_id の木と、その下の全部の木を読んで、外の木の添字を返す。外の木が使えなければ -1。
            // 使えない木の下も読むのは、値の形の違いを、どこにあってもエラーにするため。
            int32_t ReadBlendTrees(int64_t root_id, const std::string& state_name)
            {
                const uint32_t state_line = this->line;
                const int32_t first_index = static_cast<int32_t>(this->file.desc.blend_trees.size());
                std::vector<BlendTreeDesc> trees;
                std::unordered_set<int64_t> used_ids = {root_id};
                // 再帰にすると、深い入れ子のファイルでスタックがあふれる。
                std::vector<PendingBlendTree> pending = {{.id = root_id}};
                for (size_t next = 0; next < pending.size(); ++next)
                {
                    const PendingBlendTree item = pending[next];
                    const ParsedDocument& document = *this->Find(item.id, BLEND_TREE_CLASS_ID);
                    this->line = document.line;
                    BlendTreeDesc tree;
                    tree.name = this->ReadString(document.GetBody(), "m_Name");
                    const std::string owner = std::format("状態 {} の Blend Tree {}", state_name, tree.name);
                    const std::string problem = this->ReadBlendTreeSettings(document.GetBody(), tree);
                    const bool is_usable = !item.is_discarded && problem.empty();
                    if (!item.is_discarded && !problem.empty())
                    {
                        this->Warn(std::format("{}: {}", owner, problem));
                    }
                    const int32_t index = static_cast<int32_t>(trees.size());
                    tree.children = this->ReadBlendTreeChildren(document.GetBody(), owner, is_usable ? index : -1,
                                                                used_ids, pending);
                    if (item.parent >= 0)
                    {
                        trees[static_cast<size_t>(item.parent)].children[item.child].blend_tree = first_index + index;
                    }
                    if (is_usable)
                    {
                        trees.push_back(std::move(tree));
                    }
                    else if (item.parent >= 0)
                    {
                        // 使えない木も、外の木の中では重みを持つ。
                        trees.push_back(BlendTreeDesc{.name = std::move(tree.name)});
                    }
                }
                this->line = state_line;
                if (trees.empty())
                {
                    return -1;
                }
                std::ranges::move(trees, std::back_inserter(this->file.desc.blend_trees));
                return first_index;
            }

            // 使えない理由を返す。使えれば空。
            std::string ReadBlendTreeSettings(c4::yml::ConstNodeRef body, BlendTreeDesc& tree)
            {
                static_cast<void>(this->ReadNumber(body, "m_MinThreshold", 0.0f));
                static_cast<void>(this->ReadNumber(body, "m_MaxThreshold", 1.0f));
                static_cast<void>(this->ReadBool(body, "m_UseAutomaticThresholds", true));
                const std::string parameter = this->ReadString(body, "m_BlendParameter");
                const std::string parameter_y = this->ReadString(body, "m_BlendParameterY");
                if (this->ReadInt(body, "m_BlendType", 0) == DIRECT_BLEND_TYPE)
                {
                    return "種類 Direct は使えない";
                }
                tree.type = this->ReadEnum(body, "m_BlendType", BlendTreeType::Simple1D, {0, 1, 2, 3});
                tree.parameter_x = this->FindFloatParameter(parameter);
                if (tree.parameter_x < 0)
                {
                    return std::format("Float のパラメータ {} が無い", parameter);
                }
                if (tree.type == BlendTreeType::Simple1D)
                {
                    return {};
                }
                tree.parameter_y = this->FindFloatParameter(parameter_y);
                return tree.parameter_y < 0 ? std::format("Float のパラメータ {} が無い", parameter_y) : std::string();
            }

            // tree_index は、読む木の添字。-1 なら使わない木で、警告を出さず、下の木も捨てる。
            std::vector<BlendTreeChildDesc> ReadBlendTreeChildren(c4::yml::ConstNodeRef body, const std::string& owner,
                                                                  int32_t tree_index,
                                                                  std::unordered_set<int64_t>& used_ids,
                                                                  std::vector<PendingBlendTree>& pending)
            {
                std::vector<BlendTreeChildDesc> children;
                for (const c4::yml::ConstNodeRef element : this->ReadMaps(body, "m_Childs"))
                {
                    const size_t number = children.size();
                    const RawReference motion = this->ReadAssetReference(element, "m_Motion");
                    BlendTreeChildDesc& child = children.emplace_back();
                    child.motion = motion.asset;
                    child.threshold = this->ReadNumber(element, "m_Threshold", child.threshold);
                    child.position = this->ReadPosition(element);
                    child.speed = this->ReadNumber(element, "m_TimeScale", child.speed);
                    std::string problem;
                    if (child.speed == 0.0f)
                    {
                        child.speed = MIN_CHILD_SPEED;
                        if (!(motion.asset == AssetRef{}))
                        {
                            problem = std::format("の Speed が 0（{} にする）", MIN_CHILD_SPEED);
                        }
                    }
                    if (this->Find(motion.local_id, BLEND_TREE_CLASS_ID) != nullptr)
                    {
                        // 自分を指す木で終わらなくなるのを防ぐ。
                        if (used_ids.insert(motion.local_id).second)
                        {
                            pending.push_back({.id = motion.local_id,
                                               .parent = tree_index,
                                               .child = number,
                                               .is_discarded = tree_index < 0});
                        }
                        else
                        {
                            problem = "の Blend Tree は、もう使われている";
                        }
                    }
                    else if (motion.local_id != 0)
                    {
                        problem = std::format("の Motion が無い（fileID {}）", motion.local_id);
                    }
                    if (tree_index >= 0 && !problem.empty())
                    {
                        this->Warn(std::format("{}: 子 {} {}", owner, number, problem));
                    }
                }
                return children;
            }

            Float2 ReadPosition(c4::yml::ConstNodeRef child)
            {
                if (!IsContainer(child, "m_Position") && GetText(child, "m_Position").empty())
                {
                    return {};
                }
                const c4::yml::ConstNodeRef position = child["m_Position"];
                if (!position.is_map())
                {
                    this->Fail(this->line, "m_Position が辞書でない");
                    return {};
                }
                return {this->ReadNumber(position, "x", 0.0f), this->ReadNumber(position, "y", 0.0f)};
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

            std::vector<AnimatorEntryTransitionDesc> ReadEntryTransitions(const ParsedDocument& owner)
            {
                std::vector<AnimatorEntryTransitionDesc> transitions;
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
                        transitions.push_back(
                            {.destination = *index, .conditions = this->ResolveConditions(conditions, name)});
                    }
                }
                return transitions;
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

            // 無いときと、Float でないときは -1。
            [[nodiscard]] int32_t FindFloatParameter(std::string_view name) const
            {
                const int32_t index = this->FindParameter(name);
                return index >= 0 && this->file.desc.parameters[index].type == AnimatorParameterType::Float ? index
                                                                                                            : -1;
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

            void Warn(const std::string& message)
            {
                this->file.warnings.push_back(this->warning_prefix + message);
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
            // 読んでいるレイヤーの状態だけ。
            std::unordered_map<int64_t, int32_t> state_indices;
            // どれかのレイヤーが使った、状態の並びと状態の fileID。
            std::unordered_set<int64_t> used_layer_ids;
            // 上のレイヤーを読むあいだだけ、レイヤーの名前。
            std::string warning_prefix;
            // 読んでいるドキュメントの区切りの行。
            uint32_t line = 0;
            AnimatorControllerFile file;
            std::optional<AnimatorControllerError> error;
        };
    }

    AnimatorLayerView GetLayer(const AnimatorControllerDesc& controller, size_t layer)
    {
        if (layer == 0)
        {
            return {.states = controller.states,
                    .any_state_transitions = controller.any_state_transitions,
                    .entry_transitions = controller.entry_transitions,
                    .default_state = controller.default_state};
        }
        const AnimatorLayerDesc& upper = controller.upper_layers.at(layer - 1);
        return {.states = upper.states,
                .any_state_transitions = upper.any_state_transitions,
                .entry_transitions = upper.entry_transitions,
                .default_state = upper.default_state};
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
