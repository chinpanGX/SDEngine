#pragma once

#include <cmath>
#include <concepts>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <source_location>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "Asset/SceneFile.h"
#include "Core/EngineApi.h"
#include "Core/Guid.h"
#include "Core/Reflection/FieldJson.h"
#include "Core/Result.h"
#include "Scene/KeyCode.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"

namespace SDEngine::Testing
{
    struct TestFailure
    {
        std::string file;
        uint32_t line = 0;
        std::string message;
    };

    // テストの残りを実行せずに終えるときに投げる。理由は、投げる前に RecordTestFailure で記録する。
    // std::exception を継がないのは、テストの中の catch (const std::exception&) で止まらないようにするため。
    struct TestAborted
    {
    };

    // EditMode のテスト 1 つに渡すもの。作ったシーンは、テストが終わるまでこのクラスが持つ。
    class EditContext
    {
      public:
        EditContext(std::filesystem::path project_directory, Asset::PrefabTextSource prefabs,
                    Asset::ScriptTypeSource scripts);
        EditContext(const EditContext&) = delete;
        EditContext& operator=(const EditContext&) = delete;

        // 呼ぶたびに、新しいシーンを作る。前に返したシーンも残る。
        [[nodiscard]] Scene::Scene& CreateScene();
        // path は、プロジェクトの根からの相対パス（UTF-8）。読めなければ、失敗を記録して TestAborted を投げる。
        [[nodiscard]] Scene::Scene& LoadScene(std::string_view path);

      private:
        std::filesystem::path project_directory;
        Asset::PrefabTextSource prefabs;
        Asset::ScriptTypeSource scripts;
        std::vector<std::unique_ptr<Scene::Scene>> scenes;
    };

    using EditTestFunction = void (*)(EditContext&);

    struct EditTest
    {
        std::string assembly;
        std::string name;
        std::string file;
        uint32_t line = 0;
        EditTestFunction function = nullptr;
    };

    // assembly は、function のあるモジュールのファイル名（拡張子を除く）。
    SDENGINE_API bool RegisterEditTest(std::string_view name, std::string_view file, uint32_t line,
                                       EditTestFunction function);
    [[nodiscard]] SDENGINE_API std::span<const EditTest> GetEditTests();

    // PlayMode のテスト 1 つに渡すもの。シーンを読んだあとの状態で渡す。
    // どの関数も純粋仮想なのは、中身が exe にあり、テストの DLL はエンジンの DLL だけとリンクするため。
    class PlayContext
    {
      public:
        PlayContext() = default;
        PlayContext(const PlayContext&) = delete;
        PlayContext& operator=(const PlayContext&) = delete;
        virtual ~PlayContext() = default;

        // frame_count フレーム進める。1 フレームの経過時間は 1/60 秒。0 なら何もしない。
        virtual void Step(uint32_t frame_count) = 0;
        [[nodiscard]] virtual Scene::Scene& GetScene() = 0;

        // 押したキーとボタンは、離すまで押されたまま。入れられない値は、チェックの失敗として記録し、入力に入れない。
        // location は、失敗に呼び出した行を記録するためのもの。テストを書く人は渡さない。
        virtual void PressKey(Scene::KeyCode key, std::source_location location = std::source_location::current()) = 0;
        virtual void ReleaseKey(Scene::KeyCode key,
                                std::source_location location = std::source_location::current()) = 0;
        // button は 0 が左、1 が右、2 が中。
        virtual void PressMouseButton(int32_t button,
                                      std::source_location location = std::source_location::current()) = 0;
        virtual void ReleaseMouseButton(int32_t button,
                                        std::source_location location = std::source_location::current()) = 0;
        // 画素。右と下が正。次の 1 フレームだけに入る。続けて呼ぶと足し合わせる。
        virtual void MoveMouse(int32_t dx, int32_t dy) = 0;
        // 1 目盛りが 1。奥へ回すと正。次の 1 フレームだけに入る。続けて呼ぶと足し合わせる。
        virtual void ScrollWheel(float steps) = 0;
        // 確定した文字を送る。text は UTF-8。1 字ずつ、次の 1 フレームだけに入る。
        virtual void TypeText(std::string_view text) = 0;
        // 日本語入力の変換中の文字を送る。空なら、変換の終わり。target_begin と target_end は、変換している文節の
        // バイトの位置。カーソルは、文字の終わりに置く。
        virtual void SetComposition(std::string_view text, uint32_t target_begin = 0, uint32_t target_end = 0) = 0;
    };

