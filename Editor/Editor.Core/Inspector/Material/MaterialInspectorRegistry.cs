using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Commands;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.Material;

/// <summary>
/// シェーダの固定 GUID から、Material の Inspector を作る関数を引く対応表。
/// 登録は Lit、MToon、Particles/Unlit、Particles/Lit。MToon は名前一覧と NameOf のための登録で、VRM 内の MToon の Inspector は MaterialDocument を使わず別の入口で作る。Shader の行の選択肢もここから作る。
/// </summary>
public static class MaterialInspectorRegistry
{
    // Change が null のシェーダは、Shader の行で選んでも .mat を変えない（その .mat をランタイムが読めないため）。
    private sealed record Entry(
        string Name, string ShaderGuid, Func<MaterialDocument, UndoStack, AssetReferenceCatalog?, MaterialInspectorViewModelBase> Create,
        ShaderChange? Change = null);

    private static readonly ShaderChange LitChange = new(
        BuiltinAssets.Guid, BuiltinAssets.LitShader.FileId, 0, LitMaterialProperties.TextureNames, LitMaterialProperties.FloatDefaults,
        LitMaterialProperties.ColorDefaults, new Dictionary<string, float>());

    private static readonly List<Entry> Entries =
    [
        new("Lit", BuiltinAssets.Guid, (document, undo, assets) => new LitMaterialInspectorViewModel(document, undo, assets), LitChange),
        new(MToonMaterialProperties.ShaderName, MToonMaterialProperties.ShaderGuid, (document, undo, assets) => new LitMaterialInspectorViewModel(document, undo, assets)), // MToon の .mat の Inspector は未実装のため Lit で代替
        new(ParticlesUnlitProperties.ShaderName, ParticlesUnlitProperties.ShaderGuid,
            (document, undo, assets) => new ParticlesUnlitMaterialInspectorViewModel(document, undo, assets), ParticlesUnlitProperties.Change),
        new(ParticlesLitProperties.ShaderName, ParticlesLitProperties.ShaderGuid,
            (document, undo, assets) => new ParticlesLitMaterialInspectorViewModel(document, undo, assets), ParticlesLitProperties.Change),
    ];

    public static IReadOnlyList<string> ShaderNames => [.. Entries.Select(entry => entry.Name)];

    /// <summary>シェーダの GUID の名前。知らない GUID は null。</summary>
    public static string? NameOf(string? shaderGuid)
    {
        return Entries.FirstOrDefault(entry => entry.ShaderGuid == shaderGuid)?.Name;
    }

    /// <summary>その名前のシェーダへ切り替える変更。.mat を変えない名前と、知らない名前は null。</summary>
    public static ShaderChange? ChangeFor(string name)
    {
        return Entries.FirstOrDefault(entry => entry.Name == name)?.Change;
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
