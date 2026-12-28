#pragma once

#include <concepts>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Core/AutoRegistry.h"
#include "Core/EngineApi.h"
#include "Core/FrameTiming.h"
#include "Core/Reflection/Reflect.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    // 停止中（編集中）に動くかどうか。
    // FixedUpdate の段階は、再生していないときは刻まないので、Always でも動かない。
    enum class SystemRunMode : uint8_t
    {
        Always,
        PlayingOnly,
    };

    // 登録の付加情報。SDENGINE_SYSTEM の末尾に指定子で書く（.after = {"TransformSystem"}）。
    struct SystemOptions
    {
        std::vector<std::string> before;
        std::vector<std::string> after;
        SystemRunMode run_mode = SystemRunMode::PlayingOnly;
        // 同じ段階の、ほかのシステムより先に動く。このシステムが .after に書いたものだけは、さらに先に動く。
        bool runs_first = false;
        // 同じ段階の、ほかのシステムのあとに動く。このシステムを .after に書いたものだけは、さらにあとに動く。
        bool runs_last = false;
    };

    struct SystemDesc
    {
        std::string name;
        FrameTiming timing = FrameTiming::Simulation;
        std::vector<std::string> before;
        std::vector<std::string> after;
        SystemRunMode run_mode = SystemRunMode::PlayingOnly;
        bool runs_first = false;
        bool runs_last = false;
        std::function<std::unique_ptr<ISystem>()> factory;
    };

    // exe が自分の一覧を持たないよう、エンジンの DLL の一覧を使う。
    SDENGINE_IMPORT_TEMPLATE(AutoRegistry<SystemDesc>);

    // 自己登録されたシステムの表。中身は
    // AutoRegistry<SystemDesc>。登録は静的初期化のあいだ（単一スレッド）だけに行う。
    // 並びは名前の順（登録の順は翻訳単位の順で決まるので使わない）で、実行順ではない。順番は BuildSchedule が決める。
    class SystemRegistry
    {
      public:
        // 表はプロセスに 1 つ。実体は、エンジンの DLL の中にある。
        [[nodiscard]] SDENGINE_API static SystemRegistry& Get();

        // 同じ名前を 2 回登録するのはバグ。AutoRegistry が、最初に一覧を読むとき（BuildSchedule など）に止める。
        void Register(SystemDesc desc);

        [[nodiscard]] std::span<const SystemDesc> GetSystems() const;

        [[nodiscard]] std::optional<std::reference_wrapper<const SystemDesc>> Find(std::string_view name) const;

      private:
        SystemRegistry() = default;
    };

    template <typename T>
        requires std::derived_from<T, ISystem> && std::default_initializable<T>
    class SystemRegistration
    {
      public:
        SystemRegistration(std::string_view name, FrameTiming timing, SystemOptions options)
        {
            SystemDesc desc;
            desc.name = std::string(name);
            desc.timing = timing;
            desc.before = std::move(options.before);
            desc.after = std::move(options.after);
            desc.run_mode = options.run_mode;
            desc.runs_first = options.runs_first;
            desc.runs_last = options.runs_last;
            desc.factory = []() -> std::unique_ptr<ISystem> { return std::make_unique<T>(); };
            SystemRegistry::Get().Register(std::move(desc));
        }
    };
}

// システムを自己登録する。.cpp のファイルの先頭の階層に、型ごとに 1 回だけ書く。
// 末尾に .before、.after（システム名の並び）、.run_mode、.runs_first、.runs_last を指定子で書ける。
// 既定の run_mode は PlayingOnly。
// Scene.lib の自己登録は、リンクで消えないよう /WHOLEARCHIVE:Scene.lib で残す。
#define SDENGINE_SYSTEM(Type, timing, ...)                                                                             \
    namespace                                                                                                          \
    {                                                                                                                  \
        [[maybe_unused]] const ::SDEngine::Scene::SystemRegistration<Type> SDENGINE_DETAIL_CONCAT(                     \
            sd_system_registration_, __COUNTER__)(#Type, timing, ::SDEngine::Scene::SystemOptions{__VA_ARGS__});       \
    }
