using System.Text;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Cli;

/// <summary>
/// Volume Profile の操作（<c>volume</c> のグループ）。読み書きはエディタと同じ <see cref="VolumeProfileDocument"/> と
/// <see cref="VolumeProfileCommands"/> で行う。値の検査は文書の側（型情報と合わなければ例外で、何も変えない）。
/// 書く動詞は、書いたあとの Profile を <c>list</c> と同じ形で返す。
/// </summary>
public static class VolumeVerbs
{
    /// <summary><c>volume list &lt;Profile&gt;</c>: コンポーネント（型、有効か）と、パラメータ（名前、上書きするか、値）の一覧を返す。</summary>
    public static JsonNode List(CliContext context, CliArguments arguments)
    {
        return ProfileJson(Load(context, context.Resolve(arguments.Positionals[0])));
    }

    /// <summary><c>volume add &lt;Profile&gt; &lt;型&gt;</c>: Add Override と同じく、型情報の既定値で足す。</summary>
    public static JsonNode Add(CliContext context, CliArguments arguments)
    {
        return Edit(context, arguments, document =>
        {
            var typeName = arguments.Positionals[1];
            // 文書は重なりを InvalidOperationException にするので、操作の失敗として先に断る。
            if (document.Find(typeName) is not null)
            {
                throw new CliException($"すでにあるオーバーライド: {typeName}");
            }
            VolumeProfileCommands.AddComponent(document, typeName).Do();
        });
    }

    /// <summary><c>volume remove &lt;Profile&gt; &lt;型&gt;</c>: オーバーライドを外す。</summary>
    public static JsonNode Remove(CliContext context, CliArguments arguments)
    {
        return Edit(context, arguments, document => VolumeProfileCommands.RemoveComponent(document, arguments.Positionals[1]).Do());
    }

    /// <summary>
    /// <c>volume set &lt;Profile&gt; &lt;型&gt;.&lt;パラメータ&gt; &lt;値&gt;</c>: Inspector で値を変えたときと同じく、値だけを書く
    /// （上書きの印は変えない）。値は JSON。
    /// </summary>
    public static JsonNode Set(CliContext context, CliArguments arguments)
    {
        var (typeName, field) = SplitField(arguments.Positionals[1]);
        var value = JsonNode.Parse(arguments.Positionals[2]);
        return Edit(context, arguments, document => VolumeProfileCommands.SetValue(document, typeName, field, value).Do());
    }

    /// <summary><c>volume override &lt;Profile&gt; &lt;型&gt;.&lt;パラメータ&gt; true|false</c>: 上書きの切り替えを書く。</summary>
    public static JsonNode Override(CliContext context, CliArguments arguments)
    {
        var (typeName, field) = SplitField(arguments.Positionals[1]);
        var state = ParseBool(arguments.Positionals[2]);
        return Edit(context, arguments, document => VolumeProfileCommands.SetOverride(document, typeName, field, state).Do());
    }

    /// <summary><c>volume active &lt;Profile&gt; &lt;型&gt; true|false</c>: コンポーネントの有効を書く。</summary>
    public static JsonNode Active(CliContext context, CliArguments arguments)
    {
        var active = ParseBool(arguments.Positionals[2]);
        return Edit(context, arguments, document => VolumeProfileCommands.SetActive(document, arguments.Positionals[1], active).Do());
    }

    // 読んで、変えて、書き込む先（--out があればそこ）に書く。変える途中で例外なら書かない。
    private static JsonNode Edit(CliContext context, CliArguments arguments, Action<VolumeProfileDocument> change)
    {
        var source = context.Resolve(arguments.Positionals[0]);
        var document = Load(context, source);
        change(document);
        var target = context.OutputPath(source);
        if (target == source)
        {
            document.Save();
        }
        else
        {
            // Path は読み込み元のままなので、--out には Save と同じ手順（UTF-8、BOM なし。一時ファイルに書いてから置き換える）で書く。
            Directory.CreateDirectory(Path.GetDirectoryName(target)!);
            var temporary = target + ".tmp";
            File.WriteAllText(temporary, VolumeProfileSerializer.Write(document), new UTF8Encoding(false));
            File.Move(temporary, target, overwrite: true);
        }
        return ProfileJson(document);
    }

    private static VolumeProfileDocument Load(CliContext context, string path)
    {
        return File.Exists(path) ? VolumeProfileSerializer.Load(path, context.Schema) : throw new CliException($"ファイルが無い: {path}");
    }

    private static (string TypeName, string Field) SplitField(string text)
    {
        var dot = text.IndexOf('.', StringComparison.Ordinal);
        return dot > 0 && dot < text.Length - 1
            ? (text[..dot], text[(dot + 1)..])
            : throw new CliException($"<型>.<パラメータ> の形でない: {text}");
    }

    private static bool ParseBool(string text)
    {
        return text switch
        {
            "true" => true,
            "false" => false,
            _ => throw new CliException($"true か false でない: {text}"),
        };
    }

    private static JsonObject ProfileJson(VolumeProfileDocument document)
    {
        var components = new JsonArray();
        foreach (var component in document.Components)
        {
            var fields = new JsonArray();
            foreach (var (name, parameter) in component.Parameters)
            {
                fields.Add(new JsonObject
                {
                    ["name"] = name,
                    ["override"] = parameter.OverrideState,
                    ["value"] = parameter.Value?.DeepClone(),
                });
            }
            components.Add(new JsonObject { ["type"] = component.TypeName, ["active"] = component.Active, ["fields"] = fields });
        }
        return new JsonObject { ["components"] = components };
    }
}
