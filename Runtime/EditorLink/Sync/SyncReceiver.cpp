#include "pch.h"
#include "EditorLink/Sync/SyncReceiver.h"

#include "Asset/AssetGuid.h"
#include "Core/Assert.h"
#include "Core/Hash64.h"
#include "Core/Log.h"
#include "Core/TerminateHandler.h"
#include "RenderPipeline/Volume/VolumeProfileDigest.h"
#include "RenderPipeline/Volume/VolumeProfileLoader.h"
#include "Scene/DocumentDigest.h"
#include "Scene/SceneDigest.h"
#include "Scene/SceneManager.h"
#include "Scene/WorldSwap.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        constexpr std::string_view CATEGORY = "EditorLink";

        bool IsSyncCommand(std::string_view type)
        {
            return type == SyncBegin::TYPE_NAME || type == SyncDoc::TYPE_NAME || type == SyncChunk::TYPE_NAME ||
                   type == SyncEnd::TYPE_NAME || type == DigestCheck::TYPE_NAME || type == DocPatch::TYPE_NAME ||
                   type == DocSet::TYPE_NAME;
        }

        SyncDocumentKind MakeVolumeProfileKind()
        {
            SyncDocumentKind kind;
            kind.load = [](std::string_view yaml) {
                auto profile = RenderPipeline::ParseVolumeProfile(yaml);
                if (!profile)
                {
                    LogWarning(CATEGORY, std::format("Volume Profile を読めない（{} 行目）: {}", profile.error().line,
                                                     profile.error().message));
                    return Asset::LoadedAsset{};
                }
                return Asset::LoadedAsset{
                    .data = std::make_shared<const RenderPipeline::VolumeProfile>(std::move(*profile)),
                    .byte_size = yaml.size()};
            };
            kind.digest = [](const void* data) {
                return RenderPipeline::ComputeVolumeProfileDigest(
                    *static_cast<const RenderPipeline::VolumeProfile*>(data));
            };
            return kind;
        }
    }

    RejectCode ToRejectCode(Scene::SceneError error) noexcept
    {
        switch (error)
        {
        case Scene::SceneError::DuplicateGuid:
            return RejectCode::DuplicateGuid;
        case Scene::SceneError::UnknownEntity:
            return RejectCode::UnknownEntity;
        case Scene::SceneError::HierarchyCycle:
            return RejectCode::HierarchyCycle;
        case Scene::SceneError::UnknownType:
            return RejectCode::UnknownType;
        case Scene::SceneError::UnknownComponent:
            return RejectCode::UnknownComponent;
        case Scene::SceneError::UnknownField:
            return RejectCode::UnknownField;
        case Scene::SceneError::BadValue:
            return RejectCode::BadValue;
        case Scene::SceneError::EpochStale:
            return RejectCode::EpochStale;
        case Scene::SceneError::Internal:
            return RejectCode::Internal;
        }
        return RejectCode::Internal;
    }

    SyncReceiver::SyncReceiver(Scene::SceneHolder& scene_holder, Asset::AssetCache::NowFunction now)
        : holder(scene_holder), cache(std::move(now))
    {
        this->kinds[RenderPipeline::VOLUME_PROFILE_KIND] = MakeVolumeProfileKind();
    }

    SyncReceiver::~SyncReceiver() = default;

    void SyncReceiver::RegisterDocumentKind(std::string kind, SyncDocumentKind handler)
    {
        this->kinds[std::move(kind)] = std::move(handler);
    }

    bool SyncReceiver::Receive(const Envelope& envelope)
    {
        if (envelope.kind != MessageKind::Command)
        {
            return false;
        }
        if (!SceneCommandApplier::IsDocumentCommand(envelope.type) && !IsSyncCommand(envelope.type))
        {
            return false;
        }
        this->queue.push_back(envelope);
        return true;
    }

    void SyncReceiver::ApplyFrame(int32_t frame_index)
    {
        this->current_frame = frame_index;
        if (this->staged_scene)
        {
            this->CompleteSwap();
        }

        while (!this->queue.empty())
        {
            const Envelope envelope = std::move(this->queue.front());
            this->queue.pop_front();
            try
            {
                if (this->Handle(envelope))
                {
                    break;
                }
            }
            catch (const std::bad_alloc&)
            {
                throw;
            }
            catch (...)
            {
                LogError(CATEGORY, std::format("{} の処理で例外が出た: {}", envelope.type,
                                               DescribeException(std::current_exception())));
                this->RequestResync(ResyncReason::InternalError);
            }
        }

        if (this->ack_pending)
        {
            Ack ack;
            ack.epoch = this->epoch;
            ack.applied = this->last_seq;
            ack.rejected = std::move(this->rejected);
            ack.frame_index = frame_index;
            this->outgoing.push_back(MakeEnvelope(ack));
            this->rejected.clear();
            this->ack_pending = false;
        }
        if (this->scene_manager != nullptr)
        {
            // SyncEnd と再生の命令を同じフレームに受けると、再生の始まりの Scene は、まだ前の Scene になる。
            this->scene_manager->SetScenePending(this->staged_scene != nullptr);
        }
    }

    void SyncReceiver::LogDiscarded(std::string_view type, Scene::SceneError error)
    {
        const uint32_t bit = 1u << static_cast<uint32_t>(error);
        if ((this->discarded_kinds & bit) != 0)
        {
            return;
        }
        this->discarded_kinds |= bit;
        LogInfo(CATEGORY,
                std::format("切り替えたあとのシーンに当てられない命令を捨てた: {}（{}）。同じ種類は、次から出さない",
                            type, SceneCommandApplier::DescribeError(error)));
    }

    void SyncReceiver::SetSceneManager(Scene::SceneManager* manager)
    {
        this->scene_manager = manager;
    }

    void SyncReceiver::SetCommandAppliedObserver(CommandAppliedObserver observer)
    {
        this->applied_observer = std::move(observer);
    }

    void SyncReceiver::SetPrefabSource(Asset::PrefabTextSource source, Asset::ScriptTypeSource scripts)
    {
        this->prefab_source = std::move(source);
        this->script_source = std::move(scripts);
    }

    std::vector<Envelope> SyncReceiver::TakeOutgoing()
    {
        return std::exchange(this->outgoing, {});
    }

    Scene::Scene& SyncReceiver::GetScene()
    {
        return this->holder.Get();
    }

    int32_t SyncReceiver::GetEpoch() const noexcept
    {
        return this->epoch;
    }

    int32_t SyncReceiver::GetLastAppliedSeq() const noexcept
    {
        return this->last_seq;
    }

    std::shared_ptr<const void> SyncReceiver::FindDocument(std::string_view kind, std::string_view guid) const
    {
        const auto found = this->live_documents.find(guid);
        if (found == this->live_documents.end() || found->second.kind != kind)
        {
            return nullptr;
        }
        return found->second.handle.GetData();
    }

    Asset::AssetCache& SyncReceiver::GetAssetCache() noexcept
    {
        return this->cache;
    }

    int64_t SyncReceiver::ComputeDigest(uint32_t& entity_count)
    {
        return this->ComputeDigestFor(this->holder.Get(), this->live_documents, &this->digest_cache, entity_count);
    }

    int64_t SyncReceiver::ComputeDigestFor(Scene::Scene& scene, const DocumentSet& documents,
                                           Scene::SceneDigestCache* used_cache, uint32_t& entity_count)
    {
        Scene::DocumentDigestRegistry registry;
        for (const auto& [kind, handler] : this->kinds)
        {
            registry.Register(kind, [&documents, &kind, &handler](std::string_view guid) -> std::optional<uint64_t> {
                const auto found = documents.find(guid);
                if (found == documents.end() || found->second.kind != kind)
                {
                    return std::nullopt;
                }
                const auto data = found->second.handle.GetData();
                return data ? std::optional<uint64_t>(handler.digest(data.get())) : std::nullopt;
            });
        }
        const Scene::SceneDigest digest = Scene::ComputeSceneDigest(scene, &registry, used_cache);
        entity_count = digest.entity_count;
        return static_cast<int64_t>(digest.value);
    }

    bool SyncReceiver::Handle(const Envelope& envelope)
    {
        if (envelope.type == SyncBegin::TYPE_NAME)
        {
            this->HandleSyncBegin(envelope);
        }
        else if (envelope.type == SyncDoc::TYPE_NAME)
        {
            this->HandleSyncDoc(envelope);
        }
        else if (envelope.type == SyncChunk::TYPE_NAME)
        {
            this->HandleSyncChunk(envelope);
        }
        else if (envelope.type == SyncEnd::TYPE_NAME)
        {
            return this->HandleSyncEnd(envelope);
        }
        else if (envelope.type == DigestCheck::TYPE_NAME)
        {
            this->HandleDigestCheck(envelope);
        }
        else
        {
            this->HandleDocumentCommand(envelope);
        }
        return false;
    }

    void SyncReceiver::HandleDocumentCommand(const Envelope& envelope)
    {
        const int64_t command_epoch = envelope.epoch.value_or(this->epoch);
        if (command_epoch < this->epoch)
        {
            // 古い epoch の命令は、全体送り直しの前に出されて遅れて着いたもの。適用はせず、今の epoch も止めない
            // （epoch_dead を立てず、後続の今の epoch の命令は適用され続ける）。rejected に EpochStale で入れて返す
            // （ack の rejected で返す）。
            LogWarning(CATEGORY,
                       std::format("古い epoch（{}）の命令を断った。今の epoch は {}", command_epoch, this->epoch));
            this->rejected.push_back(
                {.seq = static_cast<int32_t>(envelope.seq.value_or(0)), .code = RejectCode::EpochStale});
            this->ack_pending = true;
            return;
        }
        if (command_epoch > this->epoch)
        {
            // 入れ替え前の先の epoch の命令は、SyncEnd のあとの次のフレームまでキューに残るので、ここへは来ない。
            // 来たら、今の epoch で受け取れない命令なので、全体送り直しを求める。
            this->RequestResync(ResyncReason::EpochStale);
            return;
        }
        if (this->epoch_dead)
        {
            return;
        }
        const int64_t seq = envelope.seq.value_or(static_cast<int64_t>(this->last_seq) + 1);
        if (seq != static_cast<int64_t>(this->last_seq) + 1)
        {
            this->RequestResync(ResyncReason::SeqGap);
            return;
        }

        this->last_seq = static_cast<int32_t>(seq);
        this->ack_pending = true;
        if (envelope.type == DocPatch::TYPE_NAME || envelope.type == DocSet::TYPE_NAME)
        {
            // ドキュメントの値の変更は、シーンではなく描画側のドキュメント（Material）へ渡す。
            if (this->ApplyDocumentEdit(envelope))
            {
                if (this->applied_observer)
                {
                    this->applied_observer(this->last_seq, this->current_frame, envelope.type);
                }
            }
            else
            {
                this->rejected.push_back({.seq = this->last_seq, .code = RejectCode::BadValue});
            }
            return;
        }
        Scene::Scene& scene = this->holder.Get();
        // 切り替えたあとは、編集中のシーンと実行中のシーンの中身が違う。当てられない命令は、断らずに捨てる。
        // 断ると、エディタが全体を送り直して、再生中のシーンを編集中のシーンで置き換えてしまう。
        const bool discards_failures = this->scene_manager != nullptr && this->scene_manager->HasSwitched(scene);
        const auto result = discards_failures ? this->applier.Apply(scene, envelope, ApplyFailureLog::None)
                                              : this->applier.Apply(scene, envelope);
        if (!result && discards_failures)
        {
            this->LogDiscarded(envelope.type, result.error());
        }
        else if (!result)
        {
            this->rejected.push_back({.seq = this->last_seq, .code = ToRejectCode(result.error())});
        }
        else if (this->applied_observer)
        {
            this->applied_observer(this->last_seq, this->current_frame, envelope.type);
        }
    }

    bool SyncReceiver::ApplyDocumentEdit(const Envelope& envelope)
    {
        if (envelope.type == DocPatch::TYPE_NAME)
        {
            const auto message = ReadMessage<DocPatch>(envelope);
            if (!message || !this->patch_handler)
            {
                return false;
            }
            return this->patch_handler(*message);
        }
        const auto message = ReadMessage<DocSet>(envelope);
        if (!message || !this->set_handler)
        {
            return false;
        }
        return this->set_handler(*message);
    }

    void SyncReceiver::SetDocumentEditHandlers(DocPatchHandler on_patch, DocSetHandler on_set)
    {
        this->patch_handler = std::move(on_patch);
        this->set_handler = std::move(on_set);
    }

    void SyncReceiver::HandleSyncBegin(const Envelope& envelope)
    {
        const auto message = ReadMessage<SyncBegin>(envelope);
        if (!message)
        {
            LogWarning(CATEGORY, "SyncBegin を読めない。無視する");
            return;
        }
        // 前の全体送りが途中なら捨てる。今のワールドは、SyncEnd が合うまで残る。
        Staging next;
        next.epoch = message->epoch;
        this->staging = std::move(next);
    }

    void SyncReceiver::HandleSyncDoc(const Envelope& envelope)
    {
        const auto message = ReadMessage<SyncDoc>(envelope);
        if (!message || !this->staging || this->staging->epoch != message->epoch || this->staging->failure)
        {
            return;
        }
        const auto kind = this->kinds.find(message->kind);
        const auto guid = Asset::AssetGuid::Parse(message->guid);
        if (!guid)
        {
            this->FailStaging(SyncFailCode::BadDoc, std::format("ドキュメントの GUID が読めない: {}", message->guid));
            return;
        }
        if (kind == this->kinds.end())
        {
            // Material や Render Pipeline Asset のように、シーンの digest に入らず、描画側が持つアセットは、
            // つなぎ直しの全体送りで、保存していない編集を DocSet と同じ経路で反映する。
            // 読めなくても、全体送りは止めない。
            if (!this->set_handler ||
                !this->set_handler(DocSet{.guid = message->guid, .kind = message->kind, .body = message->yaml}))
            {
                LogWarning(CATEGORY,
                           std::format("{} を反映できない（{}）。ファイルの内容を使う", message->kind, message->guid));
            }
            return;
        }
        // 新しいワールドの参照を先に増やす。同じ内容は読み込み直さない（古いワールドを捨てたあとも残る）。
        const Asset::AssetKey key{.guid = *guid, .file_id = 0};
        Asset::AssetHandle handle =
            this->cache.Acquire(key, Hash64(message->yaml), [&] { return kind->second.load(message->yaml); });
        if (!handle.IsValid())
        {
            this->FailStaging(SyncFailCode::BadDoc,
                              std::format("ドキュメントを読めない: {} {}", message->kind, message->guid));
            return;
        }
        this->staging->documents[message->guid] = DocumentEntry{.kind = message->kind, .handle = std::move(handle)};
    }

    void SyncReceiver::HandleSyncChunk(const Envelope& envelope)
    {
        const auto message = ReadMessage<SyncChunk>(envelope);
        if (!message || !this->staging || this->staging->epoch != message->epoch || this->staging->failure)
        {
            return;
        }
        if (message->index != this->staging->next_chunk_index)
        {
            this->FailStaging(SyncFailCode::BadEntity, std::format("SyncChunk の番号が飛んだ（{} の次に {}）",
                                                                   this->staging->next_chunk_index, message->index));
            return;
        }
        ++this->staging->next_chunk_index;
        this->staging->yaml += message->yaml;
    }

    bool SyncReceiver::HandleSyncEnd(const Envelope& envelope)
    {
        const auto message = ReadMessage<SyncEnd>(envelope);
        if (!message || !this->staging || this->staging->epoch != message->epoch)
        {
            LogWarning(CATEGORY, "対応する SyncBegin の無い SyncEnd を受けた。無視する");
            return false;
        }
        Staging finished = std::move(*this->staging);
        this->staging.reset();
        if (finished.failure)
        {
            this->outgoing.push_back(MakeEnvelope(*finished.failure));
            return false;
        }

        auto built = Scene::RebuildFromSceneYaml(finished.yaml, this->prefab_source, this->script_source);
        if (!built)
        {
            SyncFailed failed{.epoch = finished.epoch,
                              .code = SyncFailCode::BadEntity,
                              .detail = std::format("{} 行目: {}", built.error().line, built.error().message)};
            this->outgoing.push_back(MakeEnvelope(failed));
            return false;
        }

        uint32_t entity_count = 0;
        const int64_t digest = this->ComputeDigestFor(**built, finished.documents, nullptr, entity_count);
        if (static_cast<int64_t>(entity_count) != message->entity_count)
        {
            SyncFailed failed{.epoch = finished.epoch,
                              .code = SyncFailCode::CountMismatch,
                              .detail = std::format("エンティティの数が合わない（届いた {}、作った {}）",
                                                    message->entity_count, entity_count)};
            this->outgoing.push_back(MakeEnvelope(failed));
            return false;
        }
        if (digest != message->digest)
        {
            SyncFailed failed{.epoch = finished.epoch,
                              .code = SyncFailCode::DigestMismatch,
                              .detail =
                                  std::format("digest が合わない（エディタ {:016x}、ランタイム {:016x}）",
                                              static_cast<uint64_t>(message->digest), static_cast<uint64_t>(digest))};
            this->outgoing.push_back(MakeEnvelope(failed));
            return false;
        }

        this->staged_scene = std::move(*built);
        this->staged_documents = std::move(finished.documents);
        this->staged_epoch = finished.epoch;
        return true;
    }

    void SyncReceiver::HandleDigestCheck(const Envelope& envelope)
    {
        const auto message = ReadMessage<DigestCheck>(envelope);
        if (!message || message->epoch != this->epoch || this->epoch_dead)
        {
            return;
        }
        uint32_t entity_count = 0;
        const int64_t digest = this->ComputeDigest(entity_count);
        DigestResult result;
        result.epoch = this->epoch;
        result.seq = message->seq;
        result.entity_count = static_cast<int32_t>(entity_count);
        result.digest = digest;
        result.match =
            message->seq == this->last_seq && result.entity_count == message->entity_count && digest == message->digest;
        this->outgoing.push_back(MakeEnvelope(result));
    }

    void SyncReceiver::CompleteSwap()
    {
        this->holder.Replace(std::move(this->staged_scene));
        this->staged_scene.reset();
        // 新しいワールドの参照は、SyncDoc で先に増やしてある。古い世代の参照は、ここで手放す。
        this->live_documents = std::move(this->staged_documents);
        this->staged_documents.clear();
        this->epoch = this->staged_epoch;
        this->last_seq = 0;
        this->epoch_dead = false;
        this->rejected.clear();
        this->ack_pending = false;
        this->discarded_kinds = 0;
        this->cache.Collect();
        this->outgoing.push_back(MakeEnvelope(SyncApplied{.epoch = this->epoch}));
    }

    void SyncReceiver::FailStaging(SyncFailCode code, std::string detail)
    {
        this->staging->failure = SyncFailed{.epoch = this->staging->epoch, .code = code, .detail = std::move(detail)};
        this->staging->documents.clear();
        this->staging->yaml.clear();
    }

    void SyncReceiver::RequestResync(ResyncReason reason)
    {
        if (this->epoch_dead)
        {
            return;
        }
        this->epoch_dead = true;
        this->outgoing.push_back(MakeEnvelope(NeedResync{.epoch = this->epoch, .reason = reason}));
    }
}
