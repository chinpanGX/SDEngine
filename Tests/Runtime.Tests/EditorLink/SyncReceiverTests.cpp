#include <cstdint>
#include <memory>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/AssetCache.h"
#include "Common/SyncTestData.h"
#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/Protocol/Messages.h"
#include "EditorLink/Sync/SyncReceiver.h"
#include "Scene/Scene.h"
#include "Scene/SceneHolder.h"

namespace
{
    using namespace SDEngine::EditorLink;

    const char* const ENTITY_A = "000000000000000000000000000000a1";
    const char* const ENTITY_B = "000000000000000000000000000000b2";
    const char* const MISSING = "000000000000000000000000000000ff";

    struct Fixture
    {
        SDEngine::Scene::SceneHolder holder{std::make_unique<SDEngine::Scene::Scene>()};
        SyncReceiver receiver{holder};
        nlohmann::json expected = SDEngine::Tests::ReadSyncJson("digest_expected.json");
        std::string scene_yaml = SDEngine::Tests::ReadSyncData("digest_scene.scene");
        std::string profile_yaml = SDEngine::Tests::ReadSyncData("digest_profile.volumeprofile");

        void Send(const Envelope& envelope)
        {
            REQUIRE(this->receiver.Receive(envelope));
        }

        // 全体送りのメッセージ（SyncBegin から SyncEnd まで）を受け手に渡す。
        void SendWholeScene(int32_t epoch, int64_t digest, bool with_profile)
        {
            this->Send(MakeEnvelope(SyncBegin{.epoch = epoch, .reason = SyncReason::Manual, .entity_count = 4}));
            if (with_profile)
            {
                this->Send(MakeEnvelope(SyncDoc{.epoch = epoch,
                                                .guid = this->expected["profileGuid"].get<std::string>(),
                                                .kind = "VolumeProfile",
                                                .yaml = this->profile_yaml}));
            }
            // 2 つに分ける（ドキュメントの切れ目で）。
            const size_t split = this->scene_yaml.find("--- !u!1 &", 100);
            REQUIRE(split != std::string::npos);
            this->Send(MakeEnvelope(SyncChunk{.epoch = epoch, .index = 0, .yaml = this->scene_yaml.substr(0, split)}));
            this->Send(MakeEnvelope(SyncChunk{.epoch = epoch, .index = 1, .yaml = this->scene_yaml.substr(split)}));
            this->Send(MakeEnvelope(SyncEnd{.epoch = epoch, .entity_count = 4, .digest = digest}));
        }

        int64_t SceneDigest(bool with_profile) const
        {
            return SDEngine::Tests::HexToInt64(
                this->expected[with_profile ? "sceneDigestWithProfile" : "sceneDigest"].get<std::string>());
        }
    };

    Envelope Command(const char* type, nlohmann::json body, int32_t epoch, int32_t seq)
    {
        Envelope envelope;
        envelope.kind = MessageKind::Command;
        envelope.type = type;
        envelope.body = std::move(body);
        envelope.epoch = epoch;
        envelope.seq = seq;
        return envelope;
    }

    Envelope CreateCommand(const char* guid, int32_t seq)
    {
        return Command("CreateEntity",
                       {{"guid", guid}, {"parent", ""}, {"index", 0}, {"components", nlohmann::json::object()}}, 1,
                       seq);
    }

    template <typename T> std::vector<T> Take(SyncReceiver& receiver)
    {
        std::vector<T> found;
        for (const Envelope& envelope : receiver.TakeOutgoing())
        {
            if (envelope.type == T::TYPE_NAME)
            {
                found.push_back(*ReadMessage<T>(envelope));
            }
        }
        return found;
    }
}

