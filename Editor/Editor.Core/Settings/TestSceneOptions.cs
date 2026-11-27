using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;

namespace SDEngine.Editor.Core.Settings;

/// <summary>
/// UI テスト用の起動の引数（D-EDT-16、D-EDT-19）。<c>--test-scene &lt;シーンのファイル&gt;</c> は、シーンのファイル（YAML。FR-ECS-06）を
/// 読んで起動する。<c>--select &lt;エンティティ名&gt;</c> は、読んだシーンのその名前のエンティティを選んだ状態で起動する
/// （複数は <c>,</c> で区切る。最初の名前が主の選択）。選ぶ UI（Hierarchy、クリック選択）より前の要件の UI テストが使う。
/// </summary>
public sealed class TestSceneOptions
{
    public const string TestSceneArgument = "--test-scene";
    public const string SelectArgument = "--select";
    public const string SelectAssetArgument = "--select-asset";

    private TestSceneOptions(string? scenePath, IReadOnlyList<string> select, string? selectAsset = null)
    {
        ScenePath = scenePath;
        Select = select;
        SelectAsset = selectAsset;
    }

    /// <summary>読むシーンのファイル。<c>--test-scene</c> が無いときは null。</summary>
    public string? ScenePath { get; }

    /// <summary>選ぶエンティティの名前（引数に書いた順）。</summary>
    public IReadOnlyList<string> Select { get; }

    /// <summary>
    /// <c>--select-asset</c>（FR-INS-08）: 選んだ状態で起動するアセットの、リポジトリからの相対パス（<c>/</c> 区切り）。無ければ null。
    /// Project で選んだときと同じく、アセットの選択の共有に載せる。<c>Assets/</c> の外（<c>Tests/Data/</c>）のファイルも受ける。
    /// </summary>
    public string? SelectAsset { get; }

    /// <summary>テストのシーンを読む指定があるか。</summary>
    public bool IsRequested => ScenePath is not null;

    /// <summary>Editor.exe の引数から作る。実行ファイル自身の名前は含めない。ほかの引数は無視する。</summary>
    /// <exception cref="ArgumentException">値が無い、または <c>--select</c> だけで <c>--test-scene</c> が無いとき。</exception>
    public static TestSceneOptions FromArgs(IReadOnlyList<string> args)
    {
        string? scene = null;
        string? select = null;
        string? selectAsset = null;
        for (var i = 0; i < args.Count; i++)
        {
            if (args[i] is not (TestSceneArgument or SelectArgument or SelectAssetArgument))
            {
                continue;
            }
            if (i + 1 >= args.Count || string.IsNullOrWhiteSpace(args[i + 1])
                || args[i + 1].StartsWith("--", StringComparison.Ordinal))
            {
                throw new ArgumentException($"{args[i]} の次に値が必要", nameof(args));
            }
            if (args[i] == TestSceneArgument)
            {
                scene ??= args[i + 1];
            }
            else if (args[i] == SelectAssetArgument)
            {
                selectAsset ??= args[i + 1];
            }
            else
            {
                select ??= args[i + 1];
            }
            i++;
        }

        if (select is not null && scene is null)
        {
            throw new ArgumentException($"{SelectArgument} は {TestSceneArgument} といっしょに使う", nameof(args));
        }
        var names = select is null
            ? []
            : select.Split(',', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries);
        return new TestSceneOptions(scene, names, selectAsset?.Replace('\\', '/'));
    }

    /// <summary>
    /// シーンのファイルを <paramref name="scene"/> に読み込み、<see cref="Select"/> の名前のエンティティを選ぶ。
    /// 同じ名前のエンティティが複数あるときは、シーンの並びで最初のもの。<see cref="IsRequested"/> が false なら何もしない。
    /// </summary>
    /// <exception cref="FileNotFoundException">シーンのファイルが無いとき。</exception>
    /// <exception cref="SceneYamlException">シーンのファイルが読めないとき。</exception>
    /// <exception cref="SceneMigrationException">古い版を移行できないとき。</exception>
    /// <exception cref="InvalidOperationException">選ぶ名前のエンティティがシーンに無いとき。</exception>
    /// <param name="database">GUID の表。あれば、読んだシーンの Volume の <c>profile</c> のパスを GUID に直す（FR-PRJ-05。D-VOL-11）。</param>
    public void Apply(SceneDocument scene, SelectionService selection, SchemaDocument schema, AssetDatabase? database = null)
    {
        if (ScenePath is null)
        {
            return;
        }
        if (!File.Exists(ScenePath))
        {
            throw new FileNotFoundException($"{TestSceneArgument} のシーンのファイルが無い: {ScenePath}", ScenePath);
        }
        // 開くのと同じ読み方（古い版の移行と、パスの参照の GUID への置き換え。FR-EDT-09）。読んだシーンは、保存先がそのファイルの、保存済みの状態。
        new SceneSerializer(schema).Load(ScenePath, scene, database);

        var named = scene.Entities()
            .Select(entity => (Entity: entity, Name: entity.FindComponent(EntityInfoView.TypeName) is { } info ? new EntityInfoView(info).Name : string.Empty))
            .ToList();
        var ids = new List<EntityId>();
        foreach (var name in Select)
        {
            var found = named.FirstOrDefault(item => item.Name == name);
            if (found.Entity is null)
            {
                throw new InvalidOperationException($"{SelectArgument} の名前のエンティティがシーンに無い: {name}");
            }
            ids.Add(found.Entity.Id);
        }
        if (ids.Count > 0)
        {
            selection.Set(ids, ids[0]);
        }
    }

    /// <summary><see cref="SelectAsset"/> のアセットを、アセットの選択の共有に載せる（Inspector が Material を出す）。指定が無ければ何もしない。</summary>
    public void ApplyAssetSelection(Selection.AssetSelectionService assetSelection)
    {
        if (SelectAsset is not null)
        {
            // "パス#番号" は VRM のマテリアルのサブアセット（FR-TOON-07）。
            var hash = SelectAsset.LastIndexOf('#');
            if (hash > 0 && int.TryParse(SelectAsset.AsSpan(hash + 1), out var index))
            {
                assetSelection.SelectMaterial(SelectAsset[..hash], index);
            }
            else
            {
                assetSelection.Select(SelectAsset);
            }
        }
    }
}
