#include "pch.h"

#include "Asset/Vrm/VrmNodeConstraint.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "Core/Log.h"
#include "Core/Result.h"

namespace SDEngine::Asset
{
    namespace
    {
        constexpr std::string_view CONSTRAINT_EXTENSION = "VRMC_node_constraint";

        struct NamedAxis
        {
            std::string_view name;
            Float3 axis;
        };

        // 軸の向きを逆にしても、ねじりの結果は同じなので、Z を反転しない。
        constexpr std::array ROLL_AXES = {NamedAxis{"X", {1, 0, 0}}, NamedAxis{"Y", {0, 1, 0}},
                                          NamedAxis{"Z", {0, 0, 1}}};

        // glTF は右手系で、エンジンは Z を反転した左手系。
        constexpr std::array AIM_AXES = {NamedAxis{"PositiveX", {1, 0, 0}},  NamedAxis{"NegativeX", {-1, 0, 0}},
                                         NamedAxis{"PositiveY", {0, 1, 0}},  NamedAxis{"NegativeY", {0, -1, 0}},
                                         NamedAxis{"PositiveZ", {0, 0, -1}}, NamedAxis{"NegativeZ", {0, 0, 1}}};

        struct ConstraintKind
        {
            std::string_view name;
            VrmConstraintType type;
            // 軸が要らない種類は空。
            std::string_view axis_key;
            std::span<const NamedAxis> axes;
        };

        constexpr std::array KINDS = {ConstraintKind{"roll", VrmConstraintType::Roll, "rollAxis", ROLL_AXES},
                                      ConstraintKind{"aim", VrmConstraintType::Aim, "aimAxis", AIM_AXES},
                                      ConstraintKind{"rotation", VrmConstraintType::Rotation, {}, {}}};

        const nlohmann::json* Find(const nlohmann::json& object, std::string_view key)
        {
            const auto found = object.find(key);
            return found == object.end() ? nullptr : &*found;
        }

        // 失敗は、最初に見つけた理由だけを返す。
        Result<VrmNodeConstraint, std::string> ReadConstraint(const nlohmann::json& extension, uint32_t node,
                                                              size_t node_count)
        {
            if (!extension.is_object())
            {
                return std::unexpected(std::format("{} がオブジェクトではない", CONSTRAINT_EXTENSION));
            }
            const nlohmann::json* version = Find(extension, "specVersion");
            if (version == nullptr || !version->is_string() || version->get<std::string>() != "1.0")
            {
                return std::unexpected("specVersion が 1.0 ではない");
            }
            const nlohmann::json* constraint = Find(extension, "constraint");
            if (constraint == nullptr || !constraint->is_object())
            {
                return std::unexpected("constraint がオブジェクトではない");
            }
            const ConstraintKind* kind = nullptr;
            for (const ConstraintKind& candidate : KINDS)
            {
                if (!constraint->contains(candidate.name))
                {
                    continue;
                }
                if (kind != nullptr)
                {
                    return std::unexpected("制約の種類が 2 つ以上ある");
                }
                kind = &candidate;
            }
            if (kind == nullptr)
            {
                return std::unexpected("roll、aim、rotation のどれも無い");
            }
            const nlohmann::json& body = *Find(*constraint, kind->name);
            if (!body.is_object())
            {
                return std::unexpected(std::format("{} がオブジェクトではない", kind->name));
            }

            VrmNodeConstraint result{.type = kind->type, .node = node};
            const nlohmann::json* source = Find(body, "source");
            if (source == nullptr || !source->is_number_integer())
            {
                return std::unexpected("source が整数ではない");
            }
            const int64_t source_index = source->get<int64_t>();
            if (source_index < 0 || source_index >= static_cast<int64_t>(node_count))
            {
                return std::unexpected("source が nodes の範囲の外");
            }
            if (source_index == static_cast<int64_t>(node))
            {
                return std::unexpected("source が自分自身");
            }
            result.source = static_cast<uint32_t>(source_index);

            if (!kind->axes.empty())
            {
                const nlohmann::json* axis = Find(body, kind->axis_key);
                if (axis == nullptr || !axis->is_string())
                {
                    return std::unexpected(std::format("{} が文字列ではない", kind->axis_key));
                }
                const auto named = std::ranges::find(kind->axes, axis->get<std::string>(), &NamedAxis::name);
                if (named == kind->axes.end())
                {
                    return std::unexpected(std::format("{} の名前が違う", kind->axis_key));
                }
                result.axis = named->axis;
            }

            if (const nlohmann::json* weight = Find(body, "weight"))
            {
                if (!weight->is_number())
                {
                    return std::unexpected("weight が数値ではない");
                }
                const double value = weight->get<double>();
                if (!(value >= 0.0 && value <= 1.0))
                {
                    return std::unexpected("weight が 0〜1 の外");
                }
                result.weight = static_cast<float>(value);
            }
            return result;
        }