// 受け入れ条件 2（FR-EDT-14）
TEST_CASE("one Ack per frame carries the last applied seq and the rejected commands")
{
    Fixture fixture;
    fixture.Send(CreateCommand(ENTITY_A, 1));
    fixture.Send(Command("SetFields",
                         {{"guid", MISSING}, {"component", "Transform"}, {"fields", nlohmann::json::object()}}, 1, 2));
    fixture.Send(CreateCommand(ENTITY_B, 3));
    CHECK(fixture.receiver.TakeOutgoing().empty());

    fixture.receiver.ApplyFrame(9);
    const auto outgoing = fixture.receiver.TakeOutgoing();
    REQUIRE(outgoing.size() == 1);
    const auto ack = ReadMessage<Ack>(outgoing[0]);
    REQUIRE(ack.has_value());
    CHECK(ack->applied == 3);
    CHECK(ack->epoch == 1);
    CHECK(ack->frame_index == 9);
    REQUIRE(ack->rejected.size() == 1);
    CHECK(ack->rejected[0].seq == 2);
    CHECK(ack->rejected[0].code == RejectCode::UnknownEntity);
    CHECK(fixture.holder.Get().GetEntityCount() == 2);

    // 何も受けなかったフレームは、Ack を作らない。
    fixture.receiver.ApplyFrame(10);
    CHECK(fixture.receiver.TakeOutgoing().empty());
}

TEST_CASE("a seq gap produces NeedResync and drops the rest of the epoch")
{
    Fixture fixture;
    fixture.Send(CreateCommand(ENTITY_A, 1));
    fixture.Send(CreateCommand(ENTITY_B, 3));
    fixture.Send(CreateCommand(MISSING, 4));
    fixture.receiver.ApplyFrame();

    const auto resync = Take<NeedResync>(fixture.receiver);
    REQUIRE(resync.size() == 1);
    CHECK(resync[0].reason == ResyncReason::SeqGap);
    CHECK(fixture.holder.Get().GetEntityCount() == 1);
    CHECK(fixture.receiver.GetLastAppliedSeq() == 1);
}

TEST_CASE("a command of a future epoch is dropped with NeedResync(EpochStale)")
{
    Fixture fixture;
    fixture.Send(Command("CreateEntity",
                         {{"guid", ENTITY_A}, {"parent", ""}, {"index", 0}, {"components", nlohmann::json::object()}},
                         7, 1));
    fixture.receiver.ApplyFrame();
    const auto resync = Take<NeedResync>(fixture.receiver);
    REQUIRE(resync.size() == 1);
    CHECK(resync[0].reason == ResyncReason::EpochStale);
    CHECK(fixture.holder.Get().GetEntityCount() == 0);
}

// 仕様書 21_通信と同期 ack の rejected（N-21-02）: 古い epoch の命令は適用せず EpochStale で返す。今の epoch
// は止めない。
TEST_CASE("a command of an old epoch is rejected with EpochStale without stopping the current epoch")
{
    Fixture fixture;
    fixture.SendWholeScene(2, fixture.SceneDigest(false), false);
    fixture.receiver.ApplyFrame();
    fixture.receiver.ApplyFrame();
    REQUIRE(fixture.receiver.GetEpoch() == 2);
    static_cast<void>(fixture.receiver.TakeOutgoing());
    const uint32_t count = fixture.holder.Get().GetEntityCount();

    // 古い epoch（1）の命令が、今の epoch（2）の命令の前に着く。
    fixture.Send(Command("CreateEntity",
                         {{"guid", ENTITY_A}, {"parent", ""}, {"index", 0}, {"components", nlohmann::json::object()}},
                         1, 1));
    fixture.receiver.ApplyFrame();
    {
        const auto outgoing = fixture.receiver.TakeOutgoing();
        REQUIRE(outgoing.size() == 1);
        const auto stale_ack = ReadMessage<Ack>(outgoing[0]);
        REQUIRE(stale_ack.has_value());
        CHECK(stale_ack->epoch == 2);
        CHECK(stale_ack->applied == 0);
        REQUIRE(stale_ack->rejected.size() == 1);
        CHECK(stale_ack->rejected[0].seq == 1);
        CHECK(stale_ack->rejected[0].code == RejectCode::EpochStale);
    }
    CHECK(fixture.holder.Get().GetEntityCount() == count);
    CHECK(fixture.receiver.GetLastAppliedSeq() == 0);

    // 今の epoch の続きの命令は、そのまま適用され続ける（全体送り直しを求めない）。
    fixture.Send(Command("CreateEntity",
                         {{"guid", ENTITY_B}, {"parent", ""}, {"index", 0}, {"components", nlohmann::json::object()}},
                         2, 1));
    fixture.Send(Command("CreateEntity",
                         {{"guid", MISSING}, {"parent", ""}, {"index", 0}, {"components", nlohmann::json::object()}}, 2,
                         2));
    fixture.receiver.ApplyFrame();
    const auto outgoing = fixture.receiver.TakeOutgoing();
    REQUIRE(outgoing.size() == 1);
    const auto ack = ReadMessage<Ack>(outgoing[0]);
    REQUIRE(ack.has_value());
    CHECK(ack->epoch == 2);
    CHECK(ack->applied == 2);
    CHECK(ack->rejected.empty());
    CHECK(fixture.holder.Get().GetEntityCount() == count + 2);
}

