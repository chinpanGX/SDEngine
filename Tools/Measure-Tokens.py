"""Claude Code の会話の記録から、トークンの使い方を集計する。

使い方: python Tools/Measure-Tokens.py [--since 2026-12-01] [--top 20] [--dir <記録のフォルダ>]
記録は ~/.claude/projects/C--Work-SDEngine/ にある（会話の *.jsonl と、サブエージェントの subagents/**/agent-*.jsonl）。
出力は Markdown で標準出力に出す。

集計すること:
- 役（進める役、要件の担当、下調べ、実装、直し、動作検証、レビュー、そのほか）とモデルごとの、起動数、API の呼び出し数、トークン
- 起動 1 回あたりの最初の文脈（システムプロンプト、CLAUDE.md、フックの注入）の大きさ
- ツールごとの出力の文字数と、その出力が後の呼び出しで読み直される量（文字数 × 後に続く呼び出しの数）
- 読み直しの多い、大きな出力のツール呼び出しの上位
- 同じ起動の中で同じファイルを何度も Read している所
"""
import argparse
import collections
import glob
import json
import os
import re
import sys

ROLE_PATTERNS = [
    ('担当', re.compile(r'担当|owner', re.I)),
    ('直し', re.compile(r'直し|修正|fix', re.I)),
    ('検証', re.compile(r'検証|verif', re.I)),
    ('レビュー', re.compile(r'レビュー|review', re.I)),
    ('下調べ', re.compile(r'下調べ|brief', re.I)),
    ('実装', re.compile(r'実装|impl', re.I)),
]


# コマンドの種類（入力の先頭 120 文字に含まれる語で分ける。前にあるものを優先する）
CMD_KINDS = ['Run-Tests', 'Test-Images', 'sd.ps1', 'msbuild', 'Runtime.Tests', 'dotnet test', 'dotnet build',
             'Test-CodeStyle', 'Format-Changed', 'Set-PlanStatus', 'Get-Plan', 'git diff', 'git log', 'git show',
             'git status', 'git commit', 'git ', 'rg ', 'grep', 'sed ', 'cat ', 'Get-Content', 'Select-String']


def role_of(meta):
    agent_type = meta.get('agentType') or ''
    if agent_type.startswith('sd-'):
        return agent_type
    desc = meta.get('description') or ''
    for name, pattern in ROLE_PATTERNS:
        if pattern.search(desc):
            return name
    return 'そのほか'


def read_lines(path):
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            try:
                yield json.loads(line)
            except json.JSONDecodeError:
                continue


def result_chars(content):
    if isinstance(content, str):
        return len(content)
    if isinstance(content, list):
        return sum(len(c.get('text', '')) for c in content if isinstance(c, dict))
    return 0


