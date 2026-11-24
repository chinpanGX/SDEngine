using System.Text.Json.Nodes;
using System.Windows.Input;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Platform;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.Volume;

/// <summary>
/// Volume の Inspector の、オーバーライド 1 つ分の折りたたみ（FR-INS-06、S-02）。左に active のチェック、右に (?) と (:)（Reset と Remove。D-VOL-09）、
/// その下に ALL / NONE と、パラメータの行（<see cref="Rows"/>）。(?) は、ヘルプの URL の表（D-EDT-17。<see cref="UnityManualLink"/>）に無い型では無効にする。
/// 編集はすべて、Undo のコマンドとして、メモリ上の Profile（<see cref="VolumeProfileDocument"/>）に入る（ファイルへは保存の操作）。
/// </summary>
/// <remarks>
/// 行の部品（FR-INS-03）は <see cref="FieldViewModel"/>（<c>ComponentData</c> の上に作る）を使うので、Profile のコンポーネントの値を
/// <c>{"override", "value"}</c> の形で写した <c>ComponentData</c>（写し）の上に <see cref="ComponentInspectorViewModel"/> を作る。
/// 写しは Profile を正とし、Profile が変わるたび（編集、Undo、Redo）に作り直す。行の確定とスライダーのドラッグは、
/// <see cref="IFieldEditSink"/> を通して Profile のコマンドになる。
/// </remarks>
public sealed class VolumeComponentViewModel : ObservableObject, IDisposable
{
    private readonly VolumeProfileDocument _profile;
    private readonly ComponentSchema _schema;
    private readonly UndoStack _undo;
    private readonly ComponentData _mirror;
    private readonly ComponentInspectorViewModel _inspector;
    private readonly Uri? _helpUrl;
    private bool _isExpanded = true;

    internal VolumeComponentViewModel(
        VolumeProfileDocument profile, VolumeComponentData component, ComponentSchema schema, UndoStack undo, SchemaDocument document,
        IExternalBrowser? browser, AssetReferenceCatalog? assets = null)
    {
        _profile = profile;
        Component = component;
        _schema = schema;
        _undo = undo;
        TypeName = schema.TypeName;
        DisplayName = DisplayNames.Nicify(schema.TypeName);
        _mirror = new ComponentData(schema.TypeName);
        FillMirror();
        _inspector = new ComponentInspectorViewModel(schema, _mirror, null, document, allowCustomEditor: false, sink: new ProfileSink(profile, schema.TypeName, undo), assets: assets);
        Rows = BuildRows();
        Parameters = [.. Rows.OfType<VolumeParameterViewModel>()];
        if (TypeName == ColorCurvesEditorViewModel.TypeName)
        {
            ColorCurves = new ColorCurvesEditorViewModel(Parameters.Select(parameter => parameter.ValueRow).OfType<CurveEditorViewModel>());
        }

        _helpUrl = UnityManualLink.GetUrl(schema.TypeName);
        AllCommand = new RelayCommand(() => SetAll(true));
        NoneCommand = new RelayCommand(() => SetAll(false));
        ResetCommand = new RelayCommand(Reset);
        RemoveCommand = new RelayCommand(Remove);
        OpenHelpCommand = new RelayCommand(() => browser!.Open(_helpUrl!), () => browser is not null && _helpUrl is not null);
        _profile.Changed += OnProfileChanged;
    }

    /// <summary>Profile の中のこのオーバーライド。</summary>
    public VolumeComponentData Component { get; }

    /// <summary>型情報（<c>volumeOverrides</c>）の型名（<c>Tonemapping</c> など）。</summary>
    public string TypeName { get; }

    /// <summary>ヘッダの名前（型名を <see cref="DisplayNames.Nicify"/> にしたもの）。</summary>
    public string DisplayName { get; }

    /// <summary>折りたたみの状態。</summary>
    public bool IsExpanded
    {
        get => _isExpanded;
        set => SetProperty(ref _isExpanded, value);
    }

    /// <summary>ヘッダの active のチェック（ファイルの <c>m_Active</c>）。切り替えは Undo 1 回。</summary>
    public bool IsActive
    {
        get => Component.Active;
        set
        {
            if (value != Component.Active)
            {
                _undo.Execute(VolumeProfileCommands.SetActive(_profile, TypeName, value));
            }
        }
    }

    /// <summary>画面に出す行の並び（見出しと、パラメータの行）。</summary>
    public IReadOnlyList<InspectorRowViewModel> Rows { get; }

    /// <summary>パラメータの行だけ（型情報の順。<c>hideInInspector</c> を除く）。</summary>
    public IReadOnlyList<VolumeParameterViewModel> Parameters { get; }

    /// <summary>Color Curves 専用の編集画面。Color Curves 以外は null。</summary>
    public ColorCurvesEditorViewModel? ColorCurves { get; }

