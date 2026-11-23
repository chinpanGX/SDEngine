using System.Windows.Input;

namespace SDEngine.Editor.Core.Shell;

/// <summary>あとから行き先（<see cref="SetTarget"/>）を決める <see cref="ICommand"/>。決めるまでは使えない。行き先の使えるかどうかの変化も伝える。</summary>
public sealed class ForwardingCommand : ICommand
{
    private ICommand? _target;

    public event EventHandler? CanExecuteChanged;

    public void SetTarget(ICommand target)
    {
        ArgumentNullException.ThrowIfNull(target);
        _target = target;
        target.CanExecuteChanged += (_, _) => CanExecuteChanged?.Invoke(this, EventArgs.Empty);
        CanExecuteChanged?.Invoke(this, EventArgs.Empty);
    }

    public bool CanExecute(object? parameter)
    {
        return _target?.CanExecute(parameter) ?? false;
    }

    public void Execute(object? parameter)
    {
        _target?.Execute(parameter);
    }
}
