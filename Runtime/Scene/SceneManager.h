#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Asset/BuildSceneListFile.h"
#include "Asset/SceneFile.h"
#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"
#include "Scene/Physics/MeshShapeRequests.h"
#include "Scene/PlayController.h"
#include "Scene/RenderSettings.h"

namespace SDEngine::Scene
{
    class Entity;
    class ISceneAssetPreloader;
    class Scene;
    class SceneLoadOperation;

    // プロジェクトの根からのパスで、シーンの YAML を引く。読めなければ nullopt。
    using SceneTextSource = std::function<std::optional<std::string>(std::string_view path)>;

    // project_root の下のファイルを読む関数を作る。絶対パスと、`..` を含むパスは読まない。
    [[nodiscard]] SceneTextSource MakeSceneTextSource(std::filesystem::path project_root);

    enum class LoadSceneMode : uint8_t
    {
        // 今のシーンを全部閉じて、切り替える。
        Single,
        // 今のシーンを残して足す。
        Additive,
    };

    struct SceneInfo
    {
        // 拡張子の無いファイル名。
        std::string name;
        // プロジェクトの根からのパス。保存していないシーンは空。
        std::string path;
        // 書き出すシーンの一覧の、オンの行の番号。一覧に無ければ -1。
        int32_t build_index = -1;
        // 読み込みごとに違う番号。同じシーンを 2 つ足しても、違う値になる。始めのシーンは 0。
        uint32_t handle = 0;
        // エンティティを作り終えたら真。閉じる依頼を受けたら、すぐ偽。SceneEvent では、Loaded は真、Unloaded は偽。
        bool is_loaded = true;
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

    // ワーカースレッドが使う読む元。呼ぶたびに、アセットの表の写しから作る。
    struct SceneReadSources
    {
        SceneTextSource scenes;
        Asset::PrefabTextSource prefabs;
        Asset::ScriptTypeSource scripts;
    };

    struct SceneManagerSources
    {
        SceneTextSource scenes;
        Asset::PrefabTextSource prefabs;
        Asset::ScriptTypeSource scripts;
        // LoadSceneAsync のワーカーに渡す読む元を作る。メインスレッドで呼ぶ。
        // 返す関数は、メインスレッドが書き換える物（アセットの表など）を参照で持たない。
        // 空なら、scenes、prefabs、scripts の写しを使う。
        std::function<SceneReadSources()> make_read_sources;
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
        // mode が Additive なら、今のシーンを残して足す。同じシーンを何回でも足せる。今のシーンと環境の設定は
        // 変えない。Single は、足したシーンも全部閉じる。
        void LoadScene(std::string_view name_or_path, LoadSceneMode mode = LoadSceneMode::Single);
        void LoadScene(int32_t build_index, LoadSceneMode mode = LoadSceneMode::Single);
        // LoadScene と同じ引き方で、シーンを裏で読む。文書の読み込みと解析は、ワーカースレッドで行う。
        // エンティティは、読み終えたあとのフレームの先頭で作る。頼んだ順に 1 件ずつ進める。
        // 後ろに LoadScene の依頼があると、待ちを終わらせて、その場で作る。
        // 一覧に無い、または再生していなければ nullptr。
        [[nodiscard]] std::shared_ptr<SceneLoadOperation> LoadSceneAsync(std::string_view name_or_path,
                                                                         LoadSceneMode mode = LoadSceneMode::Single);
        [[nodiscard]] std::shared_ptr<SceneLoadOperation> LoadSceneAsync(int32_t build_index,
                                                                         LoadSceneMode mode = LoadSceneMode::Single);
        // target（handle で見分ける）を、次に進むフレームの先頭で閉じる。頼まれた順に、読み込みと同じ列で行う。
        // 今のシーンなら、残る先頭のシーンが、その場で今のシーンになる。scene は SystemContext の scene。
        // 読み終えた最後の 1 つは閉じられない。警告を出して nullptr を返す。再生していないときも同じ。
        // 読み込み中のシーンと、もう頼んだシーンでは、何もせずに nullptr。もう閉じたシーンは、エラーを出して nullptr。
        // 返した値の allowSceneActivation は効かない。
        // 今のシーンを閉じるときに、エンティティへ来たシーンの印を足す。Scene::ForEach<SceneMembership>
        // の中からは呼ばない。
        std::shared_ptr<SceneLoadOperation> UnloadSceneAsync(Scene& scene, const SceneInfo& target);
        // target（handle で見分ける）を、今のシーンにする。その場で替わる。scene は SystemContext の scene。
        // 新しく作るエンティティの入る先と、環境の設定の元が替わる。替える前の環境の設定は、前のシーンに残す。
        // 読み終えていないシーン、閉じている途中のシーン、一覧に無いシーン、すでに今のシーンでは、何も変えずに偽。
        // 再生していないときは、警告を出して偽。
        // 替えるときに、エンティティへ来たシーンの印を足す。Scene::ForEach<SceneMembership> の中からは呼ばない。
        bool SetActiveScene(Scene& scene, const SceneInfo& target);
        // 読み終えたシーン、読み込み中のシーン、閉じている途中のシーンの数。DontDestroyOnLoad
        // のエンティティは、シーンに数えない。
        [[nodiscard]] uint32_t GetSceneCount() const noexcept;
        // index は 0 から GetSceneCount() - 1。範囲の外は nullptr。次にシーンを読むか、閉じるか、頼むまで使える。
        [[nodiscard]] const SceneInfo* GetSceneAt(uint32_t index) const noexcept;
        // entity と子孫を、切り替えで消さない。entity
        // は、生きているエンティティ。根でなければ、警告を出して何もしない。
        // 再生していないときも、警告を出して何もしない。
        void DontDestroyOnLoad(Entity entity);
        // Instantiate が返した GUID を、同じフレームに渡せる。印は、次のフレームの先頭で、切り替えの前に付ける。
        // そのときにエンティティが無ければ、何もしない。
        void DontDestroyOnLoad(const Guid& entity);
        // 返した参照は、次にシーンを読むか、閉じるか、頼むまで使える。そのあとも使うなら、SceneInfo を写しておく。
        [[nodiscard]] const SceneInfo& GetActiveScene() const noexcept;
        // このフレームの先頭で閉じたシーンと読んだシーン。切り替えたフレームのあいだだけ入っている。
        [[nodiscard]] std::span<const SceneEvent> GetSceneEvents() const noexcept;

