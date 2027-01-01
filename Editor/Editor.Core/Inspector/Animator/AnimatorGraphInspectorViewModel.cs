using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.Animator;

/// <summary>
/// Animator の図で選んだものの Inspector の、共通の部分。文書が変わるたびに表示を読み直し、編集は 1 回を Undo 1 回で積む。
/// 対象が文書から消えたあとは、表示も文書も変えない。UI スレッドだけで使う。
/// </summary>
public abstract class AnimatorGraphInspectorViewModel : ObservableObject, IDisposable
{
    /// <summary>ファイルの値が指すものが、Controller に無いときの印。</summary>
    internal const string MissingMark = "（無い）";

    /// <summary>空の Motion とパラメータの表示。</summary>
    internal const string None = "None";

    // .vrma は、アセットの主なものを GUID だけで指す。
    private const int AssetReferenceType = 3;

    private readonly UndoStack _undo;
    private string _message = string.Empty;
    private bool _isRefreshing;
    private bool _isDisposed;

    protected AnimatorGraphInspectorViewModel(AnimatorControllerDocument document, UndoStack undo)
    {
        Document = document;
        _undo = undo;
        document.Changed += OnDocumentChanged;
    }

    protected AnimatorControllerDocument Document { get; }

    /// <summary>断った理由。次に成功した操作で空に戻る。</summary>
    public string Message
    {
        get => _message;
        private set => SetProperty(ref _message, value);
    }

    protected bool IsRefreshing => _isRefreshing;

    /// <summary>対象が文書にあるか。</summary>
    protected abstract bool HasTarget { get; }

    /// <summary>文書の購読を外す。2 回呼んでもよい。</summary>
    public virtual void Dispose()
    {
        _isDisposed = true;
        Document.Changed -= OnDocumentChanged;
        GC.SuppressFinalize(this);
    }

    /// <summary>対象の表示を読み直す。対象が無ければ、前の値のまま残す。</summary>
    internal void Reload()
    {
        if (_isDisposed || !HasTarget)
        {
            return;
        }
        _isRefreshing = true;
        try
        {
            Refresh();
        }
        finally
        {
            _isRefreshing = false;
        }
    }

    /// <summary>
    /// 断られたら <see cref="Message"/> に文を入れる。値と履歴は変わらない。
    /// 読み直しの途中では、何もしない。選択肢を入れ替えると、ComboBox が選択を書き戻すため。
    /// </summary>
    protected void Edit(string name, Func<AnimatorControllerData, AnimatorControllerData> change)
    {
        if (_isDisposed || _isRefreshing || !HasTarget)
        {
            return;
        }
        try
        {
            _undo.Execute(AnimatorControllerCommands.Set(Document, name, change));
        }
        catch (AnimatorControllerEditException exception)
        {
            Message = exception.Message;
            return;
        }
        Message = string.Empty;
    }

    /// <summary>文書の値を写す。<see cref="HasTarget"/> が真のときだけ呼ばれる。</summary>
    protected abstract void Refresh();

    /// <summary>
    /// 選択肢を入れ替える。真を返したら、呼ぶ側は、選択肢の通知のあいだ、添字を -1 にする。
    /// 選んでいた文字が消えると、ComboBox は選択を外す途中で添字を読み直す。そこで新しい添字を返すと、閉じた欄が空のまま残るため。
    /// </summary>
    /// <returns>中身が同じなら偽。同じ選択肢を入れ直すと、ComboBox の選択が外れるため。</returns>
    internal static bool Replace(ref IReadOnlyList<string> options, IReadOnlyList<string> value)
    {
        if (options.SequenceEqual(value))
        {
            return false;
        }
        options = value;
        return true;
    }

    internal static bool AcceptsMotion(AssetDragData? data)
    {
        return data is { IsSubAsset: false } && data.Accepts(AssetTypeResolver.AnimationClip);
    }

    internal static AnimatorMotionReference? ToMotion(AssetDragData? data)
    {
        return data is null ? null : new AnimatorMotionReference(data.FileId, data.Guid.ToString(), AssetReferenceType);
    }

    /// <summary>Motion の表示の名前。空なら None。木なら木の名前。引けなければ Missing。</summary>
    /// <param name="assets">null のときは、名前の代わりに GUID を出す。</param>
    internal static string MotionNameOf(AnimatorControllerData data, AssetReferenceCatalog? assets, AnimatorMotionReference? motion)
    {
        if (motion is null)
        {
            return None;
        }
        if (BlendTreeEdit.TreeOf(data, motion) is { } tree)
        {
            return tree.Name;
        }
        if (assets is null && motion.Guid.Length > 0)
        {
            return motion.Guid;
        }
        return assets?.FindName(new JsonObject { ["guid"] = motion.Guid, ["fileID"] = motion.FileId }) ?? "Missing";
    }

    // C# の event は、通知の途中で購読を外しても、その通知では呼ばれる。
    private void OnDocumentChanged(object? sender, EventArgs e)
    {
        Reload();
    }
}
