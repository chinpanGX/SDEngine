using System.Text.Json;
using System.Text.Json.Nodes;

namespace SDEngine.Editor.Mcp;

/// <summary>命令の引数とオプションから、ツールの inputSchema（JSON Schema の object）を作る。</summary>
public static class ToolSchema
{
    /// <summary>
    /// 引数は文字列（可変長は文字列の配列）、値を取るオプションは文字列、値を取らないオプションは真偽。
    /// <paramref name="outOption"/> は省略できる文字列として足す。<c>project</c> は起動のときに決まるので足さない。
    /// </summary>
    public static JsonElement Create(CliCommand command, CliCommandOption outOption)
    {
        var properties = new JsonObject();
        var required = new JsonArray();
        foreach (var argument in command.Arguments)
        {
            JsonObject property = argument.Variadic
                ? new() { ["type"] = "array", ["items"] = new JsonObject { ["type"] = "string" } }
                : new() { ["type"] = "string" };
            // 名前を替えた引数は、選べる値が名前から消えるので、CLI での書き方を説明に残す。
            if (argument.CliName is not null)
            {
                property["description"] = argument.CliName;
            }

            Add(properties, command, argument.Name, property);
            if (argument.Required)
            {
                required.Add(argument.Name);
            }
        }

        foreach (var option in command.Options.Append(outOption))
        {
            Add(properties, command, option.Name, new JsonObject
            {
                ["type"] = option.Value is null ? "boolean" : "string",
                ["description"] = option.Summary,
            });
        }

        var schema = new JsonObject { ["type"] = "object", ["properties"] = properties };
        if (required.Count > 0)
        {
            schema["required"] = required;
        }

        return JsonSerializer.SerializeToElement(schema);
    }

    // 引数とオプションが同じ名前だと tools/call で区別できないので、起動のときに止める。
    private static void Add(JsonObject properties, CliCommand command, string name, JsonObject property)
    {
        if (properties.ContainsKey(name))
        {
            throw new InvalidOperationException($"{ToolNaming.ToolName(command)}: 引数とオプションの名前が重なっています: {name}");
        }

        properties[name] = property;
    }
}
