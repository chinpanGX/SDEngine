#include "pch.h"
#include "Asset/InputManagerFile.h"

#include <charconv>
#include <format>
#include <fstream>
#include <optional>
#include <sstream>

#include <ryml_std.hpp>

namespace SDEngine::Asset
{
    namespace
    {
        constexpr std::string_view TOP_KEY = "InputManager";

        c4::csubstr ToSubstr(std::string_view text)
        {
            return c4::csubstr(text.data(), text.size());
        }

        std::unexpected<InputManagerError> Fail(std::string message)
        {
            return std::unexpected(InputManagerError{.message = std::move(message)});
        }

        // 空の値（Unity は "negativeButton: " と書く）と、無い項目は空の文字列。
        std::string_view GetText(c4::yml::ConstNodeRef map, std::string_view key)
        {
            if (!map.has_child(ToSubstr(key)))
            {
                return {};
            }
            const c4::yml::ConstNodeRef child = map[ToSubstr(key)];
            if (!child.has_val() || child.val_is_null())
            {
                return {};
            }
            return std::string_view(child.val().data(), child.val().size());
        }

        template <typename T> std::optional<T> ReadNumber(c4::yml::ConstNodeRef map, std::string_view key)
        {
            const std::string_view text = GetText(map, key);
            T value{};
            if (text.empty())
            {
                return value;
            }
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (error != std::errc{} || end != text.data() + text.size())
            {
                return std::nullopt;
            }
            return value;
        }

        Result<InputAxis, InputManagerError> ReadAxis(c4::yml::ConstNodeRef item)
        {
            if (!item.is_map())
            {
                return Fail("m_Axes の要素が辞書でない");
            }
            const auto gravity = ReadNumber<float>(item, "gravity");
            const auto dead = ReadNumber<float>(item, "dead");
            const auto sensitivity = ReadNumber<float>(item, "sensitivity");
            const auto snap = ReadNumber<int32_t>(item, "snap");
            const auto invert = ReadNumber<int32_t>(item, "invert");
            const auto type = ReadNumber<int32_t>(item, "type");
            const auto axis = ReadNumber<int32_t>(item, "axis");
            const auto joy_num = ReadNumber<int32_t>(item, "joyNum");
            if (!gravity || !dead || !sensitivity || !snap || !invert || !type || !axis || !joy_num)
            {
                return Fail("軸の数の項目が読めない");
            }
            if (*type < static_cast<int32_t>(InputAxisType::KeyOrMouseButton) ||
                *type > static_cast<int32_t>(InputAxisType::JoystickAxis))
            {
                return Fail(std::format("軸の種類が範囲の外: {}", *type));
            }
            return InputAxis{.name = std::string(GetText(item, "m_Name")),
                             .negative_button = std::string(GetText(item, "negativeButton")),
                             .positive_button = std::string(GetText(item, "positiveButton")),
                             .alt_negative_button = std::string(GetText(item, "altNegativeButton")),
                             .alt_positive_button = std::string(GetText(item, "altPositiveButton")),
                             .gravity = *gravity,
                             .dead = *dead,
                             .sensitivity = *sensitivity,
                             .snap = *snap != 0,
                             .invert = *invert != 0,
                             .type = static_cast<InputAxisType>(*type),
                             .axis = *axis,
                             .joy_num = *joy_num};
        }

        // %YAML、%TAG の行と、--- !u!13 &1 の区切りを除いた、最初のドキュメントの本文。
        std::string ExtractBody(std::string_view text)
        {
            std::string body;
            bool found_document = false;
            while (!text.empty())
            {
                const auto end = text.find('\n');
                std::string_view line = text.substr(0, end);
                text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
                if (line.starts_with("---"))
                {
                    if (found_document)
                    {
                        break;
                    }
                    found_document = true;
                    continue;
                }
                if (found_document)
                {
                    body += line;
                    body += '\n';
                }
            }
            return body;
        }

