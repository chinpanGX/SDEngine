#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/Protocol/Messages.h"
#include "EditorLink/Sync/SyncReceiver.h"
#include "Scene/SceneHolder.h"
#include "Scene/SceneManagerTestScene.h"

namespace SDEngine::Tests
{
    // エディタの再生と同じ組み合わせ。全体送りで作った Scene を、SystemRunner と SceneManager で回す。
    class SwitchSyncFixture
    {
      public:
        static constexpr size_t SIMULATION = static_cast<size_t>(FrameTiming::Simulation);

        SwitchSyncFixture()
        {
            this->base.sources.build_scenes = &this->base.build_scenes;
            this->receiver.SetSceneManager(&this->base.manager);
        }

        // 一覧を作り終えてから呼ぶ。A を最初のシーンにして、yaml を全体送りで渡し、入れ替えまで進める。
        void StartWith(const std::string& yaml)
        {
            this->base.manager.SetSources(this->base.sources);
            this->base.manager.SetStartScene(SceneSwitchFixture::PathOf("A"), Scene::StartSceneContents::Captured);
            this->SendWholeScene(yaml);
            this->Frame();
            this->Frame();
        }

        void SendWholeScene(const std::string& yaml)
        {
            // digest は、同じ YAML から作った別の Scene で計算する。
            Scene::SceneHolder other_holder{std::make_unique<Scene::Scene>()};
            EditorLink::SyncReceiver other(other_holder);
            REQUIRE(Scene::LoadSceneYaml(other_holder.Get(), yaml, {}, {}).has_value());
            uint32_t count = 0;
            const int64_t digest = other.ComputeDigest(count);

            ++this->epoch;
            this->seq = 0;
            const int32_t entity_count = static_cast<int32_t>(count);
            this->Send(EditorLink::MakeEnvelope(EditorLink::SyncBegin{
                .epoch = this->epoch, .reason = EditorLink::SyncReason::Manual, .entity_count = entity_count}));
            this->Send(EditorLink::MakeEnvelope(EditorLink::SyncChunk{.epoch = this->epoch, .index = 0, .yaml = yaml}));
            this->Send(EditorLink::MakeEnvelope(
                EditorLink::SyncEnd{.epoch = this->epoch, .entity_count = entity_count, .digest = digest}));
        }

        void Send(const EditorLink::Envelope& envelope)
        {
            REQUIRE(this->receiver.Receive(envelope));
        }

        // 今の epoch の、次の seq で送る。
        void Command(std::string_view type, nlohmann::json body)
        {
            EditorLink::Envelope envelope;
            envelope.kind = EditorLink::MessageKind::Command;
            envelope.type = std::string(type);
            envelope.body = std::move(body);
            envelope.epoch = this->epoch;
            envelope.seq = ++this->seq;
            this->Send(envelope);
        }

        void SetX(uint32_t id, double x)
        {
            this->Command(
                "SetFields",
                {{"guid", TestGuid(id).ToString()}, {"component", "Transform"}, {"fields", {{"localPosition[0]", x}}}});
        }

        // ランタイムの 1 フレームと同じ順。命令を反映してから、システムを回す。
        void Frame()
        {
            this->receiver.ApplyFrame(this->frame_index++);
            for (const EditorLink::Envelope& envelope : this->receiver.TakeOutgoing())
            {
                if (envelope.type == EditorLink::Ack::TYPE_NAME)
                {
                    this->acks.push_back(*EditorLink::ReadMessage<EditorLink::Ack>(envelope));
                }
                else if (envelope.type == EditorLink::NeedResync::TYPE_NAME)
                {
                    ++this->resync_count;
                }
            }
            this->base.scheduler.BeginFrame();
            this->base.runner->Run(this->holder.Get(), this->base.controller.BeginFrame(), this->base.delta_seconds,
                                   nullptr);
            this->holder.Get().FlushEntityCommands(this->base.sources.prefabs, this->base.sources.scripts);
        }

        // スクリプトが name のシーンへ切り替える。切り替わったフレームまで進める。
        void SwitchTo(std::string name)
        {
            this->base.on_stage[SIMULATION] = [name = std::move(name),
                                               is_done = false](Scene::SystemContext& context) mutable {
                if (!is_done)
                {
                    is_done = true;
                    context.scene_manager->LoadScene(name);
                }
            };
            this->Frame();
            this->Frame();
        }

        [[nodiscard]] Scene::Scene& GetScene()
        {
            return this->holder.Get();
        }

        [[nodiscard]] bool Has(uint32_t id)
        {
            return this->holder.Get().FindEntity(TestGuid(id)).has_value();
        }

        [[nodiscard]] Vector3 PositionOf(uint32_t id)
        {
            return this->holder.Get().FindEntity(TestGuid(id))->Read<Scene::Transform>().local_position;
        }

        SceneSwitchFixture base;
        Scene::SceneHolder holder{std::make_unique<Scene::Scene>()};
        EditorLink::SyncReceiver receiver{holder};
        std::vector<EditorLink::Ack> acks;
        uint32_t resync_count = 0;
        int32_t epoch = 1;
        int32_t seq = 0;
        int32_t frame_index = 0;
    };
}