    using PlayTestFunction = void (*)(PlayContext&);

    struct PlayTest
    {
        std::string assembly;
        std::string name;
        std::string file;
        uint32_t line = 0;
        // プロジェクトの根からの相対パス（UTF-8）。
        std::string scene_path;
        PlayTestFunction function = nullptr;
    };

    // assembly は、function のあるモジュールのファイル名（拡張子を除く）。
    SDENGINE_API bool RegisterPlayTest(std::string_view name, std::string_view file, uint32_t line,
                                       std::string_view scene_path, PlayTestFunction function);
    [[nodiscard]] SDENGINE_API std::span<const PlayTest> GetPlayTests();

    // プロジェクトの根からの相対パス（UTF-8）のシーンを読む。失敗の message は「シーンを読めない: <path>: <理由>」
    // の全体なので、呼ぶ側は文を足さない。line は、ファイルを開けないときは 0。
    // prefabs と scripts に既定の値が無いのは、省くと Prefab
    // とスクリプトのコンポーネントが、エラーにならずに欠けるため。
    [[nodiscard]] Result<void, Scene::SceneLoadError> LoadSceneFile(Scene::Scene& scene,
                                                                    const std::filesystem::path& project_directory,
                                                                    std::string_view path,
                                                                    const Asset::PrefabTextSource& prefabs,
                                                                    const Asset::ScriptTypeSource& scripts);
    SDENGINE_API void RecordTestFailure(std::string_view file, uint32_t line, std::string message);
    // 貯めた失敗を返し、空に戻す。
    [[nodiscard]] SDENGINE_API std::vector<TestFailure> TakeTestFailures();

    template <typename T>
    concept JsonTextValue = requires(const T& value) {
        { FieldToJson(value) } -> std::same_as<nlohmann::json>;
    };

    // 失敗のメッセージに出す値の文字。文字にできない型は、ここでコンパイルエラーにする。
    // 値を出さずに比べると、失敗の理由が読めないため。
    template <typename T>
        requires std::formattable<T, char> || std::same_as<T, Guid> || JsonTextValue<T> || std::is_enum_v<T>
    [[nodiscard]] std::string ToTestText(const T& value)
    {
        if constexpr (std::formattable<T, char>)
        {
            return std::format("{}", value);
        }
        else if constexpr (std::same_as<T, Guid>)
        {
            return value.ToString();
        }
        else if constexpr (JsonTextValue<T>)
        {
            return FieldToJson(value).dump();
        }
        else
        {
            return std::format("{}", std::to_underlying(value));
        }
    }

    // チェックのマクロの中身。引数を関数で受けるのは、式を 1 回だけ評価するため。
    template <typename T>
        requires requires(T&& value) { static_cast<bool>(std::forward<T>(value)); }
    void CheckTrue(T&& value, std::string_view expression, std::string_view file, uint32_t line)
    {
        if (!static_cast<bool>(std::forward<T>(value)))
        {
            RecordTestFailure(file, line, std::string(expression));
        }
    }

    template <typename A, typename B>
        requires requires(const A& left, const B& right) {
            static_cast<bool>(left == right);
            { ToTestText(left) } -> std::same_as<std::string>;
            { ToTestText(right) } -> std::same_as<std::string>;
        }
    void CheckEqual(const A& left, const B& right, std::string_view left_expression, std::string_view right_expression,
                    std::string_view file, uint32_t line)
    {
        if (!static_cast<bool>(left == right))
        {
            RecordTestFailure(file, line,
                              std::format("{} == {}（左 {}、右 {}）", left_expression, right_expression,
                                          ToTestText(left), ToTestText(right)));
        }
    }

