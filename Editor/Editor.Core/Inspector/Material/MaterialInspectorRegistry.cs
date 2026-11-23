using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.Material;

/// <summary>
/// シェーダの固定 GUID から、Material の Inspector を作る関数を引く対応表（FR-INS-08 の決めたこと 4）。
/// 登録は Lit だけ。MToon の Inspector（S-11）を作る要件が、<see cref="Register"/> で 1 行足す。Shader の行の選択肢もここから作る。
/// </summary>
public static class MaterialInspectorRegistry
{
    private sealed record Entry(string Name, string ShaderGuid, Func<MaterialDocument, UndoStack, AssetReferenceCatalog?, MaterialInspectorViewModelBase> Create);

    private static readonly List<Entry> Entries =
    [
        new("Lit", BuiltinAssets.Guid, (document, undo, assets) => new LitMaterialInspectorViewModel(document, undo, assets)),
    ];

    public static IReadOnlyList<string> ShaderNames => [.. Entries.Select(entry => entry.Name)];

    /// <summary>シェーダの GUID の名前。知らない GUID は null。</summary>
    public static string? NameOf(string? shaderGuid)
    {
        return Entries.FirstOrDefault(entry => entry.ShaderGuid == shaderGuid)?.Name;
    }

    /// <summary>Material のシェーダに合う Inspector を作る。知らないシェーダは Lit の Inspector（行は Lit の名前で出す）。</summary>
    public static MaterialInspectorViewModelBase Create(MaterialDocument document, UndoStack undo, AssetReferenceCatalog? assets = null)
    {
        var entry = Entries.FirstOrDefault(item => item.ShaderGuid == document.ShaderGuid) ?? Entries[0];
        return entry.Create(document, undo, assets);
    }

    public static void Register(string name, string shaderGuid, Func<MaterialDocument, UndoStack, AssetReferenceCatalog?, MaterialInspectorViewModelBase> create)
    {
        Entries.Add(new Entry(name, shaderGuid, create));
    }
}
