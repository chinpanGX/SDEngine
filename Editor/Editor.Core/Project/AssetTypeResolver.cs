namespace SDEngine.Editor.Core.Project;

/// <summary>
/// 拡張子から、アセットの種類を決める。種類の名前は、検索の <c>t:</c> の名前と同じ。
/// 対応は表（<see cref="ByExtension"/>）に 1 行足すだけで増やせる。
/// </summary>
public static class AssetTypeResolver
{
    public const string VolumeProfile = "VolumeProfile";
    public const string Model = "Model";
    public const string Texture2D = "Texture2D";
    public const string Vrm = "VRM";
    public const string AnimationClip = "AnimationClip";

    /// <summary>音のファイル（<c>.wav</c>、<c>.ogg</c>、<c>.mp3</c>、<c>.flac</c>）。</summary>
    public const string AudioClip = "AudioClip";
    public const string Font = "Font";
    public const string Scene = "Scene";
    public const string Prefab = "Prefab";

    /// <summary>スクリプトのソース（<c>.cpp</c> と <c>.h</c>）。</summary>
    public const string Script = "Script";
    public const string AssemblyDefinition = "AssemblyDefinition";

    /// <summary>サブアセットの種類（<c>t:Mesh</c>。拡張子では決まらず、<c>.meta</c> のサブアセットの表から来る）。</summary>
    public const string Mesh = "Mesh";
    public const string Material = "Material";
    public const string RenderPipelineAsset = "RenderPipelineAsset";
    public const string PhysicsMaterial = "PhysicsMaterial";
    public const string AnimatorController = "AnimatorController";
    public const string AudioMixer = "AudioMixer";
    public const string AvatarMask = "AvatarMask";

    /// <summary>
    /// <c>t:</c> に書ける種類名。検索の型のフィルタは、この順に並べる。
    /// <see cref="Mesh"/> のほかは、<see cref="ByExtension"/> に拡張子がある。
    /// </summary>
    public static IReadOnlyList<string> KnownTypes { get; } =
        [Scene, Prefab, VolumeProfile, Material, RenderPipelineAsset, Texture2D, Model, Mesh, Vrm, AnimationClip, AudioClip, Font,
         Script, AssemblyDefinition, PhysicsMaterial, AnimatorController, AudioMixer, AvatarMask];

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
        [".wav"] = AudioClip,
        [".ogg"] = AudioClip,
        [".mp3"] = AudioClip,
        [".flac"] = AudioClip,
        [".scene"] = Scene,   // t:Scene に要る対応だけ（シーンの読み書きは別の機能）
        [".mat"] = Material,
        [".renderpipeline"] = RenderPipelineAsset,
        [".prefab"] = Prefab,
        [".cpp"] = Script,
        [".h"] = Script,
        [".asmdef"] = AssemblyDefinition,
        [".ttf"] = Font,
        [".otf"] = Font,
        [".physicMaterial"] = PhysicsMaterial,
        [".controller"] = AnimatorController,
        [".mixer"] = AudioMixer,
        [".mask"] = AvatarMask,
    };

    /// <summary>種類の名前。決まらない拡張子（<c>.hlsl</c> など）は null（汎用のアイコンで並べる）。</summary>
    public static string? Resolve(string path)
    {
        var extension = Path.GetExtension(path);
        return ByExtension.TryGetValue(extension, out var type) ? type : null;
    }
}
