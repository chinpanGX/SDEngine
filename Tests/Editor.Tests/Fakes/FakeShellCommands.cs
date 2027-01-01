using System.Windows.Input;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Shell;

namespace SDEngine.Editor.Tests.Fakes;

/// <summary>メニューの行き先の偽物。呼ばれたコマンドの名前を <see cref="Calls"/> に順に足す。</summary>
public sealed class FakeShellCommands : IShellCommands
{
    public FakeShellCommands()
    {
        NewScene = Make("NewScene");
        OpenScene = Make("OpenScene");
        Save = Make("Save");
        SaveAs = Make("SaveAs");
        Exit = Make("Exit");
        Undo = Make("Undo");
        Redo = Make("Redo");
        Duplicate = Make("Duplicate");
        Delete = Make("Delete");
        Rename = Make("Rename");
        ClearAllPlayerPrefs = Make("ClearAllPlayerPrefs");
        OpenRenderingDebugger = Make("OpenRenderingDebugger");
        About = Make("About");
    }

    /// <summary>Window メニューに並べる登録済みパネルの見本。RenderingDebugger は専用のコマンドにつながる。</summary>
    public static IReadOnlyList<PanelRegistration> SamplePanels { get; } =
    [
        new("PanelA", "Panel A", typeof(object)),
        new("PanelB", "Panel B", typeof(object)),
        new("RenderingDebugger", "Rendering Debugger", typeof(object)),
    ];

    public List<string> Calls { get; } = [];

    /// <summary>メニューの順に、つながるはずのコマンド。</summary>
    public IReadOnlyList<string> ExpectedCalls { get; } =
        ["NewScene", "OpenScene", "Save", "SaveAs", "Exit", "Undo", "Redo", "Duplicate", "Delete", "Rename", "ClearAllPlayerPrefs",
         "CreateAsset:Scene", "CreateAsset:VolumeProfile", "CreateAsset:Material", "CreateAsset:ScriptComponent", "CreateAsset:ScriptSystem", "CreateAsset:InputManager", "CreateAsset:PhysicsManager", "CreateAsset:PhysicsMaterial", "CreateAsset:AnimatorController", "CreateAsset:AvatarMask", "CreateAsset:AudioMixer", "CreateAsset:ProjectSettings", "CreateAsset:EditorBuildSettings",
         "OpenPanel:PanelA", "OpenPanel:PanelB", "OpenRenderingDebugger", "About"];

    public ICommand NewScene { get; }

    public ICommand OpenScene { get; }

    public ICommand Save { get; }

    public ICommand SaveAs { get; }

    public ICommand Exit { get; }

    public ICommand Undo { get; }

    public ICommand Redo { get; }

    public ICommand Duplicate { get; }

    public ICommand Delete { get; }

    public ICommand Rename { get; }

    public ICommand ClearAllPlayerPrefs { get; }

    public ICommand OpenRenderingDebugger { get; }

    public ICommand About { get; }

    public ICommand OpenPanel(string panelId)
    {
        return Make($"OpenPanel:{panelId}");
    }

    public ICommand CreateAsset(AssetKind kind)
    {
        return Make($"CreateAsset:{kind}");
    }

    private RelayCommand Make(string name)
    {
        return new RelayCommand(() => Calls.Add(name));
    }
}
