#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// 公開ヘッダは json_fwd だけを読む。json は値で持たず、間接的に持つ。
#include <nlohmann/json_fwd.hpp>

#include "Core/Reflection/ClassId.h"
#include "Core/Result.h"

namespace SDEngine
{
    // ack の rejected のコードと同じ名前。
    enum class FieldError
    {
        UnknownField,
        BadValue,
    };

    // 型情報の ftype の値。LayerMask、Curve は、C++ の型を足すときに使う。
    // Int64、List、Struct、Json は、メッセージの本文で最初に使う。Json はメッセージだけで、
    // コンポーネントのフィールドには使えない。Double も、構造体とメッセージだけで使える。
    // 新しい値は終わりに足す。今の番号を変えないため。
    enum class FieldType
    {
        Bool,
        Int,
        Float,
        Vec2,
        Vec3,
        Vec4,
        Quat,
        Color,
        String,
        Enum,
        LayerMask,
        Ref,
        Curve,
        List,
        Struct,
        Int64,
        Json,
        Gradient,
        Double,
    };

    struct FieldRange
    {
        float min = 0.0f;
        float max = 0.0f;
        [[nodiscard]] bool operator==(const FieldRange&) const = default;
    };

    struct FieldMeta
    {
        std::optional<float> min;
        std::optional<float> max;
        std::optional<FieldRange> range;
        std::string tooltip;
        std::string header;
        bool hide_in_inspector = false;
        bool hdr = false;
        bool show_alpha = false;
        // 文字列の欄を、改行を入れられる複数行にする。
        bool multiline = false;
        std::string unit;
        std::optional<float> step;
        // enum の Inspector の表示名（SDENGINE_ENUM の並びと同じ順）。空なら enum の名前のまま出す。
        std::vector<std::string> enum_labels;
        // Inspector のラベル。空ならエディタがフィールド名から作る（Nicify）。規則で作れない名前だけに与える。
        std::string display_name;
        // 既定の値のときは、シーンのファイルに書かない。あとから足した項目で、今あるシーンの保存を変えないため。
        // エディタとの通信では、値をいつも送る。
        bool omit_default = false;
    };

    // 条件付き表示（visibleIf、enabledIf）。1 つのフィールドと値の比較と、その and / or だけ。
    // 評価はエディタだけで、ランタイムは見ない。
    struct FieldCondition
    {
        enum class Operator
        {
            Equal,
            NotEqual,
            In,
            And,
            Or,
        };

        Operator op = Operator::Equal;
        // Equal、NotEqual、In のときの比べる相手のフィールド名（型情報の名前）。
        std::string field;
        // Equal、NotEqual は 1 つの値、In は値の配列。json を値で持たないよう、共有して持つ（GetValue() で読む）。
        std::shared_ptr<const nlohmann::json> stored_value;
        // And、Or のときの条件の並び。
        std::vector<FieldCondition> children;

        // Equal、NotEqual、In の比べる値（In は配列）。And、Or のときは null。
        [[nodiscard]] const nlohmann::json& GetValue() const;

        [[nodiscard]] static FieldCondition Equals(std::string field, nlohmann::json value);
        [[nodiscard]] static FieldCondition NotEquals(std::string field, nlohmann::json value);
        [[nodiscard]] static FieldCondition In(std::string field, std::vector<nlohmann::json> values);
        [[nodiscard]] static FieldCondition And(std::vector<FieldCondition> children);
        [[nodiscard]] static FieldCondition Or(std::vector<FieldCondition> children);
    };

    enum class RefKind
    {
        Asset,
        Entity,
    };

    // 参照の種類。Inspector のピッカーの絞り込みとドラッグ＆ドロップの受け入れに使う。
    struct RefInfo
    {
        RefKind kind = RefKind::Asset;
        // kind が Asset のときのアセットの種類（Texture、Mesh など）。
        std::string asset_type;
        // kind が Entity のときの、持っていてほしいコンポーネントの型名（任意）。
        std::vector<std::string> required_components;
    };

