using System.Text.Json;

namespace SDEngine.Editor.Core.Scripts;

/// <summary>
/// 前のビルドの出力と比べて、コンパイルし直すかを決める。
/// .cpp が include したファイルは、cl.exe の /sourceDependencies が書く JSON から読む。
/// </summary>
public static class IncrementalState
{
    /// <summary>obj が、.cpp とそれが include したすべてのファイルより新しければ true。</summary>
    public static bool IsObjectUpToDate(string source, string obj, string dependencies)
    {
        if (!File.Exists(obj) || !File.Exists(dependencies))
        {
            return false;
        }

        var objTime = File.GetLastWriteTimeUtc(obj);
        if (File.GetLastWriteTimeUtc(source) > objTime)
        {
            return false;
        }

        foreach (var include in ReadIncludes(dependencies))
        {
            // 消えたヘッダは、コンパイルし直してエラーとして見せる。
            if (!File.Exists(include) || File.GetLastWriteTimeUtc(include) > objTime)
            {
                return false;
            }
        }

        return true;
    }

    /// <summary>出力があり、入力のどれよりも新しく、前と同じ引数で作ったものなら true。</summary>
    public static bool IsOutputUpToDate(string output, IEnumerable<string> inputs, string stamp, string arguments)
    {
        if (!File.Exists(output) || !File.Exists(stamp) || File.ReadAllText(stamp) != arguments)
        {
            return false;
        }

        var outputTime = File.GetLastWriteTimeUtc(output);
        return inputs.All(i => File.Exists(i) && File.GetLastWriteTimeUtc(i) <= outputTime);
    }

    /// <summary>前のビルドの引数と違えば、それまでの出力を使わない。</summary>
    public static bool ArgumentsChanged(string stamp, string arguments)
        => !File.Exists(stamp) || File.ReadAllText(stamp) != arguments;

    private static IEnumerable<string> ReadIncludes(string dependencies)
    {
        try
        {
            using var doc = JsonDocument.Parse(File.ReadAllText(dependencies));
            if (doc.RootElement.TryGetProperty("Data", out var data)
                && data.TryGetProperty("Includes", out var includes))
            {
                return includes.EnumerateArray().Select(e => e.GetString() ?? "").ToList();
            }
        }
        catch (JsonException)
        {
        }

        // 読めない依存の情報は、無いものとして扱う（コンパイルし直す）。
        return [""];
    }
}
