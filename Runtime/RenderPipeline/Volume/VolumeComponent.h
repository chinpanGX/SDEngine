#pragma once

#include <concepts>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <typeindex>
#include <vector>

#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    class VolumeComponent;

    // 登録した VolumeComponent の派生クラス 1 つ分の情報。VolumeComponentRegistry が持ち、
    // 返した参照は、登録が終わったあと（実行中）は変わらない。
    struct VolumeComponentInfo
    {
        std::string type_name;
        // Add Override のカテゴリ。
        std::string category;
        std::type_index type = typeid(void);
        std::function<std::unique_ptr<VolumeComponent>()> create;
        // フィールドの並びと同じ順で、コンポーネントの中のパラメータを返す。
        std::vector<std::function<VolumeParameterBase*(VolumeComponent&)>> parameter_accessors;
        // フィールドの並びと同じ順で、パラメータの値を表示用の文字にして out に書き、書いた長さを返す。
        // ヒープを確保しない（入りきらない分は切る）。
        std::vector<std::function<size_t(const VolumeComponent&, std::span<char>)>> parameter_formatters;
    };

    // オーバーライドの基底（Unity の VolumeComponent）。派生クラスがパラメータをメンバに持つ。
    // 型情報とパラメータの一覧は SDENGINE_VOLUME_COMPONENT が登録する。
    class VolumeComponent
    {
      public:
        VolumeComponent() = default;
        VolumeComponent(const VolumeComponent&) = default;
        VolumeComponent& operator=(const VolumeComponent&) = default;
        virtual ~VolumeComponent() = default;

        // Profile のファイルの m_Active。型情報のフィールドにはしない。
        bool active = true;

        // 効果があるか。効果が 0 の派生クラスは false を返す。
        [[nodiscard]] virtual bool IsActive() const
        {
            return this->active;
        }

        // VolumeComponentRegistry で作ったものだけが持つ。
        [[nodiscard]] const VolumeComponentInfo& GetInfo() const;

        // どれかのパラメータの override_state が true か。スタックでは、どれかの Profile が上書きしたとき。
        [[nodiscard]] bool HasAnyOverride() const;

        [[nodiscard]] uint32_t GetParameterCount() const;
        [[nodiscard]] VolumeParameterBase& GetParameter(uint32_t index);
        [[nodiscard]] const VolumeParameterBase& GetParameter(uint32_t index) const;

      private:
        friend class VolumeComponentRegistry;

        const VolumeComponentInfo* info = nullptr;
    };

    // 登録は静的初期化のあいだ（単一スレッド）だけに行い、実行中は読むだけにする。
    class VolumeComponentRegistry
    {
      public:
        [[nodiscard]] static VolumeComponentRegistry& Get();

        // 型名か型が重なるのはバグとして止める。
        void Register(VolumeComponentInfo info);

        // 型名の順。
        [[nodiscard]] std::span<const std::unique_ptr<VolumeComponentInfo>> GetAll() const;

        [[nodiscard]] std::optional<std::reference_wrapper<const VolumeComponentInfo>> Find(
            std::string_view type_name) const;
        [[nodiscard]] std::optional<std::reference_wrapper<const VolumeComponentInfo>> Find(std::type_index type) const;

        // 登録されていない型はバグとして止める。
        [[nodiscard]] const VolumeComponentInfo& FindRequired(std::type_index type) const;

        // パラメータは、派生クラスの既定の値。
        [[nodiscard]] std::unique_ptr<VolumeComponent> Create(const VolumeComponentInfo& info) const;

      private:
        VolumeComponentRegistry() = default;

        std::vector<std::unique_ptr<VolumeComponentInfo>> infos;
    };
}