TEST_CASE("a SyncEnd with a wrong digest keeps the current world and returns SyncFailed")
{
    Fixture fixture;
    REQUIRE(fixture.holder.Get().CreateEntity(*SDEngine::Guid::Parse(ENTITY_A)).has_value());
    fixture.SendWholeScene(2, fixture.SceneDigest(false) + 1, false);
    fixture.receiver.ApplyFrame();
    fixture.receiver.ApplyFrame();

    const auto failed = Take<SyncFailed>(fixture.receiver);
    REQUIRE(failed.size() == 1);
    CHECK(failed[0].code == SyncFailCode::DigestMismatch);
    CHECK(fixture.holder.Get().GetEntityCount() == 1);
    CHECK(fixture.holder.GetReplaceCount() == 0);
}

TEST_CASE("a SyncEnd with a wrong entity count returns CountMismatch")
{
    Fixture fixture;
    fixture.Send(MakeEnvelope(SyncBegin{.epoch = 2}));
    fixture.Send(MakeEnvelope(SyncChunk{.epoch = 2, .index = 0, .yaml = fixture.scene_yaml}));
    fixture.Send(MakeEnvelope(SyncEnd{.epoch = 2, .entity_count = 3, .digest = fixture.SceneDigest(false)}));
    fixture.receiver.ApplyFrame();
    const auto failed = Take<SyncFailed>(fixture.receiver);
    REQUIRE(failed.size() == 1);
    CHECK(failed[0].code == SyncFailCode::CountMismatch);
}

TEST_CASE("a broken YAML returns SyncFailed(BadEntity)")
{
    Fixture fixture;
    fixture.Send(MakeEnvelope(SyncBegin{.epoch = 2}));
    fixture.Send(MakeEnvelope(SyncChunk{.epoch = 2, .index = 0, .yaml = "--- !u!1 &1\nGameObject: [unclosed\n"}));
    fixture.Send(MakeEnvelope(SyncEnd{.epoch = 2, .entity_count = 1, .digest = 0}));
    fixture.receiver.ApplyFrame();
    const auto failed = Take<SyncFailed>(fixture.receiver);
    REQUIRE(failed.size() == 1);
    CHECK(failed[0].code == SyncFailCode::BadEntity);
}

TEST_CASE("a successful SyncEnd replaces the Scene through SceneHolder at the start of the next frame")
{
    Fixture fixture;
    const SDEngine::Scene::Scene* before = &fixture.holder.Get();
    fixture.SendWholeScene(2, fixture.SceneDigest(false), false);
    // 全体送りのあとに届く新しい epoch の命令は、入れ替えのあとの Scene に反映される。
    fixture.Send(Command("DestroyEntity", {{"guid", "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a104"}}, 2, 1));

    fixture.receiver.ApplyFrame();
    CHECK(&fixture.holder.Get() == before);
    CHECK(Take<SyncApplied>(fixture.receiver).empty());

    fixture.receiver.ApplyFrame();
    CHECK(&fixture.holder.Get() != before);
    CHECK(fixture.holder.GetReplaceCount() == 1);
    CHECK(fixture.receiver.GetEpoch() == 2);
    const auto outgoing = fixture.receiver.TakeOutgoing();
    REQUIRE(outgoing.size() == 2);
    CHECK(ReadMessage<SyncApplied>(outgoing[0])->epoch == 2);
    CHECK(ReadMessage<Ack>(outgoing[1])->applied == 1);
    CHECK(fixture.holder.Get().GetEntityCount() == 3);
}