        // ランタイムが使う。
        void SetSources(SceneManagerSources sources);
        // 裏で読むシーンのモデルとテクスチャを、先に読む入口。無ければ、シーンの文書だけを裏で読む。
        // preloader は、nullptr を渡すまで残す。
        void SetAssetPreloader(ISceneAssetPreloader* preloader) noexcept;
        // 再生を始めたときのシーン。SetSources のあとに呼ぶ（一覧から番号を引くため）。
        // Captured は、エディタの再生で使う。保存していない変更を、読み直しで失わないため。
        void SetStartScene(std::string path, StartSceneContents contents = StartSceneContents::File);
        // 今の scene で、1 回でも切り替えたか。全体送りで Scene が替わると偽に戻る。
        // シーンを足すか閉じただけでも真になる。
        [[nodiscard]] bool HasSwitched(const Scene& scene) const noexcept;
        // 全体送りで作った Scene が、次のフレームの入れ替えを待っているか。SyncReceiver が毎フレーム渡す。既定は偽。
        void SetScenePending(bool is_pending) noexcept;
        // SystemRunner が、フレームの先頭で、どのシステムよりも先に呼ぶ。
        // 読めないシーンは、エラーをログに出して、今のシーンを変えない。std::bad_alloc だけは外へ投げる。
        void BeginFrame(Scene& scene, const FrameAdvance& advance);
        // 待っている LoadSceneAsync の依頼があるか。
        [[nodiscard]] bool HasPendingLoad() const noexcept
        {
            return !this->pending.empty();
        }
        // 読み終えたシーンの handle を、パスで引く。大文字と小文字は区別しない。
        // 同じパスが 2 つ以上あれば、GUID を付け直した数が最も少ないもの。同じ数なら、一覧で後の方。
        // 元の GUID のエンティティを持つ方に、編集を当てるため。
        [[nodiscard]] std::optional<uint32_t> FindLoadedScene(std::string_view path) const;
        // handle は、読み終えたシーンの値。今のシーンなら、scene の値を読み書きする。
        [[nodiscard]] const RenderSettings& GetRenderSettings(const Scene& scene, uint32_t handle) const;
        void SetRenderSettings(Scene& scene, uint32_t handle, const RenderSettings& settings);
        // 起動してからの、成功した切り替えの回数。描画の側が、履歴を捨てるかを決めるために比べる。
        // 重ねない切り替えだけを数える。シーンを足すか閉じても増えない。
        [[nodiscard]] uint32_t GetSwitchCount() const noexcept;

