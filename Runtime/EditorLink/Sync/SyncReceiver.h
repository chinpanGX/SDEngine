#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "Asset/AssetCache.h"
#include "Asset/SceneFile.h"
#include "Core/StringHash.h"
#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/Protocol/Messages.h"
#include "EditorLink/SceneCommandApplier.h"
#include "Scene/Scene.h"
#include "Scene/SceneDigest.h"
#include "Scene/SceneHolder.h"

namespace SDEngine::Scene
{
    class SceneManager;
}

namespace SDEngine::EditorLink
{
    // SyncDoc で届くドキュメント 1 種類の読み方（VolumeProfile、Material）。
    struct SyncDocumentKind
    {
        // ファイルと同じ YAML の文字列から、中身を作る。読めなかったときは data が null。
        std::function<Asset::LoadedAsset(std::string_view yaml)> load;
        // 読んだ中身の digest（HashDocument の値）。
        std::function<uint64_t(const void* data)> digest;
    };

    // エディタからの同期のメッセージ（ドキュメントの命令、全体送り直し、digest の確認）を受けて、フレームの先頭で
    // 順に反映する。
    // 使い方: 受信のたびに Receive、フレームの先頭で ApplyFrame、返事は TakeOutgoing で取って送る。
    // Scene を持つのは SceneHolder で、ここは Scene& を持たない（入れ替えのあとの Scene を毎回 holder から引く）。
    class SyncReceiver
    {
      public:
        // now は、アセットの保持（参照が 0 のあとの 30 秒）に使う時計。空なら steady_clock。
        // 作った時点の epoch は 1（空のワールド。SyncBegin が来るまで、epoch 1 の命令は seq 1 から受ける）。
        explicit SyncReceiver(Scene::SceneHolder& scene_holder, Asset::AssetCache::NowFunction now = {});
        SyncReceiver(const SyncReceiver&) = delete;
        SyncReceiver& operator=(const SyncReceiver&) = delete;
        ~SyncReceiver();

        // ドキュメントの種類を足す。VolumeProfile は作ったときに入っている。同じ種類を 2 回足すと上書きする。
        void RegisterDocumentKind(std::string kind, SyncDocumentKind handler);

        // 受け取ったメッセージが、この受け手のものなら true（ドキュメントの命令、SyncBegin、SyncDoc、SyncChunk、
        // SyncEnd、DigestCheck）。反映は ApplyFrame まで待つ。ほかのメッセージは false で、何もしない。
        bool Receive(const Envelope& envelope);

        // フレームの先頭で呼ぶ。待っている入れ替えを済ませ、受けたメッセージを届いた順に反映する。
        // SyncEnd が合えば、そこで止めて（残りは次のフレーム）次のフレームの先頭で入れ替える。
        // 命令を反映したフレームは、Ack を 1 つ作る。frame_index は Ack に載せる値。
        // 返す Envelope は TakeOutgoing で取る。
        void ApplyFrame(int32_t frame_index = 0);

        // ApplyFrame が作った返事（Ack、SyncApplied、SyncFailed、NeedResync、DigestResult）を作った順に返し、空にする。
        [[nodiscard]] std::vector<Envelope> TakeOutgoing();

        // ドキュメントの命令を反映できたときに呼ぶ関数（遅れの測定が、反映したフレームの番号を記録するため）。
        // 引数は、命令の seq、ApplyFrame に渡された frame_index、命令の型名。反映できなかった命令では呼ばない。
        // 空にすると呼ばない。メインスレッドの ApplyFrame の中で呼ぶ。
        using CommandAppliedObserver = std::function<void(int32_t seq, int32_t frame_index, std::string_view type)>;
        void SetCommandAppliedObserver(CommandAppliedObserver observer);

        // 全体送りのシーンの PrefabInstance を展開するときに、元の Prefab の YAML を GUID から引く関数。
        // 空のままなら、どのインスタンスも「Missing Prefab」になる。
        // scripts は、元の Prefab の中の m_Script の型を、.h の GUID から引く関数。
        void SetPrefabSource(Asset::PrefabTextSource source, Asset::ScriptTypeSource scripts = {});

        // DocPatch、DocSet を反映する関数（Material の編集。保存していない内容を描画へ見せる）。true を返せば反映済み、
        // false は断る（rejected に BadValue で入れて返す）。空のままなら、どちらも断る。メインスレッドの
        // ApplyFrame の中で呼ぶ。
        using DocPatchHandler = std::function<bool(const DocPatch& patch)>;
        using DocSetHandler = std::function<bool(const DocSet& set)>;
        void SetDocumentEditHandlers(DocPatchHandler on_patch, DocSetHandler on_set);