    template <typename A, typename B, typename C>
        requires std::is_arithmetic_v<A> && std::is_arithmetic_v<B> && std::is_arithmetic_v<C>
    void CheckNear(A left, B right, C tolerance, std::string_view left_expression, std::string_view right_expression,
                   std::string_view file, uint32_t line)
    {
        const double difference = std::abs(static_cast<double>(left) - static_cast<double>(right));
        // NaN は、どの比較も偽になる。合格の式を否定する形にして、NaN を失敗にする。
        if (!(difference <= static_cast<double>(tolerance)))
        {
            RecordTestFailure(file, line,
                              std::format("{} ≒ {}（左 {}、右 {}、許容値 {}）", left_expression, right_expression,
                                          ToTestText(left), ToTestText(right), ToTestText(tolerance)));
        }
    }
}

#if defined(SDENGINE_TEST_ASSEMBLY)

// テストを書く。続けて { ... } に本体を書く。本体の中では、EditContext を ctx で使える。
// ctx に [[maybe_unused]] を付けるのは、ctx を使わないテストで警告を出さないため。
#define SDENGINE_TEST(Name)                                                                                            \
    static void sd_test_##Name(::SDEngine::Testing::EditContext& ctx);                                                 \
    [[maybe_unused]] static const bool sd_test_registered_##Name =                                                     \
        ::SDEngine::Testing::RegisterEditTest(#Name, __FILE__, __LINE__, &sd_test_##Name);                             \
    static void sd_test_##Name([[maybe_unused]] ::SDEngine::Testing::EditContext& ctx)

// PlayMode のテストを書く。ScenePath は、プロジェクトの根からの相対パス。本体の中では、PlayContext を ctx で使える。
#define SDENGINE_PLAY_TEST(Name, ScenePath)                                                                            \
    static void sd_play_test_##Name(::SDEngine::Testing::PlayContext& ctx);                                            \
    [[maybe_unused]] static const bool sd_play_test_registered_##Name =                                                \
        ::SDEngine::Testing::RegisterPlayTest(#Name, __FILE__, __LINE__, ScenePath, &sd_play_test_##Name);             \
    static void sd_play_test_##Name([[maybe_unused]] ::SDEngine::Testing::PlayContext& ctx)

// 失敗しても、テストの残りの行は実行する。
#define SDENGINE_CHECK(...) ::SDEngine::Testing::CheckTrue((__VA_ARGS__), #__VA_ARGS__, __FILE__, __LINE__)
#define SDENGINE_CHECK_EQ(a, b) ::SDEngine::Testing::CheckEqual((a), (b), #a, #b, __FILE__, __LINE__)
// 数だけを受ける。ベクトルは、要素ごとに書く。
#define SDENGINE_CHECK_NEAR(a, b, tolerance)                                                                           \
    ::SDEngine::Testing::CheckNear((a), (b), (tolerance), #a, #b, __FILE__, __LINE__)

#else

// テスト用でないアセンブリでは、マクロを使った場所で理由を出す。ヘッダの全体を #error にしないのは、
// エンジンの中のコードも、このヘッダの型を使うため。
#define SDENGINE_TEST_ASSEMBLY_ONLY                                                                                    \
    static_assert(false, "SDENGINE_TEST などは、testAssembly が真のアセンブリだけで使える")

// 関数の頭を続けるのは、本体の { ... } の構文エラーで、上の理由が埋もれないようにするため。
#define SDENGINE_TEST(Name)                                                                                            \
    SDENGINE_TEST_ASSEMBLY_ONLY;                                                                                       \
    static void sd_test_##Name([[maybe_unused]] ::SDEngine::Testing::EditContext& ctx)
#define SDENGINE_PLAY_TEST(Name, ScenePath)                                                                            \
    SDENGINE_TEST_ASSEMBLY_ONLY;                                                                                       \
    static void sd_play_test_##Name([[maybe_unused]] ::SDEngine::Testing::PlayContext& ctx)
#define SDENGINE_CHECK(...) SDENGINE_TEST_ASSEMBLY_ONLY
#define SDENGINE_CHECK_EQ(a, b) SDENGINE_TEST_ASSEMBLY_ONLY
#define SDENGINE_CHECK_NEAR(a, b, tolerance) SDENGINE_TEST_ASSEMBLY_ONLY

#endif
