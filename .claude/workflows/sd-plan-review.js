export const meta = {
  name: 'sd-plan-review',
  description: 'SDEngine の作業の計画を egm のレビュー役でレビューし、指摘を直してレビューし直すループを回す（D-PH-87）',
  whenToUse: '/run-plan の進める役が、次に実装する要件のうち、計画のレビューが済んでいないものについて呼ぶ。args: { plans: [Get-PlanReview.ps1 の「要レビュー」の行] }',
  phases: [
    { title: 'レビュー', detail: 'egm-implementation-readiness、egm-codebase-details、egm-style（Opus、medium）' },
    { title: '直し', detail: '計画の直し役（sd-plan-fixer。Opus）' },
    { title: '記録', detail: '計画のレビューの行とコミット（Haiku）' },
  ],
}

// 返り値は 1 要件 1 行: `<ID> | <結果> | <回数> | <要約>`
// 結果: 済み / 残った（最後の直しで、直し役が直さなかった重い指摘が残った）/ 中断（サブエージェントが返事を返さなかった）

const FINDINGS_SCHEMA = {
  type: 'object', additionalProperties: false, required: ['findings'],
  properties: {
    findings: {
      type: 'array',
      items: {
        type: 'object', additionalProperties: false,
        required: ['severity', 'line', 'aspect', 'summary', 'rationale'],
        properties: {
          severity: { type: 'string', enum: ['Blocker', 'Major', 'Nit'] },
          line: { type: 'integer' },
          aspect: { type: 'string' },
          summary: { type: 'string' },
          rationale: { type: 'string' },
        },
      },
    },
  },
}
const FIX_SCHEMA = {
  type: 'object', additionalProperties: false, required: ['results', 'summary'],
  properties: {
    results: {
      type: 'array',
      items: {
        type: 'object', additionalProperties: false, required: ['index', 'action', 'detail'],
        properties: {
          index: { type: 'integer' },
          action: { type: 'string', enum: ['直した', '確認したいこと', '反論'] },
          detail: { type: 'string' },
        },
      },
    },
    summary: { type: 'string' },
  },
}
const OPS_SCHEMA = {
  type: 'object', additionalProperties: false, required: ['ok', 'value', 'error'],
  properties: { ok: { type: 'boolean' }, value: { type: 'string' }, error: { type: 'string' } },
}

// args.plans は Get-PlanReview.ps1 の「要レビュー <ID> <work からの相対パス>」の行をそのまま並べたもの。
// パスを探すためだけにサブエージェントを起こさないよう、進める役からパスを受け取る
const A = args || {}
const PLANS = (Array.isArray(A.plans) ? A.plans : String(A.plans || '').split('\n'))
  .map(s => s.trim().replace(/^要レビュー\s+/, '')).filter(Boolean)
  .map(s => { const m = s.match(/^(\S+)\s+(.+\.md)$/); return m ? { id: m[1], rel: m[2] } : null })
if (!PLANS.length || PLANS.some(p => !p)) return 'ERROR | 引数が足りない | 0 | args.plans に「<ID> <work からの相対パス>」の行が要る'

// レビューは最大 2 回（最初と再レビュー 1 回）。最後の直しはレビューしない。
// 直すたびにレビューすると、新しい重い指摘が出続けて、どの計画も済みにならないため
const MAX_REVIEWS = 2
// 全部を同時に始めると、1 件も終わらないうちに 5 時間の上限に当たる
const MAX_PARALLEL_PLANS = 2
const ROOT = 'C:\\Work\\SDEngine'
// egm-style は、egm の英語の基準ではなく、利用者の出力スタイルと同じ決まり（style.md）で文体を見る。
// 文体の指摘は直しても減らないので、gate を付けず、最初の 1 回だけ動かして合否に使わない
const IMPL_STANDARD = 'Standards: egm の implementation-readiness-standard。' +
  '`~/.claude/plugins/cache/aitools/egm/*/resources/document_standards/implementation-readiness-standard.md` を Glob で探して読む。'
const REVIEWERS = [
  { type: 'egm:egm-implementation-readiness', standard: IMPL_STANDARD, context: 'design.md', gate: true },
  { type: 'egm:egm-codebase-details', standard: IMPL_STANDARD, context: 'design.md', gate: true },
  { type: 'egm:egm-style', standard: `Standards: ${ROOT}\\.claude\\review\\style.md（Mode: REVIEW）。`, context: 'style.md' },
]

const oneLine = s => String(s || '').replace(/\s*\n\s*/g, ' ').replace(/\|/g, '／').trim()
const fmt = (f, i) => `${i + 1}. [${f.severity}] ${f.line} 行目（${f.aspect}）${f.summary}（理由: ${f.rationale}）`

function reviewPrompt(id, path, contested, rv) {
  return [
    `TargetFile: ${path}（full file）`,
    `要件 ID: ${id}`,
    rv.standard,
    `GoldfishContext: ${ROOT}\\.claude\\review\\${rv.context}（SDEngine の観点。基準に足す）、` +
      `${ROOT}\\work\\実装計画\\README.md の「詳細」の決まり、TargetFile がリンクする仕様書のその要件の節。`,
    '指摘は日本語で書く。aspect には、当たった観点の見出し（基準のファイルの見出しか、egm の基準の項目）を書く。',
    '重さは Blocker（このままでは実装者が誤った物を作るか、決めごとを任される）、Major（漏れや曖昧さで、実装の質が下がる）、Nit（書き方）。',
    ...(contested.length ? ['', '前の回に、計画の直し役が次の指摘に反論した。理由に納得できなければ、同じ指摘を根拠を足して出す:', ...contested] : []),
  ].join('\n')
}

