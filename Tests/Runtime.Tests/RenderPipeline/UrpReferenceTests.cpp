#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestData.h"
#include "Core/Reflection/TypeRegistry.h"
#include "RenderPipeline/PostProcess/PostProcessPass.h"

// URP 6.7 の参照（Tests/Data/urp_reference.json）と、型情報と PP の実行順を比べる。
namespace
{
    nlohmann::json LoadReference()
    {
        const std::string path = SDEngine::Tests::TestDataPath("urp_reference.json");
        std::ifstream stream(std::filesystem::path(std::u8string(path.begin(), path.end())), std::ios::binary);
        REQUIRE(stream.good());
        return nlohmann::json::parse(stream);
    }

    std::string Join(const std::set<std::string>& names)
    {
        std::string text;
        for (const std::string& name : names)
        {
            text += text.empty() ? name : ", " + name;
        }
        return text;
    }

    // expected に有って actual に無い名前と、その逆を比べ、違いをログに出す。一致すれば true。
    bool CompareSets(const std::string& label, const std::set<std::string>& expected,
                     const std::set<std::string>& actual)
    {
        std::set<std::string> missing;
        std::set<std::string> extra;
        std::ranges::set_difference(expected, actual, std::inserter(missing, missing.end()));
        std::ranges::set_difference(actual, expected, std::inserter(extra, extra.end()));
        if (!missing.empty())
        {
            MESSAGE(label << " に足りない名前: " << Join(missing));
        }
        if (!extra.empty())
        {
            MESSAGE(label << " に余った名前: " << Join(extra));
        }
        return missing.empty() && extra.empty();
    }

    // 拡張と、テスト用やほかの拡張の型の登録名。比べる集合から外す。
    std::set<std::string> ExcludedRegistrations(const nlohmann::json& reference)
    {
        std::set<std::string> names;
        for (const nlohmann::json& entry : reference["extensions"])
        {
            const std::string name = entry["registeredAs"].get<std::string>();
            if (!name.empty())
            {
                names.insert(name);
            }
        }
        for (const nlohmann::json& entry : reference["excludedRegistrations"])
        {
            names.insert(entry["name"].get<std::string>());
        }
        return names;
    }
}

TEST_CASE("UrpReference: every item in urp_reference.json has a source URL")
{
    const nlohmann::json reference = LoadReference();
    size_t count = 0;
    for (const char* section : {"overrides", "executionOrder", "excludedSteps", "extensions", "excludedRegistrations"})
    {
        REQUIRE(reference.contains(section));
        REQUIRE(reference[section].is_array());
        for (const nlohmann::json& entry : reference[section])
        {
            const std::string name = entry.value("name", "");
            const std::string source = entry.value("source", "");
            INFO(section << " の " << name);
            CHECK_FALSE(name.empty());
            CHECK(source.starts_with("https://"));
            ++count;
        }
    }
    CHECK(reference["overrides"].size() == 18);
    CHECK(count > 18);
}

TEST_CASE("UrpReference: the registered Volume overrides have the URP 6.7 class and field names")
{
    const nlohmann::json reference = LoadReference();
    const std::set<std::string> excluded = ExcludedRegistrations(reference);

    std::map<std::string, std::set<std::string>> expected;
    for (const nlohmann::json& entry : reference["overrides"])
    {
        expected[entry["name"].get<std::string>()] = entry["fields"].get<std::set<std::string>>();
    }
    std::map<std::string, std::set<std::string>> actual;
    for (const SDEngine::ComponentTypeInfo& info : SDEngine::TypeRegistry::Get().GetVolumeOverrides())
    {
        if (excluded.contains(info.type_name))
        {
            continue;
        }
        std::set<std::string>& fields = actual[info.type_name];
        for (const SDEngine::FieldInfo& field : info.fields)
        {
            fields.insert(field.name);
        }
    }

    std::set<std::string> expected_types;
    std::set<std::string> actual_types;
    for (const auto& [name, fields] : expected)
    {
        expected_types.insert(name);
    }
    for (const auto& [name, fields] : actual)
    {
        actual_types.insert(name);
    }
    CHECK(CompareSets("Volume のオーバーライドの型", expected_types, actual_types));

    for (const auto& [name, fields] : expected)
    {
        const auto found = actual.find(name);
        if (found != actual.end())
        {
            CHECK_MESSAGE(CompareSets(name + " のフィールド", fields, found->second), name);
        }
    }
}

TEST_CASE("UrpReference: the post-processing execution order matches URP 6.7, including the order inside the LUT")
{
    const nlohmann::json reference = LoadReference();

    std::vector<std::string> expected;
    for (const nlohmann::json& entry : reference["executionOrder"])
    {
        expected.push_back(entry["name"].get<std::string>());
    }
    const std::vector<std::string> actual = SDEngine::RenderPipeline::PostProcessPass::GetExecutionOrder();

    const std::set<std::string> expected_names(expected.begin(), expected.end());
    const std::set<std::string> actual_names(actual.begin(), actual.end());
    const bool same_names = CompareSets("実行順", expected_names, actual_names);

    bool same_order = expected.size() == actual.size();
    if (!same_order)
    {
        MESSAGE("実行順の数が違う: 参照 " << expected.size() << "、実装 " << actual.size());
    }
    for (size_t i = 0; i < std::max(expected.size(), actual.size()); ++i)
    {
        const std::string want = i < expected.size() ? expected[i] : "(無し)";
        const std::string got = i < actual.size() ? actual[i] : "(無し)";
        if (want != got)
        {
            MESSAGE("実行順の " << i << " 番目が違う: 参照 " << want << "、実装 " << got);
            same_order = false;
        }
    }
    CHECK(same_names);
    CHECK(same_order);
}

TEST_CASE("UrpReference: each execution order step names an override, or an override field, in the reference")
{
    const nlohmann::json reference = LoadReference();
    std::map<std::string, std::set<std::string>> overrides;
    for (const nlohmann::json& entry : reference["overrides"])
    {
        overrides[entry["name"].get<std::string>()] = entry["fields"].get<std::set<std::string>>();
    }
    for (const nlohmann::json& entry : reference["executionOrder"])
    {
        const std::string name = entry["name"].get<std::string>();
        const size_t dot = name.find('.');
        const std::string type = name.substr(0, dot);
        INFO(name);
        const auto found = overrides.find(type);
        REQUIRE(found != overrides.end());
        if (dot != std::string::npos)
        {
            CHECK(found->second.contains(name.substr(dot + 1)));
        }
    }
}