    /// <summary>ALL。このオーバーライドの全パラメータの override のチェックを入れる（Undo 1 回）。</summary>
    public ICommand AllCommand { get; }

    /// <summary>NONE。このオーバーライドの全パラメータの override のチェックを外す（Undo 1 回）。</summary>
    public ICommand NoneCommand { get; }

    /// <summary>⋮ の Reset。全パラメータを型情報の既定値にする（Undo 1 回）。</summary>
    public ICommand ResetCommand { get; }

    /// <summary>⋮ の Remove。オーバーライドを Profile から外す（Undo 1 回）。</summary>
    public ICommand RemoveCommand { get; }

    /// <summary>(?)。Unity のマニュアルの同名のページを開く。表に無い型（Unity に無いオーバーライドなど）では実行できない。</summary>
    public ICommand OpenHelpCommand { get; }

    /// <summary>名前のパラメータの行。</summary>
    /// <exception cref="KeyNotFoundException">その名前の行が無いとき。</exception>
    public VolumeParameterViewModel Parameter(string name)
    {
        return Parameters.FirstOrDefault(parameter => parameter.Name == name)
            ?? throw new KeyNotFoundException($"{TypeName} に行が無いパラメータ: {name}");
    }

    public void Dispose()
    {
        _profile.Changed -= OnProfileChanged;
        _inspector.Dispose();
    }

    internal void SetOverride(string field, bool overrideState)
    {
        var parameter = Component.Parameters.GetValueOrDefault(field);
        if (parameter is null || parameter.OverrideState == overrideState)
        {
            return;
        }
        _undo.Execute(VolumeProfileCommands.SetOverride(_profile, TypeName, field, overrideState));
    }

    private List<InspectorRowViewModel> BuildRows()
    {
        var rows = new List<InspectorRowViewModel>();
        foreach (var field in _inspector.Fields)
        {
            if (field.Schema.Meta.HideInInspector)
            {
                continue;
            }
            if (field.Schema.Meta.Header.Length > 0)
            {
                rows.Add(new HeaderRowViewModel(field));
            }
            // Texture（アセット参照）は、ほかのアセット参照と同じ欄（ドロップ、選択リスト、Undo 1 回。FR-INS-07、D-VOL-11）。
            // Curve は、カーブの編集部品（FR-INS-10）。Color Curves の Hue vs Hue と Hue vs Sat は、端がつながる（Loop）。
            FieldRowViewModel value = field.Schema is { FieldType: "ref", Reference.Kind: ReferenceKind.Asset }
                ? new AssetReferenceFieldViewModel(field)
                : field.Schema.FieldType == "curve"
                    ? new CurveEditorViewModel(field, TypeName == ColorCurvesEditorViewModel.TypeName && ColorCurvesEditorViewModel.IsLoop(field.Name) ? CurveWrapMode.Loop : null)
                    : field.Schema.FieldType == "ref"
                        ? new VolumeReadOnlyFieldViewModel(field)
                        : FieldRowFactory.Create(field);
            rows.Add(new VolumeParameterViewModel(this, field, value));
        }
        return rows;
    }

    // 写し: Profile の値を、型情報の既定値と同じ形（{"override", "value"}）で持つ。Profile に無いパラメータは、型情報の既定値。
    private void FillMirror()
    {
        foreach (var field in _schema.Fields)
        {
            if (Component.Parameters.TryGetValue(field.Name, out var parameter))
            {
                _mirror.Set(field.Name, new JsonObject
                {
                    ["override"] = JsonValue.Create(parameter.OverrideState),
                    ["value"] = parameter.Value?.DeepClone(),
                });
            }
            else
            {
                _mirror.Set(field.Name, field.DefaultValue?.DeepClone());
            }
        }
    }

    private void SetAll(bool overrideState)
    {
        _undo.Execute(VolumeInspectorCommands.SetAllOverrides(_profile, _schema, overrideState));
    }

    private void Reset()
    {
        _undo.Execute(VolumeInspectorCommands.Reset(_profile, _schema));
    }

    private void Remove()
    {
        _undo.Execute(VolumeProfileCommands.RemoveComponent(_profile, TypeName));
    }

    // 編集、Undo、Redo のたびに、写しを作り直して、行に値を読み直させる。
    private void OnProfileChanged(object? sender, EventArgs e)
    {
        FillMirror();
        _inspector.NotifyDataReplaced();
        OnPropertyChanged(nameof(IsActive));
    }

    /// <summary>行の編集を、Profile のコマンドにする（<see cref="IFieldEditSink"/>）。</summary>
    private sealed class ProfileSink(VolumeProfileDocument profile, string typeName, UndoStack undo) : IFieldEditSink
    {
        public UndoStack Undo => undo;

        public IUndoableCommand CreateSetValue(FieldViewModel field, JsonNode? value)
        {
            return VolumeProfileCommands.SetValue(profile, typeName, field.Name, value);
        }
    }
}