async function ops(label, steps, want) {
  const r = await agent(`手順:\n${steps}\n\nvalue に返すもの: ${want}`,
    { agentType: 'sd-ops', schema: OPS_SCHEMA, phase: '記録', label: `ops:${label}` })
  if (!r) throw new Error(`中断: 操作（${label}）のサブエージェントが返事を返さなかった`)
  if (!r.ok) throw new Error(`中断: 操作（${label}）が失敗した: ${r.error}`)
  return r.value.trim()
}

const record = (id, result, note) => ops(`record:${id}`,
  `次の 1 行を、そのまま実行する:\npwsh -NoProfile -File ${ROOT}\\Tools\\Docs\\Set-PlanReview.ps1 -Id ${id} -Result ${result} -Note "${oneLine(note).replace(/"/g, "'")}"`,
  '出力の 1 行')

async function reviewOne({ id, rel }) {
  const path = [`${ROOT}\\work\\${rel.replace(/\//g, '\\')}`]
  const fixedLog = []
  let contested = []
  let questions = 0
  let reviewers = REVIEWERS
  for (let round = 0; ; round++) {
    const rs = await parallel(reviewers.map(rv => () => agent(reviewPrompt(id, path[0], contested, rv),
      { agentType: rv.type, schema: FINDINGS_SCHEMA, phase: 'レビュー', label: `${rv.type.split('-').pop()}:${id}${round ? ` ${round + 1} 回目` : ''}`, model: 'opus', effort: 'medium' })))
    if (rs.some(r => !r)) return `${id} | 中断 | ${round + 1} | レビュー役が返事を返さなかった`
    const isHeavy = f => f.severity !== 'Nit'
    const heavy = rs.flatMap((r, i) => r.findings.filter(isHeavy).map(f => ({ ...f, gate: !!reviewers[i].gate })))
    // 重い指摘を出さなかったレビュー役は、次の回に動かさない。計画を読み直すたびに、使用量が増えるため
    reviewers = reviewers.filter((rv, i) => rv.gate && rs[i].findings.some(isHeavy))
    const lastFix = !reviewers.length || round + 1 >= MAX_REVIEWS
    if (!heavy.length) {
      await record(id, '済み', [`レビュー ${round + 1} 回。`, ...fixedLog].join(' '))
      return `${id} | 済み | ${round + 1} | 直した ${fixedLog.length} 件${questions ? `、確認したいこと ${questions} 件` : ''}`
    }
    const fx = await agent(
      `要件 ID: ${id}\n作業の計画: ${path[0]}\n\n指摘（Blocker と Major）:\n${heavy.map(fmt).join('\n')}` +
      (contested.length ? `\n\n前の回の反論:\n${contested.join('\n')}` : '') +
      (lastFix ? '\n\nこの直しのあとは、レビューしない。直した所が仕様書と合うかを、自分で読んで確かめてから返す。' : ''),
      { agentType: 'sd-plan-fixer', schema: FIX_SCHEMA, phase: '直し', label: `fix:${id} ${round + 1} 回目` })
    if (!fx) return `${id} | 中断 | ${round + 1} | 計画の直し役が返事を返さなかった`
    const byIndex = i => heavy[i - 1] ? heavy[i - 1].summary : `指摘 ${i}`
    fx.results.filter(x => x.action === '直した').forEach(x => fixedLog.push(`直した: ${oneLine(byIndex(x.index))}。`))
    questions += fx.results.filter(x => x.action === '確認したいこと').length
    if (lastFix) {
      const handled = new Set(fx.results.filter(x => x.action !== '反論').map(x => x.index))
      const left = heavy.filter((f, i) => f.gate && !handled.has(i + 1))
      if (left.length) {
        await record(id, '残った', [`レビュー ${round + 1} 回。直し役が直さなかった重い指摘が残った。`, ...left.map(fmt)].join(' '))
        return `${id} | 残った | ${round + 1} | 重い指摘 ${left.length} 件: ${oneLine(left.map(f => f.summary).join('。'))}`
      }
      await record(id, '済み', [`レビュー ${round + 1} 回。最後の直しはレビューしていない。`, ...fixedLog].join(' '))
      return `${id} | 済み | ${round + 1} | 直した ${fixedLog.length} 件${questions ? `、確認したいこと ${questions} 件` : ''}。最後の直しはレビューしていない`
    }
    // 次の回に egm-style は動かないので、文体への反論は渡さない
    contested = fx.results.filter(x => x.action === '反論' && heavy[x.index - 1]?.gate).map(x => `- ${oneLine(byIndex(x.index))}: ${oneLine(x.detail)}`)
  }
}

const out = []
let next = 0
await parallel(Array.from({ length: MAX_PARALLEL_PLANS }, () => async () => {
  while (next < PLANS.length) {
    const i = next++
    out[i] = await reviewOne(PLANS[i]).catch(e => `${PLANS[i].id} | 中断 | 0 | ${oneLine(e.message)}`)
  }
}))
const lines = PLANS.map((p, i) => out[i] || `${p.id} | 中断 | 0 | 返事が無い`)
lines.forEach(l => log(l))
return lines.join('\n')