      private:
        // ワーカーと受け渡す状態。
        struct DocumentLoad;

        // 先に読む入口に渡す物。
        struct PreloadTargets
        {
            std::vector<AssetRef> references;
            std::vector<MeshShapeRequest> shapes;
        };

        struct Request
        {
            std::string path;
            int32_t build_index = -1;
            // 頼まれたときに決める、読み込みの番号。SceneInfo の handle と同じ値。閉じる依頼では使わない。
            uint32_t load_index = 0;
            LoadSceneMode mode = LoadSceneMode::Single;
            // LoadScene の依頼では空。
            std::shared_ptr<SceneLoadOperation> operation;
            // ワーカーが読んでいるあいだだけ持つ。
            std::shared_ptr<DocumentLoad> load;
            // 確かめの済んだ文書。
            std::optional<Asset::SceneFileData> file;
            // preloader の Begin を呼んで、Commit も Cancel もまだ呼んでいない。
            bool is_preloading = false;
            // 値があれば、その handle のシーンを閉じる依頼。
            std::optional<uint32_t> unload_handle;
        };

        struct LoadedScene
        {
            SceneInfo info;
            // 今のシーンでないあいだの、環境の設定。今のシーンの値は、Scene の GetRenderSettings が持つ。
            RenderSettings settings;
            // 読むときに、GUID を付け直したエンティティの数。0 なら、どれも元の GUID のまま。
            uint32_t remapped_count = 0;
        };

        void MarkPendingPersistent(Scene& scene);
        // 待っている依頼を、頼まれた順に進める。
        void AdvanceRequests(Scene& scene);
        // 依頼を列から外す。
        [[nodiscard]] Request TakeFrontRequest();
        void CancelRequests();
        void StartDocumentLoad(Request& request);
        // ワーカーの結果を受け取って確かめる。失敗したら、エラーの文を返す。
        [[nodiscard]] std::optional<std::string> ReceiveDocument(Request& request);
        void Switch(Scene& scene, const Request& request);
        // file のエンティティを scene に作る。作れなければ偽。
        [[nodiscard]] bool Activate(Scene& scene, const Request& request, Asset::SceneFileData& file);
        // 読む依頼を列に足し、読み込み中の行を一覧に足す。
        void AddLoadRequest(Asset::BuildSceneMatch match, LoadSceneMode mode,
                            std::shared_ptr<SceneLoadOperation> operation);
        [[nodiscard]] bool ActivateAdditive(Scene& scene, const Request& request, Asset::SceneFileData& file);
        // handle のシーンのエンティティを消して、一覧から外す。行が無いか、閉じる依頼を受けていなければ、何もしない。
        void Unload(Scene& scene, uint32_t handle);
        // 今のシーンを index の行に替える。印の無いエンティティは、替える前のシーンの物にする。
        void ChangeActiveScene(Scene& scene, size_t index);
        // 一覧を、始めのシーンの 1 件と、待っている読み込みの行に戻す。
        void ResetScenes();
        // 読めなかったシーンの行を、一覧から外す。
        void RemoveSceneRow(uint32_t handle);
        [[nodiscard]] size_t FindSceneRow(uint32_t handle) const noexcept;
        void CaptureStartScene(Scene& scene);
        [[nodiscard]] bool UsesStartText(std::string_view path) const;
        [[nodiscard]] SceneReadSources MakeReadSources() const;
        // メインスレッドで読む。失敗したら、エラーをログに出す。
        [[nodiscard]] std::optional<Asset::SceneFileData> ReadScene(std::string_view path) const;
        // 仮の Scene に作れることを確かめる。targets が空でなければ、先に読む物を集める。
        // 失敗したら、エラーの文を返す。
        [[nodiscard]] std::optional<std::string> VerifyScene(const Asset::SceneFileData& file, std::string_view path,
                                                             PreloadTargets* targets) const;
        [[nodiscard]] bool Build(Scene& scene, const Asset::SceneFileData& file, std::string_view path) const;
        // 切り替えで消さない印のある根は残す。
        void DestroyRoots(Scene& scene);

        SceneManagerSources sources;
        SceneInfo start_scene;
        // 並びは、頼まれた順。いつも 1 件以上ある。読み込み中と、閉じている途中のシーンも入る。
        std::vector<LoadedScene> scenes = std::vector<LoadedScene>(1);
        size_t active_index = 0;
        std::vector<SceneEvent> events;
        std::vector<Request> pending;
        ISceneAssetPreloader* preloader = nullptr;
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