TEST_CASE("DigestCheck at a seq answers match, and a different value answers mismatch")
{
    Fixture fixture;
    fixture.SendWholeScene(2, fixture.SceneDigest(false), false);
    fixture.receiver.ApplyFrame();
    fixture.receiver.ApplyFrame();
    static_cast<void>(fixture.receiver.TakeOutgoing());

    const int64_t digest = fixture.SceneDigest(false);
    fixture.Send(MakeEnvelope(DigestCheck{.epoch = 2, .seq = 0, .entity_count = 4, .digest = digest}));
    fixture.Send(MakeEnvelope(DigestCheck{.epoch = 2, .seq = 0, .entity_count = 4, .digest = digest + 1}));
    fixture.receiver.ApplyFrame();
    const auto results = Take<DigestResult>(fixture.receiver);
    REQUIRE(results.size() == 2);
    CHECK(results[0].match);
    CHECK_FALSE(results[1].match);
    CHECK(results[1].digest == digest);
}

// 受け入れ条件 5 の部品: 同じ Profile を全体送り直しで送っても、読み込みは 1 回
TEST_CASE("sending the same referenced profile again does not load it again")
{
    Fixture fixture;
    fixture.SendWholeScene(2, fixture.SceneDigest(true), true);
    fixture.receiver.ApplyFrame();
    fixture.receiver.ApplyFrame();
    REQUIRE(Take<SyncApplied>(fixture.receiver).size() == 1);

    const auto guid = SDEngine::Asset::AssetGuid::Parse(fixture.expected["profileGuid"].get<std::string>());
    const SDEngine::Asset::AssetKey key{.guid = *guid, .file_id = 0};
    CHECK(fixture.receiver.GetAssetCache().GetLoadCount(key) == 1);
    CHECK(fixture.receiver.FindDocument("VolumeProfile", fixture.expected["profileGuid"].get<std::string>()));

    fixture.SendWholeScene(3, fixture.SceneDigest(true), true);
    fixture.receiver.ApplyFrame();
    fixture.receiver.ApplyFrame();
    CHECK(Take<SyncApplied>(fixture.receiver).size() == 1);
    CHECK(fixture.receiver.GetAssetCache().GetLoadCount(key) == 1);
    CHECK(fixture.receiver.GetAssetCache().GetRefCount(key) == 1);
}

TEST_CASE("the scene digest with the referenced profile is checked at SyncEnd")
{
    Fixture fixture;
    // Profile を送らずに、Profile を含む digest を送ると合わない。
    fixture.SendWholeScene(2, fixture.SceneDigest(true), false);
    fixture.receiver.ApplyFrame();
    const auto failed = Take<SyncFailed>(fixture.receiver);
    REQUIRE(failed.size() == 1);
    CHECK(failed[0].code == SyncFailCode::DigestMismatch);
}

// NFR-10: 反映した命令の seq と、反映したフレームの番号（N0）を測定の側に知らせる。
TEST_CASE("the applied-command observer gets the seq and the frame of each applied command")
{
    struct Seen
    {
        int32_t seq = 0;
        int32_t frame = 0;
        std::string type;
    };

    Fixture fixture;
    std::vector<Seen> seen;
    fixture.receiver.SetCommandAppliedObserver([&seen](int32_t seq, int32_t frame_index, std::string_view type) {
        seen.push_back({seq, frame_index, std::string(type)});
    });
    fixture.Send(Command(
        "CreateEntity",
        {{"guid", ENTITY_A}, {"parent", ""}, {"index", 0}, {"components", {{"Transform", nlohmann::json::object()}}}},
        1, 1));
    fixture.Send(Command("SetFields",
                         {{"guid", ENTITY_A}, {"component", "Transform"}, {"fields", {{"localPosition", {1, 2, 3}}}}},
                         1, 2));
    // 反映できなかった命令は知らせない。
    fixture.Send(Command("SetFields",
                         {{"guid", MISSING}, {"component", "Transform"}, {"fields", nlohmann::json::object()}}, 1, 3));
    fixture.receiver.ApplyFrame(42);

    REQUIRE(seen.size() == 2);
    CHECK(seen[0].seq == 1);
    CHECK(seen[0].type == "CreateEntity");
    CHECK(seen[1].seq == 2);
    CHECK(seen[1].frame == 42);
    CHECK(seen[1].type == "SetFields");
}

