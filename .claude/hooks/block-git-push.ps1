# PreToolUse hook: block git push from Bash / PowerShell tools.
# The deny rules in settings.json match only "git push*" at the start of the command,
# so this hook also catches forms like "cd x && git push" or "git -c k=v push".
# "git commit -m 'push ...'" is not matched, because push must be the subcommand.
$ErrorActionPreference = 'Stop'
$raw = [Console]::In.ReadToEnd()
if ([string]::IsNullOrWhiteSpace($raw)) { exit 0 }
$data = $raw | ConvertFrom-Json
$command = $data.tool_input.command
if ($command -and ($command -match '\bgit(\s+-[Cc]\s+\S+|\s+--?\S+)*\s+push\b')) {
    [Console]::Error.WriteLine('git push is not allowed from Claude Code in this repository. Ask the user to push.')
    exit 2
}
exit 0