        InputAxis Button(std::string name, std::string negative, std::string positive, std::string alt_negative,
                         std::string alt_positive, float gravity = 1000.0f, float sensitivity = 1000.0f,
                         bool snap = false)
        {
            return InputAxis{.name = std::move(name),
                             .negative_button = std::move(negative),
                             .positive_button = std::move(positive),
                             .alt_negative_button = std::move(alt_negative),
                             .alt_positive_button = std::move(alt_positive),
                             .gravity = gravity,
                             .dead = 0.001f,
                             .sensitivity = sensitivity,
                             .snap = snap};
        }

        InputAxis Motion(std::string name, InputAxisType type, int32_t axis, float dead, float sensitivity)
        {
            return InputAxis{
                .name = std::move(name), .dead = dead, .sensitivity = sensitivity, .type = type, .axis = axis};
        }
    }

    const std::vector<InputAxis>& DefaultInputAxes()
    {
        static const std::vector<InputAxis> axes = {
            Button("Horizontal", "left", "right", "a", "d", 3.0f, 3.0f, true),
            Button("Vertical", "down", "up", "s", "w", 3.0f, 3.0f, true),
            Button("Fire1", "", "left ctrl", "", "mouse 0"),
            Button("Fire2", "", "left alt", "", "mouse 1"),
            Button("Fire3", "", "left shift", "", "mouse 2"),
            Button("Jump", "", "space", "", ""),
            Motion("Mouse X", InputAxisType::MouseMovement, 0, 0.0f, 0.1f),
            Motion("Mouse Y", InputAxisType::MouseMovement, 1, 0.0f, 0.1f),
            Motion("Mouse ScrollWheel", InputAxisType::MouseMovement, 2, 0.0f, 0.1f),
            Motion("Horizontal", InputAxisType::JoystickAxis, 2, 0.19f, 1.0f),
            Motion("Vertical", InputAxisType::JoystickAxis, 3, 0.19f, 1.0f),
            Button("Fire1", "", "joystick button 12", "", ""),
            Button("Fire2", "", "joystick button 13", "", ""),
            Button("Fire3", "", "joystick button 14", "", ""),
            Button("Jump", "", "joystick button 15", "", ""),
            Button("Submit", "", "return", "", "joystick button 12"),
            Button("Submit", "", "enter", "", "space"),
            Button("Cancel", "", "escape", "", "joystick button 13"),
        };
        return axes;
    }

    Result<std::vector<InputAxis>, InputManagerError> LoadInputManager(std::string_view yaml)
    {
        std::string body = ExtractBody(yaml);
        // rapidyaml のエラーは例外で来る。この関数の中で捕まえて Result に変える。
        try
        {
            const c4::yml::Tree tree = c4::yml::parse_in_place(c4::substr(body.data(), body.size()));
            const c4::yml::ConstNodeRef root = tree.rootref();
            if (!root.is_map() || !root.has_child(ToSubstr(TOP_KEY)) || !root[ToSubstr(TOP_KEY)].is_map())
            {
                return Fail("最上位の鍵が InputManager でない");
            }
            const c4::yml::ConstNodeRef object = root[ToSubstr(TOP_KEY)];
            std::vector<InputAxis> axes;
            if (object.has_child("m_Axes") && object["m_Axes"].is_seq())
            {
                for (const c4::yml::ConstNodeRef item : object["m_Axes"].children())
                {
                    auto axis = ReadAxis(item);
                    if (!axis)
                    {
                        return std::unexpected(axis.error());
                    }
                    axes.push_back(std::move(*axis));
                }
            }
            return axes;
        }
        catch (const c4::yml::ExceptionBasic&)
        {
            return Fail("入力の設定が YAML として読めない");
        }
    }

    Result<std::vector<InputAxis>, InputManagerError> LoadInputManagerFile(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            return Fail("ファイルを開けない");
        }
        std::ostringstream buffer;
        buffer << file.rdbuf();
        return LoadInputManager(buffer.str());
    }
}
