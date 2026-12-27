using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.PhysicsMaterial;

/// <summary>
/// Physics Material の Inspector。編集は Undo のコマンドで行う（1 回の変更が Undo 1 回）。
/// 範囲の外の値は収めてから入れる。数でない値と、選択肢に無い混ぜ方は受けない。
/// </summary>
public sealed class PhysicsMaterialInspectorViewModel : ObservableObject, IDisposable
{
    private readonly UndoStack _undo;

    public PhysicsMaterialInspectorViewModel(PhysicsMaterialDocument document, UndoStack undo)
    {
        Document = document;
        _undo = undo;
        Document.Changed += OnDocumentChanged;
        Document.DirtyChanged += OnDirtyChanged;
    }

    public PhysicsMaterialDocument Document { get; }

    /// <summary>見出しの文字（ファイル名。未保存のとき *）。</summary>
    public string Title => Document.DisplayName;

    public float DynamicFriction
    {
        get => Document.Data.DynamicFriction;
        set => Set(nameof(DynamicFriction), "Change Dynamic Friction", float.IsFinite(value), data => data with { DynamicFriction = value });
    }

    public float StaticFriction
    {
        get => Document.Data.StaticFriction;
        set => Set(nameof(StaticFriction), "Change Static Friction", float.IsFinite(value), data => data with { StaticFriction = value });
    }

    public float Bounciness
    {
        get => Document.Data.Bounciness;
        set => Set(nameof(Bounciness), "Change Bounciness", float.IsFinite(value), data => data with { Bounciness = value });
    }

    /// <summary><see cref="CombineOptions"/> の添字。</summary>
    public int FrictionCombine
    {
        get => Document.Data.FrictionCombine;
        set => Set(nameof(FrictionCombine), "Change Friction Combine", IsCombine(value), data => data with { FrictionCombine = value });
    }

    /// <summary><see cref="CombineOptions"/> の添字。</summary>
    public int BounceCombine
    {
        get => Document.Data.BounceCombine;
        set => Set(nameof(BounceCombine), "Change Bounce Combine", IsCombine(value), data => data with { BounceCombine = value });
    }

    public IReadOnlyList<string> CombineOptions => PhysicsMaterialOptions.Combines;

    private static bool IsCombine(int value)
    {
        return value >= 0 && value < PhysicsMaterialOptions.Combines.Count;
    }

    private void Set(string property, string name, bool accepted, Func<PhysicsMaterialData, PhysicsMaterialData> change)
    {
        if (accepted && change(Document.Data).Clamp() is var next && next != Document.Data)
        {
            _undo.Execute(PhysicsMaterialCommands.Set(Document, name, _ => next));
            return;
        }
        // 受けなかった値と、収めたら今と同じになった値を、欄から消す。
        OnPropertyChanged(property);
    }

    private void OnDocumentChanged(object? sender, EventArgs e)
    {
        OnPropertyChanged(nameof(DynamicFriction));
        OnPropertyChanged(nameof(StaticFriction));
        OnPropertyChanged(nameof(Bounciness));
        OnPropertyChanged(nameof(FrictionCombine));
        OnPropertyChanged(nameof(BounceCombine));
        OnPropertyChanged(nameof(Title));
    }

    private void OnDirtyChanged(object? sender, EventArgs e)
    {
        OnPropertyChanged(nameof(Title));
    }

    public void Dispose()
    {
        Document.Changed -= OnDocumentChanged;
        Document.DirtyChanged -= OnDirtyChanged;
    }
}
