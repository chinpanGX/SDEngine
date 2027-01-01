#pragma once

#include <chrono>
#include <concepts>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "Core/Reflection/FieldJson.h"
#include "Core/Reflection/TypeInfo.h"
#include "Core/Result.h"
#include "Core/Task.h"
#include "Scene/JsonUtility.h"

namespace SDEngine::Scene
{
    enum class SaveErrorCode
    {
        InvalidName, // 使えない名前
        NotFound,    // セーブが無い
        Broken,      // 読めるセーブが無い（壊れている、大きすぎる、種類が違う）
        BadValue,    // 書けない値（NaN、無限大、64 MB を超える）
        Io,          // 開けない、書けない、保存のフォルダが無い
    };

    struct SaveError
    {
        SaveErrorCode code = SaveErrorCode::Io;
        // 日本語の文。
        std::string message;
    };

    template <typename T> struct SaveData
    {
        T value;
        int32_t version = 1;
        // 保存した時刻（UTC）。
        std::chrono::sys_seconds saved_at;
    };

    namespace Detail
    {
        struct SaveHeader
        {
            int32_t version = 1;
            std::chrono::sys_seconds saved_at;
        };

        // data を新しい値に読む。Read では .bak も読むので、2 回呼ばれることがある。
        // Write では、種類を調べるためだけに使う。
        using ReadSaveValue = std::function<Result<void, std::string>(const nlohmann::json& data)>;

        Result<void, SaveError> WriteSave(std::string_view name, const StructInfo& info, const void* value,
                                          int32_t version, const ReadSaveValue& read_value);
        [[nodiscard]] Result<SaveHeader, SaveError> ReadSave(std::string_view name, const ReadSaveValue& read_value);

        // data の種類が T と合うかを調べる。Write と WriteAsync が、read_value に渡す。
        template <typename T>
            requires ReflectedStruct<T> && std::default_initializable<T>
        Result<void, std::string> CheckSaveValue(const nlohmann::json& data)
        {
            T previous{};
            return StructFromJson(ReflectStructInfo(&previous), &previous, data);
        }

        // value と read_value は、書き終わるまで持つ。info は、プロセスが終わるまで残るもの。
        // read_value は、ワーカーから呼ぶ。
        [[nodiscard]] Task<Result<void, SaveError>> WriteSaveAsync(std::string name, const StructInfo& info,
                                                                   std::shared_ptr<const void> value, int32_t version,
                                                                   ReadSaveValue read_value);
    }

    // 名前を付けたセーブ。<保存のフォルダ>/Saves/<名前>.json に置く。メインスレッドだけで使う。
    // 名前に使えるのは、文字、数字、-、_、空白だけ。Windows の予約名（CON など）は使えない。
    // 大文字と小文字だけが違う名前は、同じセーブになる。
    class SaveFile
    {
      public:
        // 書き終わるまで待つ。失敗したとき、前のセーブは残る。ログにもエラーを出す。
        // version は、構造体の形を変えたときにスクリプトが増やす番号。
        // 増やさずに項目の種類を変えると、前のファイルは壊れたものとみなし、.bak に残さない。
        template <typename T>
            requires ReflectedStruct<T> && std::default_initializable<T>
        static Result<void, SaveError> Write(std::string_view name, const T& value, int32_t version = 1)
        {
            return Detail::WriteSave(name, ReflectStructInfo(&value), &value, version, &Detail::CheckSaveValue<T>);
        }

        // ワーカーで書く。value は写しを持つので、呼んだあとに変えてよい。
        // 待たずに捨てても、最後まで書く。失敗は、ログにも出る。
        // co_await の続きは、メインスレッドの Simulation の段階で動く。
        // 書き終わる前の Write、Read、Exists、Delete、List は、先に頼んだ書き込みを全部書き終えてから動く。
        template <typename T>
            requires ReflectedStruct<T> && std::default_initializable<T>
        [[nodiscard]] static Task<Result<void, SaveError>> WriteAsync(std::string name, T value, int32_t version = 1)
        {
            const StructInfo& info = ReflectStructInfo(&value);
            return Detail::WriteSaveAsync(std::move(name), info, std::make_shared<const T>(std::move(value)), version,
                                          &Detail::CheckSaveValue<T>);
        }

        // 壊れていれば、1 つ前のセーブを読み、警告をログに出す。
        // 形の違う版は、前の構造体で読み直す。知らない項目は無視するので、項目の無い構造体でも version を読める。
        template <typename T>
            requires ReflectedStruct<T> && std::default_initializable<T>
        [[nodiscard]] static Result<SaveData<T>, SaveError> Read(std::string_view name)
        {
            SaveData<T> save{};
            const auto read_value = [&save](const nlohmann::json& data) -> Result<void, std::string> {
                // 失敗すると途中まで書き換わるので、.bak を読むときに混ざらないよう、毎回新しい値に読む。
                T value{};
                auto result = Detail::StructFromJson(ReflectStructInfo(&value), &value, data);
                if (result)
                {
                    save.value = std::move(value);
                }
                return result;
            };
            auto header = Detail::ReadSave(name, read_value);
            if (!header)
            {
                return std::unexpected(std::move(header.error()));
            }
            save.version = header->version;
            save.saved_at = header->saved_at;
            return save;
        }

        // .bak だけが残っているときも真。中身は調べない。使えない名前では偽。
        [[nodiscard]] static bool Exists(std::string_view name);
        // .bak も消す。無い名前では NotFound。
        static Result<void, SaveError> Delete(std::string_view name);
        // 名前の順。.bak だけが残っているものも入れる。
        [[nodiscard]] static std::vector<std::string> List();
    };

    // WriteAsync で頼まれた書き込みを、全部書き終えるまで待つ。メインスレッドで呼ぶ。エンジンが使う。
    void FlushSaveFiles();
}