    struct FieldInfo
    {
        // 型情報の名前（camelCase）。
        std::string name;
        FieldType type = FieldType::Float;
        // type が Enum のときの EnumInfo の名前。
        std::string enum_name;
        // type が Struct のときの StructInfo の名前（TypeRegistry から引く）。
        std::string struct_name;
        // type が List のときの、要素の型（name は空。meta などは使わない）。FieldInfo の中で FieldInfo
        // を値で持てないので共有する。
        std::shared_ptr<const FieldInfo> element;
        // type が Ref のときだけ。
        std::optional<RefInfo> ref;
        // C++ のフィールドの初期値（T{} の値）を JSON で返す。json を値で持たないよう、関数にしてある。
        std::function<nlohmann::json()> default_value;
        FieldMeta meta;
        std::optional<FieldCondition> visible_if;
        std::optional<FieldCondition> enabled_if;

        // コンポーネントの実体（void*）のこのフィールドを JSON にする、JSON から書き込む。
        // 書き込みは、失敗したときに実体を変えない。
        std::function<nlohmann::json(const void* component)> read;
        std::function<Result<void, FieldError>(void* component, const nlohmann::json& value)> write;

        // Unity の JsonUtility と同じ形の JSON で読み書きする。構造体とメッセージのフィールドだけが持つ。
        // 失敗の値は、合わない項目の名前（入れ子は "player.speed" の形）。このフィールドそのものが合わなければ空。
        // 書き込みは、失敗したときに、実体が途中まで書き換わっていることがある。
        std::function<Result<nlohmann::ordered_json, std::string>(const void* owner)> read_unity;
        std::function<Result<void, std::string>(void* owner, const nlohmann::json& value)> write_unity;
    };

    struct EnumValueInfo
    {
        std::string name;
        int32_t value = 0;
    };

    struct EnumInfo
    {
        std::string name;
        std::vector<EnumValueInfo> values;
    };

    // SDENGINE_STRUCT で登録した構造体（メッセージの本文の入れ子。FieldType::Struct の中身）。
    struct StructInfo
    {
        std::string name;
        std::vector<FieldInfo> fields;

        [[nodiscard]] std::optional<std::reference_wrapper<const FieldInfo>> FindField(
            std::string_view field_name) const;

        // 全フィールドの値を、名前から値への JSON のオブジェクトにする。
        [[nodiscard]] nlohmann::json ToJson(const void* value) const;

        // value に書いてあるフィールドだけを書き込む。書いていないフィールドは変えない。未知の名前は無視する
        // （メッセージの受け手の決まり）。
        // 失敗したときは、それまでのフィールドは書き込み済みのまま。
        [[nodiscard]] Result<void, FieldError> FromJson(void* value, const nlohmann::json& json) const;
    };

    struct ComponentTypeInfo
    {
        std::string type_name;
        std::string category;
        // true のコンポーネントは、保存と digest の対象外。
        bool runtime_only = false;
        // true のコンポーネントは、スクリプトの DLL が登録した。登録の形は組み込みと同じで、違いはこの印だけ。
        bool is_script = false;
        std::vector<std::string> former_names;
        // YAML のクラス ID。
        int32_t class_id = static_cast<int32_t>(ClassId::Script);
        // 現行の版（1 から始まる整数）。
        int32_t serialized_version = 1;
        std::vector<FieldInfo> fields;
        // T{} を ToJson した値。型情報の既定値が、C++ のフィールドの初期値と一致することを確かめるテストが使う。
        std::function<nlohmann::json()> default_to_json;

        [[nodiscard]] std::optional<std::reference_wrapper<const FieldInfo>> FindField(std::string_view name) const;

        // 全フィールドの値を、名前から値への JSON のオブジェクトにする。
        [[nodiscard]] nlohmann::json ToJson(const void* component) const;

        // value に書いてあるフィールドだけを書き込む。書いていないフィールドは変えない。
        // 失敗したときは、それまでのフィールドは書き込み済みのまま。取り消したい呼び出し側は、コピーに対して呼ぶ。
        [[nodiscard]] Result<void, FieldError> FromJson(void* component, const nlohmann::json& value) const;
    };
}