// FR-INS-08: Material の編集（DocPatch / DocSet）
TEST_CASE("DocPatch and DocSet reach the document edit handlers and are acked")
{
    Fixture fixture;
    std::vector<std::string> seen;
    fixture.receiver.SetDocumentEditHandlers(
        [&seen](const DocPatch& patch) {
            seen.push_back("patch:" + patch.path + ":" + patch.value.dump());
            return true;
        },
        [&seen](const DocSet& set) {
            seen.push_back("set:" + set.kind + ":" + set.body);
            return true;
        });
    fixture.Send(Command("DocPatch",
                         {{"guid", MISSING}, {"path", "m_SavedProperties.m_Floats._Metallic"}, {"value", 0.5}}, 1, 1));
    fixture.Send(Command("DocSet", {{"guid", MISSING}, {"kind", "Material"}, {"body", "yaml"}}, 1, 2));
    fixture.receiver.ApplyFrame(3);

    REQUIRE(seen.size() == 2);
    CHECK(seen[0] == "patch:m_SavedProperties.m_Floats._Metallic:0.5");
    CHECK(seen[1] == "set:Material:yaml");
    const auto acks = Take<Ack>(fixture.receiver);
    REQUIRE(acks.size() == 1);
    CHECK(acks[0].applied == 2);
    CHECK(acks[0].rejected.empty());
}

TEST_CASE("DocPatch is rejected with BadValue when no handler is set or the handler fails")
{
    Fixture fixture;
    fixture.Send(Command("DocPatch", {{"guid", MISSING}, {"path", "p"}, {"value", 1}}, 1, 1));
    fixture.receiver.SetDocumentEditHandlers([](const DocPatch&) { return false; },
                                             [](const DocSet&) { return false; });
    fixture.Send(Command("DocSet", {{"guid", MISSING}, {"kind", "Material"}, {"body", ""}}, 1, 2));
    fixture.receiver.ApplyFrame(1);

    const auto acks = Take<Ack>(fixture.receiver);
    REQUIRE(acks.size() == 1);
    REQUIRE(acks[0].rejected.size() == 2);
    CHECK(acks[0].rejected[0].seq == 1);
    CHECK(acks[0].rejected[0].code == RejectCode::BadValue);
    CHECK(acks[0].rejected[1].seq == 2);
    CHECK(acks[0].rejected[1].code == RejectCode::BadValue);
}

// FR-INS-08: つなぎ直しの全体送りに入った Material の SyncDoc は、DocSet の反映先へ回り、Scene の取り込みを止めない。
TEST_CASE("a Material SyncDoc in a whole-scene send reaches the DocSet handler")
{
    Fixture fixture;
    std::vector<std::string> seen;
    fixture.receiver.SetDocumentEditHandlers([](const DocPatch&) { return true; },
                                             [&seen](const DocSet& set) {
                                                 seen.push_back(set.guid + ":" + set.kind + ":" + set.body);
                                                 return true;
                                             });
    fixture.Send(MakeEnvelope(SyncBegin{.epoch = 2, .reason = SyncReason::Manual, .entity_count = 4}));
    fixture.Send(MakeEnvelope(SyncDoc{.epoch = 2, .guid = MISSING, .kind = "Material", .yaml = "yaml"}));
    fixture.Send(MakeEnvelope(SyncChunk{.epoch = 2, .index = 0, .yaml = fixture.scene_yaml}));
    fixture.Send(MakeEnvelope(SyncEnd{.epoch = 2, .entity_count = 4, .digest = fixture.SceneDigest(false)}));
    fixture.receiver.ApplyFrame();
    fixture.receiver.ApplyFrame();

    REQUIRE(seen.size() == 1);
    CHECK(seen[0] == std::string(MISSING) + ":Material:yaml");
    CHECK(Take<SyncApplied>(fixture.receiver).size() == 1);
}