        void WarnSkipped(uint32_t node, std::string_view reason)
        {
            LogWarning(std::format("VRM のノード {} の制約は使わない: {}", node, reason));
        }

        // 値がオブジェクトでない制約の拡張がありそうかを、文字の並びだけで見る。
        // 正しい VRM で、JSON を読み直す時間を払わないため。誤って true を返しても、呼ぶ側が JSON を読んで確かめる。
        bool MayHaveNonObjectExtension(std::string_view text)
        {
            constexpr std::string_view SPACES = " \t\r\n";
            const std::string key = std::format("\"{}\"", CONSTRAINT_EXTENSION);
            for (size_t at = text.find(key); at != std::string_view::npos; at = text.find(key, at + 1))
            {
                size_t next = text.find_first_not_of(SPACES, at + key.size());
                if (next == std::string_view::npos || text[next] != ':')
                {
                    continue;
                }
                next = text.find_first_not_of(SPACES, next + 1);
                if (next != std::string_view::npos && text[next] != '{')
                {
                    return true;
                }
            }
            return false;
        }

        // node と、その祖先を動かす制約の番号を足す。owners は、ノードから制約の番号への表（無ければ -1）。
        void AddChainOwners(int32_t node, std::span<const int32_t> parents, std::span<const int32_t> owners,
                            std::vector<uint32_t>& out)
        {
            // 親子が循環した入力でも終わるように、たどる段の数を限る。
            for (size_t steps = 0; node >= 0 && static_cast<size_t>(node) < parents.size() && steps < parents.size();
                 ++steps)
            {
                const int32_t owner = owners[static_cast<size_t>(node)];
                if (owner >= 0)
                {
                    out.push_back(static_cast<uint32_t>(owner));
                }
                node = parents[static_cast<size_t>(node)];
            }
        }

        // 頼る相手を先に並べる。constraints はノードの番号の順。
        std::vector<VrmNodeConstraint> SortByDependency(const std::vector<VrmNodeConstraint>& constraints,
                                                        std::span<const int32_t> parents)
        {
            std::vector<int32_t> owners(parents.size(), -1);
            for (size_t i = 0; i < constraints.size(); ++i)
            {
                owners[constraints[i].node] = static_cast<int32_t>(i);
            }
            std::vector<std::vector<uint32_t>> dependencies(constraints.size());
            for (size_t i = 0; i < constraints.size(); ++i)
            {
                const VrmNodeConstraint& constraint = constraints[i];
                if (constraint.type == VrmConstraintType::Aim)
                {
                    // 向きは、2 つの骨の根から見た位置で決まる。
                    AddChainOwners(static_cast<int32_t>(constraint.source), parents, owners, dependencies[i]);
                    AddChainOwners(parents[constraint.node], parents, owners, dependencies[i]);
                }
                else if (owners[constraint.source] >= 0)
                {
                    dependencies[i].push_back(static_cast<uint32_t>(owners[constraint.source]));
                }
            }

            std::vector<VrmNodeConstraint> sorted;
            sorted.reserve(constraints.size());
            std::vector<bool> is_placed(constraints.size(), false);
            const auto find_ready = [&]() -> std::optional<size_t> {
                for (size_t i = 0; i < constraints.size(); ++i)
                {
                    if (!is_placed[i] &&
                        std::ranges::all_of(dependencies[i], [&](uint32_t other) { return is_placed[other]; }))
                    {
                        return i;
                    }
                }
                return std::nullopt;
            };
            while (const std::optional<size_t> ready = find_ready())
            {
                is_placed[*ready] = true;
                sorted.push_back(constraints[*ready]);
            }
            for (size_t i = 0; i < constraints.size(); ++i)
            {
                if (!is_placed[i])
                {
                    WarnSkipped(constraints[i].node, "循環しているか、循環する制約に頼っている");
                }
            }
            return sorted;
        }
    }

