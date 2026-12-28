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
    class Entity;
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

    enum class StartSceneContents : uint8_t
    {
        // 読み直しは、いつもファイルから。
        File,
        // 再生を始めたときの Scene の中身を使う。
        Captured,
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
        // entity と子孫を、切り替えで消さない。entity
        // は、生きているエンティティ。根でなければ、警告を出して何もしない。
        // 再生していないときも、警告を出して何もしない。
        void DontDestroyOnLoad(Entity entity);
        // Instantiate が返した GUID を、同じフレームに渡せる。印は、次のフレームの先頭で、切り替えの前に付ける。
        // そのときにエンティティが無ければ、何もしない。
        void DontDestroyOnLoad(const Guid& entity);
        [[nodiscard]] const SceneInfo& GetActiveScene() const noexcept;
        // このフレームの先頭で閉じたシーンと読んだシーン。切り替えたフレームのあいだだけ入っている。
        [[nodiscard]] std::span<const SceneEvent> GetSceneEvents() const noexcept;

        // ランタイムが使う。
        void SetSources(SceneManagerSources sources);
        // 再生を始めたときのシーン。SetSources のあとに呼ぶ（一覧から番号を引くため）。
        // Captured は、エディタの再生で使う。保存していない変更を、読み直しで失わないため。
        void SetStartScene(std::string path, StartSceneContents contents = StartSceneContents::File);
        // 今の scene で、1 回でも切り替えたか。全体送りで Scene が替わると偽に戻る。
        [[nodiscard]] bool HasSwitched(const Scene& scene) const noexcept;
        // 全体送りで作った Scene が、次のフレームの入れ替えを待っているか。SyncReceiver が毎フレーム渡す。既定は偽。
        void SetScenePending(bool is_pending) noexcept;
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

        void MarkPendingPersistent(Scene& scene);
        void Switch(Scene& scene, const Request& request);
        void CaptureStartScene(Scene& scene);
        [[nodiscard]] std::optional<Asset::SceneFileData> ReadScene(std::string_view path) const;
        [[nodiscard]] bool Build(Scene& scene, const Asset::SceneFileData& file, std::string_view path) const;
        // 切り替えで消さない印のある根は残す。
        void DestroyRoots(Scene& scene);

        SceneManagerSources sources;
        SceneInfo start_scene;
        SceneInfo active_scene;
        std::vector<SceneEvent> events;
        std::vector<Request> pending;
        // 実行中の依頼。例外が外へ出ても同じ依頼をくり返さないように、pending から移してから行う。
        std::vector<Request> running;
        // GUID で頼まれた、切り替えで消さないエンティティ。
        std::vector<Guid> pending_persistent;
        std::vector<Guid> roots;
        uint64_t scene_id = 0;
        uint32_t load_count = 0;
        uint32_t switch_count = 0;
        bool is_playing = false;
        StartSceneContents start_contents = StartSceneContents::File;
        // 再生を始めたときの、最初のシーンの YAML。取っていなければ空。
        std::string start_text;
        // 再生を始めたあと、まだ中身を取っていない。
        bool needs_capture = false;
        bool is_scene_pending = false;
        bool has_switched = false;
    };
}