class Transcript:
    """1 つの記録（進める役の会話か、サブエージェント 1 回の起動）の集計。"""

    def __init__(self, path, role, model_hint, since):
        self.path = path
        self.role = role
        self.calls = {}  # message.id -> usage（同じ id の行は usage が同じなので後の行で上書き）
        self.models = collections.Counter()
        self.tool_uses = {}  # tool_use の id -> (ツール名, 入力の要約, 何番目の呼び出しの後か)
        self.results = []  # (ツール名, 入力の要約, 文字数, 何番目の呼び出しの後か)
        self.reads = collections.Counter()
        self.first_context = None
        self.in_range = since is None
        for rec in read_lines(path):
            ts = rec.get('timestamp') or ''
            if since and ts and ts >= since:
                self.in_range = True
            msg = rec.get('message') or {}
            if rec.get('type') == 'assistant' and isinstance(msg, dict) and msg.get('usage'):
                mid = msg.get('id') or id(rec)
                usage = msg['usage']
                if mid not in self.calls:
                    self.models[msg.get('model') or model_hint or '?'] += 1
                    if self.first_context is None:
                        self.first_context = (usage.get('input_tokens', 0)
                                              + usage.get('cache_creation_input_tokens', 0)
                                              + usage.get('cache_read_input_tokens', 0))
                self.calls[mid] = usage
                for block in msg.get('content') or []:
                    if isinstance(block, dict) and block.get('type') == 'tool_use':
                        inp = block.get('input') or {}
                        name = block.get('name', '?')
                        summary = inp.get('file_path') or inp.get('command') or inp.get('pattern') or inp.get('description') or ''
                        if name == 'Read' and inp.get('file_path'):
                            key = (inp['file_path'], inp.get('offset'), inp.get('limit'))
                            self.reads[key] += 1
                        self.tool_uses[block.get('id')] = (name, str(summary)[:120])
            elif rec.get('type') == 'user' and isinstance(msg, dict):
                content = msg.get('content')
                if isinstance(content, list):
                    for block in content:
                        if isinstance(block, dict) and block.get('type') == 'tool_result':
                            name, summary = self.tool_uses.get(block.get('tool_use_id'), ('?', ''))
                            self.results.append((name, summary, result_chars(block.get('content')), len(self.calls)))

    def totals(self):
        t = collections.Counter()
        for u in self.calls.values():
            t['input'] += u.get('input_tokens', 0)
            t['cache_write'] += u.get('cache_creation_input_tokens', 0)
            t['cache_read'] += u.get('cache_read_input_tokens', 0)
            t['output'] += u.get('output_tokens', 0)
        t['calls'] = len(self.calls)
        return t

    def model(self):
        return self.models.most_common(1)[0][0] if self.models else '?'


def fmt(n):
    if n >= 1_000_000:
        return f'{n / 1_000_000:.1f}M'
    if n >= 1_000:
        return f'{n / 1_000:.0f}k'
    return str(n)


