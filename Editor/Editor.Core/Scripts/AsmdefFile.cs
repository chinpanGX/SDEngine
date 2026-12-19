using System.Text.Json;

namespace SDEngine.Editor.Core.Scripts;

/// <summary>
/// <c>&lt;DLL の名前&gt;.asmdef</c> の中身。DLL の名前はファイルの名前から取る。
/// JSON の中身は <c>references</c>（参照する DLL の名前の配列）と <c>testAssembly</c>（テスト用のアセンブリか）を読み、
/// ほかのキーは無視する。
/// </summary>
public sealed record AsmdefFile(
    string Name, string FilePath, IReadOnlyList<string> References, bool IsTestAssembly = false)
{
    public const string Extension = ".asmdef";

    /// <summary>asmdef を読む。JSON の形が違うときは <see cref="InvalidDataException"/> を投げる。</summary>
    public static AsmdefFile Read(string filePath)
    {
        var name = Path.GetFileNameWithoutExtension(filePath);
        var text = File.ReadAllText(filePath);
        if (string.IsNullOrWhiteSpace(text))
        {
            // 空のファイルは、参照の無い asmdef として扱う。作ったばかりの asmdef をエラーにしないため。
            return new AsmdefFile(name, filePath, []);
        }

        try
        {
            using var doc = JsonDocument.Parse(text);
            if (doc.RootElement.ValueKind != JsonValueKind.Object)
            {
                throw new InvalidDataException("asmdef の中身が JSON のオブジェクトではありません。");
            }

            // references が無い asmdef は下で戻るので、先に読む。
            var isTestAssembly = false;
            if (doc.RootElement.TryGetProperty("testAssembly", out var test) && test.ValueKind != JsonValueKind.Null)
            {
                if (test.ValueKind is not (JsonValueKind.True or JsonValueKind.False))
                {
                    throw new InvalidDataException("testAssembly が真偽ではありません。");
                }

                isTestAssembly = test.GetBoolean();
            }

            if (!doc.RootElement.TryGetProperty("references", out var refs) || refs.ValueKind == JsonValueKind.Null)
            {
                return new AsmdefFile(name, filePath, [], isTestAssembly);
            }

            if (refs.ValueKind != JsonValueKind.Array)
            {
                throw new InvalidDataException("references が配列ではありません。");
            }

            var list = new List<string>();
            foreach (var item in refs.EnumerateArray())
            {
                if (item.ValueKind != JsonValueKind.String || string.IsNullOrWhiteSpace(item.GetString()))
                {
                    throw new InvalidDataException("references に、DLL の名前でない値があります。");
                }

                list.Add(item.GetString()!);
            }

            return new AsmdefFile(name, filePath, list, isTestAssembly);
        }
        catch (JsonException ex)
        {
            throw new InvalidDataException($"asmdef の JSON を読めません: {ex.Message}", ex);
        }
    }
}
