using System.Globalization;
using System.Text;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Cli;

/// <summary>
/// 入力の設定の操作（<c>input</c> のグループ）。読み書きはエディタと同じ <see cref="InputManagerAssetDocument"/> と
/// <see cref="InputManagerAssetCommands"/> で行う。項目の名前はアセットの YAML の名前（<c>m_Name</c>、<c>gravity</c> など）。
/// <c>&lt;アセット&gt;</c> を省くと <c>Assets/Settings/InputManager.asset</c>。書く動詞は、書いたあとの軸を <c>list</c> と同じ形で返す。
/// </summary>
public static class InputVerbs
{
    private const string DefaultAsset = RenderPipelineAssetLocator.SettingsFolder + "/" + InputManagerAssetSerializer.FileName;

    private sealed record Field(Func<InputAxis, JsonNode> Get, Func<InputAxis, string, InputAxis> Set);

    // YAML の名前から、軸の値の読み書きへ。並びは YAML と同じ（list の出力の順）。
    private static readonly Dictionary<string, Field> s_fields = new(StringComparer.Ordinal)
    {
        ["m_Name"] = new(a => a.Name, (a, v) => a with { Name = v }),
        ["descriptiveName"] = new(a => a.DescriptiveName, (a, v) => a with { DescriptiveName = v }),
        ["descriptiveNegativeName"] = new(a => a.DescriptiveNegativeName, (a, v) => a with { DescriptiveNegativeName = v }),
        ["negativeButton"] = new(a => a.NegativeButton, (a, v) => a with { NegativeButton = v }),
        ["positiveButton"] = new(a => a.PositiveButton, (a, v) => a with { PositiveButton = v }),
        ["altNegativeButton"] = new(a => a.AltNegativeButton, (a, v) => a with { AltNegativeButton = v }),
        ["altPositiveButton"] = new(a => a.AltPositiveButton, (a, v) => a with { AltPositiveButton = v }),
        ["gravity"] = new(a => a.Gravity, (a, v) => a with { Gravity = ParseFloat(v) }),
        ["dead"] = new(a => a.Dead, (a, v) => a with { Dead = ParseFloat(v) }),
        ["sensitivity"] = new(a => a.Sensitivity, (a, v) => a with { Sensitivity = ParseFloat(v) }),
        ["snap"] = new(a => a.Snap, (a, v) => a with { Snap = ParseBool(v) }),
        ["invert"] = new(a => a.Invert, (a, v) => a with { Invert = ParseBool(v) }),
        ["type"] = new(a => a.Type, (a, v) => a with { Type = ParseChoice(v, InputAxisOptions.Types.Count) }),
        ["axis"] = new(a => a.Axis, (a, v) => a with { Axis = ParseInt(v) }),
        ["joyNum"] = new(a => a.JoyNum, (a, v) => a with { JoyNum = ParseChoice(v, InputAxisOptions.JoyNums.Count) }),
    };

    /// <summary>
    /// <c>input create &lt;フォルダ&gt;</c>: Project の新規作成と同じく、既定の軸のアセットと <c>.meta</c> を作る。
    /// Runtime は決まった場所の 1 つだけを読むので、置き場所は新規作成と同じく固定（あれば上書きしない）。
    /// </summary>
    public static JsonNode Create(CliContext context, CliArguments arguments)
    {
        var database = AssetVerbs.RequireDatabase(context);
        var folder = AssetVerbs.Relative(context, arguments.Positionals[0]).TrimEnd('/');
        var created = new AssetFactory(database, context.Schema).Create(AssetKind.InputManager, folder);
        if (!created.Path.StartsWith(folder + "/", StringComparison.Ordinal))
        {
            context.Warn($"入力の設定は決まった場所に作る: {created.Path}");
        }
        return AssetVerbs.AssetJson(created.Path, created.Guid);
    }

    /// <summary><c>input list [&lt;アセット&gt;]</c>: 軸の一覧（番号と項目）を返す。</summary>
    public static JsonNode List(CliContext context, CliArguments arguments)
    {
        return AxesJson(Load(AssetPath(context, arguments, 0)));
    }

    /// <summary><c>input set [&lt;アセット&gt;] &lt;軸の番号&gt;.&lt;項目&gt; &lt;値&gt;</c>: Inspector で値を変えたときと同じく、1 つの項目を書く。</summary>
    public static JsonNode Set(CliContext context, CliArguments arguments)
    {
        var rest = Rest(arguments, 2);
        var dot = rest[0].IndexOf('.', StringComparison.Ordinal);
        if (dot <= 0 || dot == rest[0].Length - 1)
        {
            throw new CliException($"<軸の番号>.<項目> の形でない: {rest[0]}");
        }
        var name = rest[0][(dot + 1)..];
        var field = s_fields.GetValueOrDefault(name) ?? throw new CliException($"無い項目: {name}");
        return Edit(context, arguments, 2, document =>
        {
            var index = ParseIndex(document, rest[0][..dot]);
            // 値の検査を操作の前に済ませ、型に合わなければ文書もファイルも変えない。
            var changed = field.Set(document.Axes[index], rest[1]);
            InputManagerAssetCommands.SetAxis(document, index, "Change " + name, _ => changed).Do();
        });
    }

