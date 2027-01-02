using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Inspector.Particles;

/// <summary>
/// Particle System の手書きの Inspector（属性で自己登録する）。項目を、部分（<see cref="Sections"/>）に分けて出す。
/// 型情報（<c>ComponentEditContext.Schema</c>）が無い文脈では使えず、型情報からの自動表示になる。
/// </summary>
[CustomEditor(TypeName)]
public sealed class ParticleSystemEditor : ICustomComponentEditor
{
    public const string TypeName = "ParticleSystem";

    // 型情報の header を使わないのは、emissionEnabled のように、名前と見出しだけでは部分を決められない項目があるため。
    private static readonly (string Label, string? Toggle, string[] Fields)[] Layout =
    [
        ("Particle System", null,
        [
            "duration", "looping", "prewarm", "startDelay", "startLifetime", "startSpeed", "startSize", "startRotation", "startColor",
            "gravityModifier", "simulationSpace", "simulationSpeed", "deltaTime", "scalingMode", "playOnAwake", "maxParticles",
            "stopAction", "autoRandomSeed", "randomSeed",
        ]),
        ("Emission", "emissionEnabled", ["rateOverTime", "rateOverDistance", "bursts"]),
        ("Shape", "shapeEnabled",
        [
            "shapeType", "shapeAngle", "shapeRadius", "shapeRadiusThickness", "shapeArc", "shapePosition", "shapeRotation", "shapeScale",
        ]),
        ("Velocity over Lifetime", "velocityOverLifetimeEnabled",
        [
            "velocityOverLifetimeX", "velocityOverLifetimeY", "velocityOverLifetimeZ", "velocityOverLifetimeSpace",
        ]),
        ("Limit Velocity over Lifetime", "limitVelocityOverLifetimeEnabled",
        [
            "limitVelocitySpeed", "limitVelocityDampen", "limitVelocityDrag", "limitVelocityMultiplyDragBySize",
            "limitVelocityMultiplyDragByVelocity",
        ]),
        ("Force over Lifetime", "forceOverLifetimeEnabled",
        [
            "forceOverLifetimeX", "forceOverLifetimeY", "forceOverLifetimeZ", "forceOverLifetimeSpace", "forceOverLifetimeRandomized",
        ]),
        ("Color over Lifetime", "colorOverLifetimeEnabled", ["colorOverLifetime"]),
        ("Size over Lifetime", "sizeOverLifetimeEnabled", ["sizeOverLifetime"]),
        ("Rotation over Lifetime", "rotationOverLifetimeEnabled", ["rotationOverLifetime"]),
        ("Noise", "noiseEnabled", ["noiseStrength", "noiseFrequency", "noiseOctaves", "noiseDamping"]),
        ("Collision", "collisionEnabled",
        [
            "collisionType", "collisionPlanes", "collisionDampen", "collisionBounce", "collisionLifetimeLoss",
            "collisionRadiusScale", "collisionCollidesWith", "collisionSendMessages",
        ]),
        ("Sub Emitters", "subEmittersEnabled", ["subEmitters"]),
        ("Texture Sheet Animation", "textureSheetAnimationEnabled",
        [
            "textureSheetTilesX", "textureSheetTilesY", "textureSheetFrameOverTime", "textureSheetStartFrame", "textureSheetCycles",
        ]),
    ];

    private readonly ComponentEditContext _context;
    private readonly ComponentInspectorViewModel _body;

    /// <summary>この手書きの Inspector が作れるか（<see cref="CustomEditorFactory"/> が、作る前に調べる）。</summary>
    public static bool IsAvailable(ComponentEditContext? context)
    {
        return context?.Schema?.FindComponent(TypeName) is not null;
    }

    public ParticleSystemEditor(ComponentData data, ComponentEditContext? context)
    {
        if (!IsAvailable(context))
        {
            throw new ArgumentException("Particle System の Inspector には、型情報を持つ文脈が要る", nameof(context));
        }
        _context = context!;
        var schema = _context.Schema!;
        _body = new ComponentInspectorViewModel(schema.FindComponent(TypeName)!, data, _context, schema, allowCustomEditor: false);

        var placed = Layout.SelectMany(section => section.Fields.Append(section.Toggle)).ToHashSet();
        // 部分の表に無い項目も、画面から消えないように、最初の部分の終わりに出す。
        var others = _body.Rows.OfType<FieldRowViewModel>().Select(row => row.Name).Where(name => !placed.Contains(name));
        Sections =
        [
            .. Layout.Select((section, index) => new ParticleSectionRowViewModel(
                section.Label,
                section.Toggle is null ? null : _body.Field<BoolFieldViewModel>(section.Toggle),
                [.. (index == 0 ? section.Fields.Concat(others) : section.Fields).Select(CreateRow)])),
        ];
    }

    public IReadOnlyList<ParticleSectionRowViewModel> Sections { get; }

    public IReadOnlyList<InspectorRowViewModel> Rows => Sections;

    /// <summary>名前の項目の行。</summary>
    /// <exception cref="InvalidOperationException">その名前の行が無いとき。</exception>
    public T Row<T>(string name) where T : FieldRowViewModel
    {
        return (T)Sections.SelectMany(section => section.Rows).Single(row => row.Name == name);
    }

    public void Dispose()
    {
        foreach (var row in Sections.SelectMany(section => section.Rows).OfType<IDisposable>())
        {
            row.Dispose();
        }
        _body.Dispose();
    }

    private FieldRowViewModel CreateRow(string name)
    {
        var field = _body.Field(name);
        return field.Schema.FieldType switch
        {
            "struct" => StructFieldInspector.CreateRow(field),
            "list" when field.Schema.Element?.StructName == "ParticleBurst" => new BurstListViewModel(field, IsInsidePrefabInstance),
            "list" when field.Schema.Element?.StructName == "ParticleSubEmitter" => new SubEmitterListViewModel(field, IsInsidePrefabInstance),
            "list" when field.Schema.Element?.Reference?.Kind == ReferenceKind.Entity => new EntityListViewModel(field, IsInsidePrefabInstance),
            _ => _body.Field<FieldRowViewModel>(name),
        };
    }

    // インスタンスに足した部品は、中身ごとシーンに保存されるので、当てはまらない。
    private bool IsInsidePrefabInstance()
    {
        return _context.Scene.Find(_context.Entity) is { PrefabLink: not null } entity && !PrefabOverrides.IsAddedComponent(entity, TypeName);
    }
}