def main():
    default_dir = os.path.join(os.path.expanduser('~'), '.claude', 'projects', 'C--Work-SDEngine')
    ap = argparse.ArgumentParser()
    ap.add_argument('--dir', default=default_dir)
    ap.add_argument('--since', help='この日時（ISO 8601、例 2026-12-01）以降の記録だけを集計する')
    ap.add_argument('--top', type=int, default=20)
    args = ap.parse_args()
    sys.stdout.reconfigure(encoding='utf-8')

    transcripts = []
    for path in glob.glob(os.path.join(args.dir, '*.jsonl')):
        transcripts.append(Transcript(path, '進める役', None, args.since))
    for path in glob.glob(os.path.join(args.dir, '*', 'subagents', '**', 'agent-*.jsonl'), recursive=True):
        meta_path = path[:-len('.jsonl')] + '.meta.json'
        meta = {}
        if os.path.exists(meta_path):
            with open(meta_path, encoding='utf-8') as f:
                meta = json.load(f)
        transcripts.append(Transcript(path, role_of(meta), meta.get('model'), args.since))
    transcripts = [t for t in transcripts if t.in_range and t.calls]

    print(f'# トークンの集計（記録 {len(transcripts)} 本' + (f'、{args.since} 以降' if args.since else '') + '）\n')
    print('トークンの列: cache_read は読み直し（安い）、cache_write はキャッシュへの書き込み（高い）、output は出力。\n')

    # 役とモデルごと
    by_role = collections.defaultdict(collections.Counter)
    first_ctx = collections.defaultdict(list)
    for t in transcripts:
        key = (t.role, t.model())
        by_role[key] += t.totals()
        by_role[key]['runs'] += 1
        if t.first_context:
            first_ctx[key].append(t.first_context)
    print('## 役とモデルごと\n')
    print('| 役 | モデル | 起動 | 呼び出し | 呼び出し/起動 | cache_read | cache_write | output | 最初の文脈の平均 |')
    print('|---|---|---|---|---|---|---|---|---|')
    for (role, model), c in sorted(by_role.items(), key=lambda kv: -kv[1]['cache_read']):
        avg_first = sum(first_ctx[(role, model)]) // max(1, len(first_ctx[(role, model)]))
        print(f"| {role} | {model} | {c['runs']} | {c['calls']} | {c['calls'] / max(1, c['runs']):.0f} | "
              f"{fmt(c['cache_read'])} | {fmt(c['cache_write'])} | {fmt(c['output'])} | {fmt(avg_first)} |")

    # ツールごと
    by_tool = collections.defaultdict(collections.Counter)
    heavy = []
    for t in transcripts:
        n_calls = len(t.calls)
        for name, summary, chars, at in t.results:
            carry = chars * max(0, n_calls - at)
            by_tool[name]['count'] += 1
            by_tool[name]['chars'] += chars
            by_tool[name]['carry'] += carry
            heavy.append((carry, chars, t.role, name, summary))
    print('\n## ツールごと（出力の文字数と、後の呼び出しで読み直される量）\n')
    print('| ツール | 呼び出し | 出力の文字数 | 1 回の平均 | 読み直し（文字 × 呼び出し） |')
    print('|---|---|---|---|---|')
    for name, c in sorted(by_tool.items(), key=lambda kv: -kv[1]['carry'])[:args.top]:
        print(f"| {name} | {c['count']} | {fmt(c['chars'])} | {fmt(c['chars'] // max(1, c['count']))} | {fmt(c['carry'])} |")

    # 起動のたびに入る最初の文脈が、全体の読み込みに占める割合
    total_in = sum(t.totals()['cache_read'] + t.totals()['cache_write'] for t in transcripts)
    base_in = sum((t.first_context or 0) * len(t.calls) for t in transcripts)
    print(f'\n最初の文脈 × 呼び出しの数: {fmt(base_in)}（読み込み全体 {fmt(total_in)} の {100 * base_in / max(1, total_in):.0f}%）')

    # Bash と PowerShell のコマンドの種類ごと
    by_cmd = collections.defaultdict(collections.Counter)
    for carry, chars, role, name, summary in heavy:
        if name in ('Bash', 'PowerShell'):
            kind = next((k for k in CMD_KINDS if k in summary), 'そのほか')
            by_cmd[kind]['count'] += 1
            by_cmd[kind]['chars'] += chars
            by_cmd[kind]['carry'] += carry
    print('\n## Bash と PowerShell のコマンドの種類ごと\n')
    print('| 種類 | 呼び出し | 出力の文字数 | 1 回の平均 | 読み直し |')
    print('|---|---|---|---|---|')
    for kind, c in sorted(by_cmd.items(), key=lambda kv: -kv[1]['carry']):
        print(f"| {kind} | {c['count']} | {fmt(c['chars'])} | {fmt(c['chars'] // max(1, c['count']))} | {fmt(c['carry'])} |")

    print(f'\n## 読み直しの多いツールの出力（上位 {args.top}）\n')
    print('| 読み直し | 文字数 | 役 | ツール | 入力 |')
    print('|---|---|---|---|---|')
    for carry, chars, role, name, summary in sorted(heavy, reverse=True)[:args.top]:
        s = summary.replace('|', '\\|').replace('\n', ' ')
        print(f'| {fmt(carry)} | {fmt(chars)} | {role} | {name} | `{s}` |')

    # 同じファイルの読み直し
    repeats = collections.Counter()
    repeat_files = collections.Counter()
    for t in transcripts:
        for (path, _, _), n in t.reads.items():
            if n > 1:
                repeats[t.role] += n - 1
                repeat_files[os.path.basename(path)] += n - 1
    print('\n## 同じ起動の中で同じ範囲を 2 回以上 Read した回数\n')
    print('役ごと: ' + '、'.join(f'{r} {n}' for r, n in repeats.most_common()))
    print('\nファイルごと（上位）: ' + '、'.join(f'{f} {n}' for f, n in repeat_files.most_common(args.top)))


if __name__ == '__main__':
    main()