    /// <summary><c>input add [&lt;アセット&gt;] [--name &lt;名前&gt;]</c>: 項目が空と 0 の軸を最後に足す。</summary>
    public static JsonNode Add(CliContext context, CliArguments arguments)
    {
        var axis = new InputAxis { Name = arguments.Get("name") ?? string.Empty };
        // Inspector の Add は末尾の軸を写すが、CLI では足した軸の中身を前の軸に依らせない。
        return Edit(context, arguments, 0, document => InputManagerAssetCommands.Set(document, "Add Axis", axes => [.. axes, axis]).Do());
    }

    /// <summary><c>input remove [&lt;アセット&gt;] &lt;軸の番号&gt;</c>: 軸を消す。</summary>
    public static JsonNode Remove(CliContext context, CliArguments arguments)
    {
        var rest = Rest(arguments, 1);
        return Edit(context, arguments, 1, document => InputManagerAssetCommands.Remove(document, ParseIndex(document, rest[0])).Do());
    }

    // 位置の引数が、アセットのあとの引数の数より多ければ、先頭がアセット。
    private static string AssetPath(CliContext context, CliArguments arguments, int restCount)
    {
        return context.Resolve(arguments.Positionals.Count > restCount ? arguments.Positionals[0] : DefaultAsset);
    }

    private static string[] Rest(CliArguments arguments, int count)
    {
        return [.. arguments.Positionals.Skip(arguments.Positionals.Count > count ? 1 : 0).Take(count)];
    }

    // 読んで、変えて、書き込む先（--out があればそこ）に書く。変える途中で例外なら書かない。
    private static JsonNode Edit(CliContext context, CliArguments arguments, int restCount, Action<InputManagerAssetDocument> change)
    {
        var source = AssetPath(context, arguments, restCount);
        var document = Load(source);
        change(document);
        var target = context.OutputPath(source);
        if (target == source)
        {
            document.Save();
        }
        else
        {
            // Path は読み込み元のままなので、--out には Save と同じ手順（UTF-8、BOM なし。一時ファイルから置き換える）で書く。
            Directory.CreateDirectory(Path.GetDirectoryName(target)!);
            var temporary = target + ".tmp";
            File.WriteAllText(temporary, InputManagerAssetSerializer.Write(document), new UTF8Encoding(false));
            File.Move(temporary, target, overwrite: true);
        }
        return AxesJson(document);
    }

    private static InputManagerAssetDocument Load(string path)
    {
        return File.Exists(path) ? InputManagerAssetSerializer.ReadFile(path) : throw new CliException($"ファイルが無い: {path}");
    }

    // 操作のクラスは範囲の外の番号を黙って無視するので、先に断る。
    private static int ParseIndex(InputManagerAssetDocument document, string text)
    {
        return int.TryParse(text, NumberStyles.None, CultureInfo.InvariantCulture, out var index) && index < document.Axes.Count
            ? index
            : throw new CliException($"無い軸の番号: {text}（軸は {document.Axes.Count} 個）");
    }

    internal static float ParseFloat(string text)
    {
        return float.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out var value) && float.IsFinite(value)
            ? value
            : throw new CliException($"数でない: {text}");
    }

    internal static int ParseInt(string text)
    {
        return int.TryParse(text, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var value)
            ? value
            : throw new CliException($"整数でない: {text}");
    }

    // 選択肢の番号。Inspector では一覧から選ぶので、一覧の外の番号は書かせない。
    private static int ParseChoice(string text, int count)
    {
        var value = ParseInt(text);
        return value >= 0 && value < count ? value : throw new CliException($"0〜{count - 1} でない: {text}");
    }

    // YAML の書き方（1/0）と JSON の書き方（true/false）のどちらも受ける。
    internal static bool ParseBool(string text)
    {
        return text switch
        {
            "true" or "1" => true,
            "false" or "0" => false,
            _ => throw new CliException($"true か false でない: {text}"),
        };
    }

    private static JsonObject AxesJson(InputManagerAssetDocument document)
    {
        var axes = new JsonArray();
        for (var i = 0; i < document.Axes.Count; i++)
        {
            var axis = new JsonObject { ["index"] = i };
            foreach (var (name, field) in s_fields)
            {
                axis[name] = field.Get(document.Axes[i]);
            }
            axes.Add(axis);
        }
        return new JsonObject { ["axes"] = axes };
    }
}
