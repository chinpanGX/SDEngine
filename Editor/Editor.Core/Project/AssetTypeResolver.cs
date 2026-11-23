namespace SDEngine.Editor.Core.Project;

/// <summary>
/// 拡張子から、アセットの種類を決める（FR-PRJ-01）。種類の名前は、検索の <c>t:</c> の名前と同じ（26_Project 3.5 節）。
/// 対応は表（<see cref="ByExtension"/>）に 1 行足すだけで増やせる。Material、RenderPipelineAsset の拡張子は、
/// あとの要件（FR-PRJ-04 など）が足す。
/// </summary>
public static class AssetTypeResolver
{
    public const string VolumeProfile = "VolumeProfile";
    public const string Model = "Model";
    public const string Texture2D = "Texture2D";
    public const string Vrm = "VRM";
    public const string AnimationClip = "AnimationClip";
    public const string Scene = "Scene";

    /// <summary>サブアセットの種類（<c>t:Mesh</c>。拡張子では決まらず、<c>.meta</c> のサブアセットの表から来る。FR-PRJ-07）。</summary>
    public const string Mesh = "Mesh";
    public const string Material = "Material";
    public const string RenderPipelineAsset = "RenderPipelineAsset";

    /// <summary>
    /// <c>t:</c> に書ける種類名（26_Project 3.5 節）。Material と RenderPipelineAsset は、当たるアセットがまだ無い
    /// （拡張子はそれぞれの要件が <see cref="ByExtension"/> に足す）。
    /// </summary>
    public static IReadOnlyList<string> KnownTypes { get; } =
        [Scene, VolumeProfile, Material, RenderPipelineAsset, Texture2D, Model, Mesh, Vrm, AnimationClip];

    private static readonly Dictionary<string, string> ByExtension = new(StringComparer.OrdinalIgnoreCase)
    {
        [".volumeprofile"] = VolumeProfile,
        [".gltf"] = Model,
        [".glb"] = Model,
        [".fbx"] = Model,
        [".png"] = Texture2D,
        [".dds"] = Texture2D,
        [".vrm"] = Vrm,
        [".vrma"] = AnimationClip,
        [".scene"] = Scene,   // t:Scene に要る対応だけ（シーンの読み書きは FR-EDT-09）
        [".mat"] = Material,
    };

    /// <summary>種類の名前。決まらない拡張子（<c>.hlsl</c> など）は null（汎用のアイコンで並べる）。</summary>
    public static string? Resolve(string path)
    {
        var extension = Path.GetExtension(path);
        return ByExtension.TryGetValue(extension, out var type) ? type : null;
    }
}
