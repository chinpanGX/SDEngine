using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Platform;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.Volume;

/// <summary>
/// Volume の Inspector の、オーバーライドの一覧と [Add Override]（S-02）。Profile（<see cref="VolumeProfileDocument"/>）の
/// コンポーネントのうち、型情報（<c>volumeOverrides</c>）にある型を、追加の順に並べる。型情報に無い型（読めない効果）は出さない
/// （Profile には残り、保存で書き戻す。21_通信と同期 3.4 節）。Profile が無いとき（<see cref="Profile"/> が null）は空で、Add Override も出さない。
/// Add、Remove、Undo、Redo で Profile が変わると、一覧を追う（残るオーバーライドの ViewModel は、折りたたみの状態を保つために使い回す）。
/// </summary>
public sealed class VolumeOverridesRowViewModel : InspectorRowViewModel, IDisposable
{
    private static readonly IReadOnlyList<VolumeComponentViewModel> NoComponents = [];

    private readonly UndoStack _undo;
    private readonly SchemaDocument _schema;
    private readonly IExternalBrowser? _browser;
    private readonly AssetReferenceCatalog? _assets;
    private VolumeProfileDocument? _profile;
    private IReadOnlyList<VolumeComponentViewModel> _components = NoComponents;

    internal VolumeOverridesRowViewModel(UndoStack undo, SchemaDocument schema, IExternalBrowser? browser, AssetReferenceCatalog? assets = null)
    {
        _assets = assets;
        _undo = undo;
        _schema = schema;
        _browser = browser;
    }

    public override string Label => "Overrides";

    public override bool IsVisible => true;

    /// <summary>いま一覧にしている Profile。割り当てが無い（または読めない）ときは null。</summary>
    public VolumeProfileDocument? Profile => _profile;

    /// <summary>オーバーライドの並び（Profile のコンポーネントの順）。</summary>
    public IReadOnlyList<VolumeComponentViewModel> Components
    {
        get => _components;
        private set => SetProperty(ref _components, value);
    }

    /// <summary>[Add Override] を出すか（Profile があるときだけ）。</summary>
    public bool CanAddOverride => _profile is not null;

    /// <summary>
    /// Add Override のポップアップの中身を、開くたびに新しく作る（検索文字は空から始まる）。Profile が無いときは null。
    /// 使い終えたら Dispose する。
    /// </summary>
    public AddOverrideViewModel? CreateAddOverride()
    {
        return _profile is { } profile ? new AddOverrideViewModel(profile, _undo, _schema) : null;
    }

    /// <summary>名前のオーバーライド。</summary>
    /// <exception cref="KeyNotFoundException">一覧に無いとき。</exception>
    public VolumeComponentViewModel Component(string typeName)
    {
        return _components.FirstOrDefault(component => component.TypeName == typeName)
            ?? throw new KeyNotFoundException($"一覧に無いオーバーライド: {typeName}");
    }

    /// <summary>一覧にする Profile を替える（同じものなら何もしない）。</summary>
    internal void SetProfile(VolumeProfileDocument? profile)
    {
        if (ReferenceEquals(_profile, profile))
        {
            return;
        }
        if (_profile is not null)
        {
            _profile.Changed -= OnProfileChanged;
        }
        _profile = profile;
        if (_profile is not null)
        {
            _profile.Changed += OnProfileChanged;
        }
        OnPropertyChanged(nameof(Profile));
        OnPropertyChanged(nameof(CanAddOverride));
        Rebuild();
    }

    public void Dispose()
    {
        if (_profile is not null)
        {
            _profile.Changed -= OnProfileChanged;
            _profile = null;
        }
        DisposeAll(_components);
        _components = NoComponents;
    }

    private void OnProfileChanged(object? sender, EventArgs e)
    {
        Rebuild();
    }

    // 並びが変わったときだけ作り直す。同じ中身（VolumeComponentData）のものは、ViewModel を使い回す。
    private void Rebuild()
    {
        var wanted = _profile is null
            ? []
            : _profile.Components.Where(component => component.IsKnown && _schema.FindVolumeOverride(component.TypeName) is not null).ToList();
        if (wanted.Count == _components.Count && wanted.Zip(_components).All(pair => ReferenceEquals(pair.First, pair.Second.Component)))
        {
            return;
        }
        var old = _components;
        var reusable = old.ToDictionary(component => component.Component);
        var next = new List<VolumeComponentViewModel>();
        foreach (var component in wanted)
        {
            next.Add(reusable.Remove(component, out var existing)
                ? existing
                : new VolumeComponentViewModel(_profile!, component, _schema.FindVolumeOverride(component.TypeName)!, _undo, _schema, _browser, _assets));
        }
        Components = next;
        DisposeAll(reusable.Values);
    }

    private static void DisposeAll(IEnumerable<VolumeComponentViewModel> components)
    {
        foreach (var component in components)
        {
            component.Dispose();
        }
    }
}
