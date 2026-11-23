using System.Windows.Input;
using SDEngine.Editor.Core.Shell;
using Xunit;

namespace SDEngine.Editor.Tests.Shell;

// FR-EDT-05: あとから行き先を決める ICommand
public sealed class ForwardingCommandTests
{
    private sealed class FakeCommand : ICommand
    {
        public bool Enabled { get; set; }

        public int Executed { get; private set; }

        public event EventHandler? CanExecuteChanged;

        public bool CanExecute(object? parameter) => Enabled;

        public void Execute(object? parameter) => Executed++;

        public void Raise() => CanExecuteChanged?.Invoke(this, EventArgs.Empty);
    }

    [Fact]
    public void BeforeSetTargetItCannotExecuteAndExecuteDoesNothing()
    {
        var command = new ForwardingCommand();
        Assert.False(command.CanExecute(null));
        command.Execute(null);
    }

    [Fact]
    public void AfterSetTargetItFollowsTheTarget()
    {
        var command = new ForwardingCommand();
        var target = new FakeCommand { Enabled = true };
        command.SetTarget(target);
        Assert.True(command.CanExecute(null));
        target.Enabled = false;
        Assert.False(command.CanExecute(null));
        target.Enabled = true;
        command.Execute(null);
        Assert.Equal(1, target.Executed);
    }

    [Fact]
    public void CanExecuteChangedIsRaisedOnSetTargetAndRelayedFromTheTarget()
    {
        var command = new ForwardingCommand();
        var target = new FakeCommand();
        var raised = 0;
        command.CanExecuteChanged += (_, _) => raised++;
        command.SetTarget(target);
        Assert.Equal(1, raised);
        target.Raise();
        Assert.Equal(2, raised);
    }
}