        // 渡すと、スクリプトがシーンを切り替えたあとは、実行中のシーンに当てられない命令を断らずに捨てる。
        // 編集中のシーンと実行中のシーンの中身が違うため。呼ぶ側が持ち続ける。渡さなければ、いつも断る。
        void SetSceneManager(Scene::SceneManager* manager);

        // 今のシーン。ApplyFrame で替わることがあるので、毎回呼ぶ。
        [[nodiscard]] Scene::Scene& GetScene();

        [[nodiscard]] int32_t GetEpoch() const noexcept;
        [[nodiscard]] int32_t GetLastAppliedSeq() const noexcept;

        // いま持っているドキュメント（入れ替えが済んだ世代のもの）。無ければ null。型は呼ぶ側が戻す。
        [[nodiscard]] std::shared_ptr<const void> FindDocument(std::string_view kind, std::string_view guid) const;

        [[nodiscard]] Asset::AssetCache& GetAssetCache() noexcept;

        // 今のワールドの digest を、持っているドキュメントを含めて計算する。
        [[nodiscard]] int64_t ComputeDigest(uint32_t& entity_count);

      private:
        struct DocumentEntry
        {
            std::string kind;
            Asset::AssetHandle handle;
        };

        // 毎フレームの引き（Volume の Profile）で文字列を作らないよう、string_view で探せるようにする。
        using DocumentSet = std::unordered_map<std::string, DocumentEntry, StringHash, std::equal_to<>>;

        struct Staging
        {
            int32_t epoch = 0;
            std::string yaml;
            int32_t next_chunk_index = 0;
            DocumentSet documents;
            std::optional<SyncFailed> failure;
        };

        // true を返したら、このフレームの処理を止める（SyncEnd が合ったとき）。
        bool Handle(const Envelope& envelope);
        void HandleDocumentCommand(const Envelope& envelope);
        // DocPatch、DocSet を、登録された関数へ渡す。反映できなければ false。
        [[nodiscard]] bool ApplyDocumentEdit(const Envelope& envelope);
        void HandleSyncBegin(const Envelope& envelope);
        void HandleSyncDoc(const Envelope& envelope);
        void HandleSyncChunk(const Envelope& envelope);
        bool HandleSyncEnd(const Envelope& envelope);
        void HandleDigestCheck(const Envelope& envelope);
        void CompleteSwap();
        // 切り替えたあとに捨てた命令を、断りの種類ごとに 1 回だけログに出す。
        void LogDiscarded(std::string_view type, Scene::SceneError error);
        void FailStaging(SyncFailCode code, std::string detail);
        void RequestResync(ResyncReason reason);
        // used_cache は、同じ Scene を何度も計算するとき（今のシーン）に渡す。作りかけのシーンは null。
        [[nodiscard]] int64_t ComputeDigestFor(Scene::Scene& scene, const DocumentSet& documents,
                                               Scene::SceneDigestCache* used_cache, uint32_t& entity_count);

        Scene::SceneHolder& holder;
        Scene::SceneDigestCache digest_cache;
        Asset::AssetCache cache;
        SceneCommandApplier applier;
        std::unordered_map<std::string, SyncDocumentKind> kinds;
        std::deque<Envelope> queue;
        std::vector<Envelope> outgoing;

        CommandAppliedObserver applied_observer;
        Asset::PrefabTextSource prefab_source;
        Asset::ScriptTypeSource script_source;
        DocPatchHandler patch_handler;
        DocSetHandler set_handler;
        Scene::SceneManager* scene_manager = nullptr;
        // 切り替えたあとに捨てた命令の、断りの種類ごとの印。同じ種類のログを 1 回だけ出すために持つ。
        uint32_t discarded_kinds = 0;
        // ApplyFrame に渡された frame_index（ApplyFrame の間だけ使う）。
        int32_t current_frame = 0;

        int32_t epoch = 1;
        int32_t last_seq = 0;
        // SeqGap のあと、その epoch の残りを捨てる。
        bool epoch_dead = false;
        DocumentSet live_documents;

        std::optional<Staging> staging;
        std::unique_ptr<Scene::Scene> staged_scene;
        DocumentSet staged_documents;
        int32_t staged_epoch = 0;

        // このフレームの Ack に載せるもの。
        bool ack_pending = false;
        std::vector<RejectedCommand> rejected;
    };

    [[nodiscard]] RejectCode ToRejectCode(Scene::SceneError error) noexcept;
}
