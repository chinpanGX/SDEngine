using System.Collections.ObjectModel;
using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Debugger;
using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Lighting;

/// <summary>Sun Source の候補 1 件（Directional の Light を持つ GameObject）。</summary>
public sealed record SunOption(long FileId, string Name);

/// <summary>
/// Lighting ウィンドウの Environment タブの ViewModel。シーンの <see cref="EnvironmentSettings"/> を編集し、Undo に積む。
/// ランタイムへの送信は <c>EnvironmentEditSender</c> が SceneDocument の変更から行うので、ここは通信を知らない。
/// Sky は Physically Based Sky だけ。Sun Source の候補は Directional の Light だけ（型情報からの自動表示の参照の欄が使えないので選択欄）。Sun Source の参照先が無いときは値を保ったまま「Missing」と出す。
/// </summary>
[EditorPanel(PanelIds.Lighting, "Lighting")]
public sealed partial class LightingViewModel : ObservableObject, IDisposable
{
    public const string MissingText = "Missing";
    public const string NoneText = "None";

    private readonly SceneDocument _scene;
    private readonly UndoStack _undo;

    /// <summary>パネルの登録が引数なしで作れるようにするための、空のシーンにつなぐ形。</summary>
    public LightingViewModel() : this(new SceneDocument(), new UndoStack())
    {
    }

    /// <param name="realtimeGi">Realtime GI の節（FR-LGT-02）。省くと、つながっていない Rendering Debugger につなぐ（何も送らない）。</param>
    /// <param name="activeOverride">Active Override の節（FR-LGT-03）。省くと、つながっていない Rendering Debugger につなぐ。</param>
    public LightingViewModel(SceneDocument scene, UndoStack undo, RealtimeGiViewModel? realtimeGi = null, ActiveOverrideViewModel? activeOverride = null)
    {
        _scene = scene;
        _undo = undo;
        RealtimeGi = realtimeGi ?? new RealtimeGiViewModel(new RenderingDebuggerViewModel(), null);
        ActiveOverride = activeOverride ?? new ActiveOverrideViewModel(new RenderingDebuggerViewModel(), new SelectionService());
        scene.Changed += OnSceneChanged;
        Refresh();
    }

    private void OnSceneChanged(object? sender, SceneChangedEventArgs e) => Refresh();

    /// <summary>Realtime GI の節（FR-LGT-02）。</summary>
    public RealtimeGiViewModel RealtimeGi { get; }

    /// <summary>Active Override の節（FR-LGT-03）。</summary>
    public ActiveOverrideViewModel ActiveOverride { get; }

    /// <summary>シーンの変更と、Realtime GI と Active Override の購読を外す（窓を閉じるとき）。</summary>
    public void Dispose()
    {
        _scene.Changed -= OnSceneChanged;
        RealtimeGi.Dispose();
        ActiveOverride.Dispose();
    }

    public string Sky => "Physically Based Sky";

    public ObservableCollection<SunOption> SunOptions { get; } = [];

    public long SunSourceFileId => _scene.Environment.SunFileId;

    /// <summary>空なら None、参照先が無ければ Missing、あればその GameObject の名前。</summary>
    public string SunSourceText
    {
        get
        {
            var id = _scene.Environment.SunFileId;
            if (id == 0)
            {
                return NoneText;
            }
            return SunOptions.FirstOrDefault(o => o.FileId == id)?.Name ?? MissingText;
        }
    }

    public float EnvironmentIntensity => _scene.Environment.AmbientIntensity;

    public float ReflectionIntensity => _scene.Environment.ReflectionIntensity;

    public void SetSunSource(long fileId) => Edit("Sun Source", e => e with { SunFileId = fileId });

    public void SetEnvironmentIntensity(float value) => Edit("Environment Intensity", e => e with { AmbientIntensity = value });

    public void SetReflectionIntensity(float value) => Edit("Reflection Intensity", e => e with { ReflectionIntensity = value });

    private void Edit(string name, Func<EnvironmentSettings, EnvironmentSettings> change)
    {
        var before = _scene.Environment;
        var after = change(before).Clamped();
        if (after != before)
        {
            _undo.Execute(new EnvironmentCommand(_scene, name, before, after));
        }
    }

    private void Refresh()
    {
        SunOptions.Clear();
        foreach (var entity in _scene.Entities())
        {
            if (entity.FindComponent("Light")?.Get("type")?.ToString() is "1" or "Directional")
            {
                var name = entity.FindComponent(EntityInfoView.TypeName) is { } info ? new EntityInfoView(info).Name : "";
                SunOptions.Add(new SunOption(entity.Id.LowBits(), name));
            }
        }
        OnPropertyChanged(nameof(SunSourceFileId));
        OnPropertyChanged(nameof(SunSourceText));
        OnPropertyChanged(nameof(EnvironmentIntensity));
        OnPropertyChanged(nameof(ReflectionIntensity));
    }

    [EditorCommand("Lighting.Environment")]
    private sealed class EnvironmentCommand(SceneDocument scene, string name, EnvironmentSettings before, EnvironmentSettings after) : IUndoableCommand
    {
        public string Name => name;

        public void Do() => scene.SetEnvironment(after);

        public void Undo() => scene.SetEnvironment(before);
    }
}
