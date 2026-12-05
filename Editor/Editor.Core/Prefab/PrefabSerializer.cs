using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Prefab;

/// <summary>
/// <c>.prefab</c> の文字列の読み書き。中身はシーンと同じ形（GameObject とコンポーネントのドキュメント）なので、
/// 鍵の並びと fileID の決め方ごと <see cref="SceneYaml"/> に任せる。違いは、根のエンティティが 1 つであること。
/// </summary>
public static class PrefabSerializer
{
    /// <exception cref="SceneYamlException">型情報が足りない、書けない値があるとき。</exception>
    public static string Write(PrefabAsset prefab, SchemaDocument schema)
    {
        return SceneYaml.Write(prefab.Document, schema);
    }

    /// <exception cref="SceneYamlException">ファイルの形が違う、根のエンティティが 1 つでない。</exception>
    public static PrefabAsset Read(string yaml, SchemaDocument schema)
    {
        var entities = SceneYaml.Read(yaml, schema);
        var roots = entities.Count(entity => entity.Parent is null);
        if (roots != 1)
        {
            throw new SceneYamlException($"Prefab の根のエンティティは 1 つ。{roots} つある");
        }
        return new PrefabAsset(entities);
    }
}
