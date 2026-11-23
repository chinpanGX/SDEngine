using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Tests;

/// <summary>Hierarchy のテストが使う、名前と親子だけのシーンを作る補助。</summary>
internal static class TestScenes
{
    private static readonly Lazy<SchemaDocument> Schema = new(SampleScenes.LoadSchema);

    /// <summary>
    /// <c>Root(A(A1,A2),B)</c> の形で、名前と親子（兄弟の順）を書いて、シーンを作る。名前は ( ) , [ を含まない文字列（前後の空白は捨てる）。
    /// 名前の直後の <c>[Light]</c> は、そのコンポーネントを持たせる書き方（<c>[Camera;Light]</c> で複数）。
    /// 根は 1 つ以上並べてよい（<c>A,B</c>）。返す辞書は、名前からエンティティの ID を引く（名前は重ならないこと）。
    /// </summary>
    public static (SceneDocument Document, IReadOnlyDictionary<string, EntityId> Ids) Tree(string spec)
    {
        var document = new SceneDocument();
        var ids = new Dictionary<string, EntityId>();
        var position = 0;
        var rootIndex = 0;
        while (position < spec.Length)
        {
            ParseNode(spec, ref position, null, rootIndex++, document, ids);
            if (position < spec.Length)
            {
                if (spec[position] != ',')
                {
                    throw new FormatException($"{position} 文字目に , が要る: {spec}");
                }
                position++;
            }
        }
        return (document, ids);
    }

    /// <summary>シーンのファイル（FR-ECS-06）を読んだシーン。</summary>
    public static SceneDocument Load(string path)
    {
        var document = new SceneDocument();
        document.ReplaceAll(SceneYaml.Read(File.ReadAllText(path), Schema.Value));
        return document;
    }

    /// <summary>名前だけのエンティティを、親の末尾の子に足す（parent が null なら根の末尾）。</summary>
    public static EntityId AddChild(SceneDocument document, EntityId? parent, string name)
    {
        var id = EntityId.NewId();
        document.CreateEntity(id, parent, int.MaxValue, [SampleScenes.Info(Schema.Value, name)]);
        return id;
    }

    /// <summary>名前を書き換える（SetFields。<c>EntityInfo</c> の <c>name</c>）。</summary>
    public static void Rename(SceneDocument document, EntityId id, string name)
    {
        document.SetFields(id, EntityInfoView.TypeName, [("name", System.Text.Json.Nodes.JsonValue.Create(name))]);
    }

    /// <summary>エンティティの EntityInfo の窓口（名前など）。</summary>
    public static EntityInfoView EntityInfo(this SceneDocument document, EntityId id)
    {
        return new EntityInfoView(document.Find(id)!.FindComponent(EntityInfoView.TypeName)!);
    }

    /// <summary>シーンのファイルの文字列（D-ENG-59）。GUID、親、並び、コンポーネントの比較に使う。</summary>
    public static string Write(SceneDocument document)
    {
        return SceneYaml.Write(document, Schema.Value);
    }

    /// <summary>エンティティの子の ID（兄弟の順）。</summary>
    public static IReadOnlyList<EntityId> Children(this SceneDocument document, EntityId id)
    {
        return document.Find(id)!.Children;
    }

    /// <summary>エンティティの親の ID。根なら null。</summary>
    public static EntityId? Parent(this SceneDocument document, EntityId id)
    {
        return document.Find(id)!.Parent;
    }

    /// <summary>シーンの並びで、最後のエンティティ。</summary>
    public static EntityId LastEntity(this SceneDocument document)
    {
        return document.Entities().Last().Id;
    }

    private static void ParseNode(
        string spec, ref int position, EntityId? parent, int index, SceneDocument document, Dictionary<string, EntityId> ids)
    {
        var start = position;
        while (position < spec.Length && spec[position] is not ('(' or ')' or ',' or '['))
        {
            position++;
        }
        var name = spec[start..position].Trim();
        var extra = new List<ComponentData>();
        if (position < spec.Length && spec[position] == '[')
        {
            var close = spec.IndexOf(']', position);
            if (close < 0)
            {
                throw new FormatException($"] が足りない: {spec}");
            }
            foreach (var typeName in spec[(position + 1)..close].Split(';', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries))
            {
                extra.Add(ComponentData.CreateDefault(Schema.Value, typeName));
            }
            position = close + 1;
        }
        if (name.Length == 0)
        {
            throw new FormatException($"{start} 文字目に名前が要る: {spec}");
        }

        var id = EntityId.NewId();
        ids.Add(name, id);
        document.CreateEntity(id, parent, index, [SampleScenes.Info(Schema.Value, name), .. extra]);

        if (position < spec.Length && spec[position] == '(')
        {
            position++;
            var childIndex = 0;
            while (true)
            {
                ParseNode(spec, ref position, id, childIndex++, document, ids);
                if (position >= spec.Length)
                {
                    throw new FormatException($") が足りない: {spec}");
                }
                if (spec[position++] == ')')
                {
                    break;
                }
            }
        }
    }
}