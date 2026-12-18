using System.Text.Json;

namespace SDEngine.Editor.Core.Scripts;

/// <summary>compile_commands.json の 1 項目。<paramref name="Arguments"/> の先頭はコンパイラのパス。</summary>
public sealed record CompileCommand(string Directory, string File, IReadOnlyList<string> Arguments);

/// <summary>clangd が補完に使う compile_commands.json を書く。</summary>
public static class CompileCommandsWriter
{
    public const string FileName = "compile_commands.json";

    private static readonly JsonSerializerOptions s_json = new()
    {
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
        WriteIndented = true,
    };

    public static void Write(string projectDir, IEnumerable<CompileCommand> commands)
    {
        File.WriteAllText(Path.Combine(projectDir, FileName), JsonSerializer.Serialize(commands.ToList(), s_json));
    }
}
