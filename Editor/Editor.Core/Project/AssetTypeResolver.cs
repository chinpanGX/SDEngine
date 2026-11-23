namespace SDEngine.Editor.Core.Project;

/// <summary>
/// 拡張子から、アセットの種類を決める（FR-PRJ-01）。種類の名前は、検索の <c>t:</c> の名前と同じ（26_Project 3.5 節）。
/// 対応は表（<see cref="ByExtension"/>）に 1 行足すだけで増やせる。Scene、Material、RenderPipelineAsset の拡張子は、
/// あとの要件（FR-PRJ-07、FR-PRJ-04）が足す。
/// </summary>
public static class AssetTypeResolver
{
    public const string VolumeProfile = "VolumeProfile";
    public const string Model = "Model";
    public const string Texture2D = "Texture2D";
    public const string Vrm = "VRM";
    public const string AnimationClip = "AnimationClip";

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
    };

    /// <summary>種類の名前。決まらない拡張子（<c>.hlsl</c> など）は null（汎用のアイコンで並べる）。</summary>
    public static string? Resolve(string path)
    {
        var extension = Path.GetExtension(path);
        return ByExtension.TryGetValue(extension, out var type) ? type : null;
    }
}