    std::vector<VrmNodeConstraint> ReadNodeConstraints(const nlohmann::json& root, std::span<const int32_t> parents)
    {
        const nlohmann::json* nodes = root.is_object() ? Find(root, "nodes") : nullptr;
        if (nodes == nullptr || !nodes->is_array())
        {
            return {};
        }
        std::vector<VrmNodeConstraint> constraints;
        const size_t node_count = std::min(nodes->size(), parents.size());
        for (size_t i = 0; i < node_count; ++i)
        {
            const nlohmann::json& node = (*nodes)[i];
            const nlohmann::json* extensions = node.is_object() ? Find(node, "extensions") : nullptr;
            const nlohmann::json* extension =
                extensions != nullptr && extensions->is_object() ? Find(*extensions, CONSTRAINT_EXTENSION) : nullptr;
            if (extension == nullptr)
            {
                continue;
            }
            const auto index = static_cast<uint32_t>(i);
            if (const auto constraint = ReadConstraint(*extension, index, node_count))
            {
                constraints.push_back(*constraint);
            }
            else
            {
                WarnSkipped(index, constraint.error());
            }
        }
        return SortByDependency(constraints, parents);
    }

    std::optional<std::vector<std::byte>> RemoveNonObjectConstraintExtensions(std::span<const std::byte> glb)
    {
        // GLB は、12 バイトのヘッダ（magic、version、全体の長さ）のあとに、JSON のチャンク（長さ、種類、中身）が続く。
        constexpr size_t TOTAL_LENGTH_OFFSET = 8;
        constexpr size_t JSON_LENGTH_OFFSET = 12;
        constexpr size_t JSON_TYPE_OFFSET = 16;
        constexpr size_t JSON_OFFSET = 20;
        constexpr uint32_t GLB_MAGIC = 0x46546C67;
        constexpr uint32_t JSON_CHUNK_TYPE = 0x4E4F534A;
        constexpr size_t CHUNK_ALIGNMENT = 4;

        const auto read_u32 = [&glb](size_t offset) {
            uint32_t value = 0;
            std::memcpy(&value, glb.data() + offset, sizeof(value));
            return value;
        };
        if (glb.size() < JSON_OFFSET || read_u32(0) != GLB_MAGIC || read_u32(JSON_TYPE_OFFSET) != JSON_CHUNK_TYPE)
        {
            return std::nullopt;
        }
        const size_t json_length = read_u32(JSON_LENGTH_OFFSET);
        if (json_length > glb.size() - JSON_OFFSET)
        {
            return std::nullopt;
        }
        const std::string_view text(reinterpret_cast<const char*>(glb.data()) + JSON_OFFSET, json_length);
        if (!MayHaveNonObjectExtension(text))
        {
            return std::nullopt;
        }
        nlohmann::json root = nlohmann::json::parse(text, nullptr, false);
        if (!root.is_object() || !root.contains("nodes") || !root["nodes"].is_array())
        {
            return std::nullopt;
        }

        bool is_changed = false;
        nlohmann::json& nodes = root["nodes"];
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            nlohmann::json& node = nodes[i];
            if (!node.is_object() || !node.contains("extensions") || !node["extensions"].is_object())
            {
                continue;
            }
            nlohmann::json& extensions = node["extensions"];
            const auto found = extensions.find(CONSTRAINT_EXTENSION);
            if (found == extensions.end() || found->is_object())
            {
                continue;
            }
            extensions.erase(found);
            WarnSkipped(static_cast<uint32_t>(i), std::format("{} がオブジェクトではない", CONSTRAINT_EXTENSION));
            is_changed = true;
        }
        if (!is_changed)
        {
            return std::nullopt;
        }

        // チャンクの長さは 4 の倍数にする。JSON のチャンクは、空白で埋める。
        std::string json_text = root.dump();
        json_text.resize((json_text.size() + CHUNK_ALIGNMENT - 1) / CHUNK_ALIGNMENT * CHUNK_ALIGNMENT, ' ');
        const std::span<const std::byte> rest = glb.subspan(JSON_OFFSET + json_length);
        std::vector<std::byte> cleaned(JSON_OFFSET + json_text.size() + rest.size());
        const auto write_u32 = [&cleaned](size_t offset, size_t value) {
            const auto narrow = static_cast<uint32_t>(value);
            std::memcpy(cleaned.data() + offset, &narrow, sizeof(narrow));
        };
        std::memcpy(cleaned.data(), glb.data(), JSON_OFFSET);
        write_u32(TOTAL_LENGTH_OFFSET, cleaned.size());
        write_u32(JSON_LENGTH_OFFSET, json_text.size());
        std::memcpy(cleaned.data() + JSON_OFFSET, json_text.data(), json_text.size());
        if (!rest.empty())
        {
            std::memcpy(cleaned.data() + JSON_OFFSET + json_text.size(), rest.data(), rest.size());
        }
        return cleaned;
    }
}
