#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Asset/BuildSceneListFile.h"
#include "Asset/SceneFile.h"
#include "Core/Guid.h"
#include "Scene/PlayController.h"

namespace SDEngine::Scene
{
    class Scene;

    // プロジェクトの根からのパスで、シーンの YAML を引く。読めなければ nullopt。
    using SceneTextSource = std::function<std::optional<std::string>(std::string_view path)>;

    // project_root の下のファイルを読む関数を作る。絶対パスと、`..` を含むパスは読まない。
    [[nodiscard]] SceneTextSource MakeSceneTextSource(std::filesystem::path project_root);

    struct SceneInfo
    {
        // 拡張子の無いファイル名。
        std::string name;
        // プロジェクトの根からのパス。保存していないシーンは空。
        std::string path;
        // 書き出すシーンの一覧の、オンの行の番号。一覧に無ければ -1。
        int32_t build_index = -1;
    };

    enum class SceneEventType : uint8_t
    {
        Unloaded,
        Loaded,
    };

    struct SceneEvent
    {
        SceneEventType type = SceneEventType::Loaded;
        SceneInfo scene;
    };

    struct SceneManagerSources
    {
        SceneTextSource scenes;
        Asset::PrefabTextSource prefabs;
        Asset::ScriptTypeSource scripts;
        // SceneManager より長く残す。
        const Asset::BuildSceneList* build_scenes = nullptr;
    };

    // 再生中に、スクリプトの依頼でシーンを切り替える。Scene は 1 つのまま使い続け、中のエンティティを入れ替える。
    // 切り替えの無いフレームでは、ヒープを確保しない。
    class SceneManager
    {
      public:
        // スクリプトが使う。メインスレッドで、システムの Update から呼ぶ。
        // 書き出すシーンの一覧のオンの行から、名前（拡張子の無いファイル名）、パス、番号で引く。
        // その場では切り替えず、次に進むフレームの先頭で、頼まれた順に切り替える。
        // 一覧に無ければ、エラーをログに出して何もしない。再生していないときは、警告を出して何もしない。
        void LoadScene(std::string_view name_or_path);
        void LoadScene(int32_t build_index);
        [[nodiscard]] const SceneInfo& GetActiveScene() const noexcept;
        // このフレームの先頭で閉じたシーンと読んだシーン。切り替えたフレームのあいだだけ入っている。
        [[nodiscard]] std::span<const SceneEvent> GetSceneEvents() const noexcept;

        // ランタイムが使う。
        void SetSources(SceneManagerSources sources);
        // 再生を始めたときのシーン。SetSources のあとに呼ぶ（一覧から番号を引くため）。
        void SetStartScene(std::string path);
        // SystemRunner が、フレームの先頭で、どのシステムよりも先に呼ぶ。
        // 読めないシーンは、エラーをログに出して、今のシーンを変えない。std::bad_alloc だけは外へ投げる。
        void BeginFrame(Scene& scene, const FrameAdvance& advance);
        // 起動してからの、成功した切り替えの回数。描画の側が、履歴を捨てるかを決めるために比べる。
        [[nodiscard]] uint32_t GetSwitchCount() const noexcept;

      private:
        struct Request
        {
            std::string path;
            int32_t build_index = -1;
        };

        void Switch(Scene& scene, const Request& request);
        [[nodiscard]] std::optional<Asset::SceneFileData> ReadScene(const std::string& path) const;
        [[nodiscard]] bool Build(Scene& scene, const Asset::SceneFileData& file, const std::string& path) const;
        void DestroyRoots(Scene& scene);

        SceneManagerSources sources;
        SceneInfo start_scene;
        SceneInfo active_scene;
        std::vector<SceneEvent> events;
        std::vector<Request> pending;
        // 実行中の依頼。例外が外へ出ても同じ依頼をくり返さないように、pending から移してから行う。
        std::vector<Request> running;
        std::vector<Guid> roots;
        uint64_t scene_id = 0;
        uint32_t load_count = 0;
        uint32_t switch_count = 0;
        bool is_playing = false;
    };
}
