using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Prefab;

/// <summary>
/// <c>.prefab</c> の文字列の読み書き。中身はシーンと同じ形（GameObject とコンポーネントのドキュメント）なので、
/// 鍵の並びと fileID の決め方ごと <see cref="SceneYaml"/> に任せる。違いは、根のエンティティが 1 つであること。
/// </summary>
public static class PrefabSerializer
{
    /// <param name="database">GUID の表。あれば、スクリプトのコンポーネントを <c>.h</c> の GUID（<c>m_Script</c>）で書く。</param>
    /// <exception cref="SceneYamlException">型情報が足りない、書けない値があるとき。</exception>
    public static string Write(PrefabAsset prefab, SchemaDocument schema, AssetDatabase? database = null)
    {
        return SceneYaml.Write(prefab.Document, schema, Scripts.ScriptTypeMap.From(database));
    }

    /// <param name="prefabs">
    /// 中に置いた Prefab のインスタンス（入れ子）の元を、GUID から引く関数（<see cref="Loader"/>）。
    /// null のときは、入れ子を持つファイルを読めない。
    /// </param>
    /// <param name="database">GUID の表。<c>m_Script</c> の GUID から、スクリプトのコンポーネントの型を引く。</param>
    /// <exception cref="SceneYamlException">ファイルの形が違う、根のエンティティが 1 つでない、入れ子の元の Prefab が無い。</exception>
    public static PrefabAsset Read(
        string yaml, SchemaDocument schema, Func<string, PrefabAsset?>? prefabs = null, AssetDatabase? database = null)
    {
        var entities = SceneYaml.Read(yaml, schema, prefabs, Scripts.ScriptTypeMap.From(database));
        var roots = entities.Count(entity => entity.Parent is null);
        if (roots != 1)
        {
            throw new SceneYamlException($"Prefab の根のエンティティは 1 つ。{roots} つある");
        }
        return new PrefabAsset(entities);
    }

    /// <summary>
    /// GUID の表から Prefab のファイルを引いて読む関数を作る。中に置いた Prefab のインスタンスも、同じ関数でたどる。
    /// 表に無い、ファイルが無い、自分を中に含む（輪）ときは null を返す（読む側が、元の Prefab が無いエラーにする）。
    /// </summary>
    public static Func<string, PrefabAsset?> Loader(AssetDatabase? database, SchemaDocument schema)
    {
        // 今たどっている Prefab。同じ GUID にもう一度当たったら輪なので、そこで止める。
        var chain = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        return Load;

        PrefabAsset? Load(string guid)
        {
            if (database is null || !AssetGuid.TryParse(guid, out var id) || !database.TryGetPath(id, out var path)
                || !File.Exists(database.FullPath(path)) || !chain.Add(guid))
            {
                return null;
            }
            try
            {
                return Read(File.ReadAllText(database.FullPath(path)), schema, Load, database);
            }
            finally
            {
                chain.Remove(guid);
            }
        }
    }
}
