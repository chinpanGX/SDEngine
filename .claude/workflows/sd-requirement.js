export const meta = {
  name: 'sd-requirement',
  description: 'SDEngine の要件を、下調べ、実装、動作検証、コミット、レビューまで進め、要件ごとに 1 行を返す（D-PH-73）',
  whenToUse: '/run-plan の進める役が、要件ごと、またはまとめてレビューのときに呼ぶ。args: { ids, worktree, note }',
  phases: [
    { title: '準備', detail: '続きの判定、下調べ（Sonnet）' },
    { title: '実装', detail: '実装と直し（Fable。易の実装は Opus）' },
    { title: '検証', detail: '受け入れ条件のテスト（Haiku）' },
    { title: 'コミット', detail: '状態の欄とコミット（Haiku）' },
    { title: 'レビュー', detail: 'コードレビュー（Opus）' },
  ],
}

// 要件 1 件の流れ（旧 requirement.md。D-PH-25 を D-PH-73 で置き換え）。
// 返り値は 1 要件 1 行: `<ID> | <状態> | <コミット> | <要約>`。
// 状態: 検証済み / 実装済み・未検証 / 判断が要る / 止めた / 中断（サブエージェントが返事を返さなかった。同じ引数で起こし直す）

const OPS_SCHEMA = {
  type: 'object', additionalProperties: false, required: ['ok', 'value', 'error'],
  properties: { ok: { type: 'boolean' }, value: { type: 'string' }, error: { type: 'string' } },
}
const IMPL_SCHEMA = {
  type: 'object', additionalProperties: false,
  required: ['result', 'title', 'changedFiles', 'commands', 'failures', 'selfResolved', 'stopped'],
  properties: {
    result: { type: 'string', enum: ['完了', '一部を残した', '引き継ぎ', '止めた'] },
    title: { type: 'string' },
    changedFiles: { type: 'array', items: { type: 'string' } },
    commands: { type: 'string' },
    failures: { type: 'string' },
    selfResolved: { type: 'array', items: { type: 'string' } },
    stopped: { type: 'string' },
  },
}
const VERIFY_SCHEMA = {
  type: 'object', additionalProperties: false, required: ['results', 'summary'],
  properties: {
    results: {
      type: 'array',
      items: {
        type: 'object', additionalProperties: false, required: ['condition', 'result', 'evidence'],
        properties: {
          condition: { type: 'string' },
          result: { type: 'string', enum: ['PASS', 'FAIL', '未検証', '未承認', 'PASS（前の結果）'] },
          evidence: { type: 'string' },
        },
      },
    },
    summary: { type: 'string' },
  },
}
const REVIEW_SCHEMA = {
  type: 'object', additionalProperties: false, required: ['verdict', 'findings', 'checked'],
  properties: {
    verdict: { type: 'string', enum: ['指摘なし', '指摘あり'] },
    findings: {
      type: 'array',
      items: {
        type: 'object', additionalProperties: false,
        required: ['severity', 'file', 'line', 'summary', 'basis', 'fix'],
        properties: {
          severity: { type: 'string', enum: ['重大', '要修正', '軽微'] },
          file: { type: 'string' },
          line: { type: 'integer' },
          summary: { type: 'string' },
          basis: { type: 'string' },
          fix: { type: 'string' },
        },
      },
    },
    checked: { type: 'string' },
  },
}

const A = args || {}
const WT = A.worktree
const NOTE = (A.note || 'なし').trim()
if (!WT || !A.ids) return 'ERROR | 引数が足りない | なし | args に ids と worktree が要る'
const IDS = (Array.isArray(A.ids) ? A.ids : String(A.ids).split(',')).map(s => s.trim()).filter(Boolean)

const oneLine = s => String(s || '').replace(/\s*\n\s*/g, ' ').replace(/\|/g, '／').trim()
const line = (id, state, hash, summary) => `${id} | ${state} | ${hash || 'なし'} | ${oneLine(summary)}`
const PASSES = ['PASS', 'PASS（前の結果）']
const allPass = v => v.results.every(r => PASSES.includes(r.result))
const fmtResults = rs => rs.map(r => `- ${r.condition}: ${r.result}（${r.evidence}）`).join('\n')
const fmtFinding = f => `[${f.severity}] ${f.file}:${f.line} ${f.summary}（根拠: ${f.basis}）直し方: ${f.fix}`
const serious = r => (r?.findings || []).filter(f => f.severity !== '軽微')
const minor = r => (r?.findings || []).filter(f => f.severity === '軽微')

// ---- 操作の担当（Haiku） ----
async function ops(label, steps, want) {
  const r = await agent(
    `worktree: ${WT}\n補足（進める役）: ${NOTE}\n\n手順:\n${steps}\n\nvalue に返すもの: ${want || 'なし（空でよい）'}`,
    { agentType: 'sd-ops', schema: OPS_SCHEMA, phase: label.startsWith('commit') ? 'コミット' : '準備', label: `ops:${label}` })
  if (!r) throw new Error(`中断: 操作（${label}）のサブエージェントが返事を返さなかった`)
  if (!r.ok) throw new Error(`止めた: 操作（${label}）が失敗した: ${r.error}`)
  return r.value.trim()
}

// git の機械的な操作は Tools/Invoke-RequirementOps.ps1 にまとめてある（git の出力はスクリプトの中で受けるので、rtk のフックに縮められない）
const OPS_PS1 = `pwsh -NoProfile -File C:\\Work\\SDEngine\\Tools\\Invoke-RequirementOps.ps1 -WorkTree '${WT}'`
const run1 = cmd => `次の 1 行を、そのまま実行する:\n${OPS_PS1} ${cmd}`

// 直す前の作業ツリーのスナップショット（D-PH-30。作業ツリーは変わらない）
const snapshot = () => ops('snapshot', run1('-Action snapshot'), 'HASH= の後ろの 40 桁のハッシュだけ')

const changedSince = since => ops('changed', run1(`-Action changed -Since ${since}`), '出力のファイルの一覧（1 行 1 ファイル）')

// 状態の欄の書き換えとコミット。statuses: [{id, status, note}]
function commit(label, message, statuses, allowEmpty) {
  const st = (statuses || []).map((s, i) =>
    `${i + 1}. pwsh -NoProfile -File C:\\Work\\SDEngine\\Tools\\Docs\\Set-PlanStatus.ps1 -Root ${WT} -Id ${s.id} -Status ${s.status}` +
    (s.note ? ` -Note "${oneLine(s.note).replace(/"/g, "'")}"` : '')).join('\n')
  const n = (statuses || []).length
  const msg = `${WT}\\Build\\commit-msg.txt`
  return ops(`commit:${label}`,
    `${st}${n ? '\n' : ''}${n + 1}. pwsh -NoProfile -Command "Remove-Item -Force -ErrorAction SilentlyContinue '${msg}'" で前の残りを消す（残っていると Write が「File has not been read yet」で失敗し、古い本文でコミットされるため）。\n` +
    `${n + 2}. 下の「本文」を ${msg} に Write で書く。Write が失敗したら ${n + 3} を実行せずに止める。\n` +
    `${n + 3}. ${OPS_PS1} -Action commit -MessageFile '${msg}'${allowEmpty ? ' -AllowEmpty' : ''}（git add -A、コミット、本文のファイルの削除をまとめて行う）\n\n本文:\n\`\`\`text\n${message}\n\`\`\``,
    `${n + 3} の出力の最後の行（短いハッシュ）だけ`)
}

// ---- 実装者（Fable。下調べが易とした要件の実装だけ Opus。D-PH-79）。引き継ぎは 3 回まで ----
async function implement(id, kind, note, model) {
  let n = note
  const out = { selfResolved: [], title: '' }
  for (let handoffs = 0; ; handoffs++) {
    const r = await agent(
      `要件 ID: ${id}\nworktree: ${WT}\n種類: ${kind}\n補足: ${n}\n\n` +
      '報告は StructuredOutput で返す（エージェントの説明の「報告」の表）。',
      { agentType: 'sd-implementer', schema: IMPL_SCHEMA, phase: '実装', label: `${kind}:${id}${handoffs ? ` 続き${handoffs}` : ''}`, ...(model ? { model } : {}) })
    if (!r) throw new Error(`中断: ${kind}のサブエージェントが返事を返さなかった`)
    out.selfResolved.push(...r.selfResolved.filter(s => s.trim()))
    if (r.title.trim()) out.title = r.title.trim()
    if (r.result === '止めた' || r.stopped.trim()) return { ...out, stopped: r.stopped.trim() || '実装者が止めた' }
    if (r.result !== '引き継ぎ') return out
    if (handoffs >= 3) return { ...out, gaveUp: '引き継ぎが 3 回を超えた' }
    n = `続き: ${WT}\\Build\\handoff\\${id.split(',')[0].trim()}.md を読み、残りの作業だけを行う`
  }
}

// ---- 動作検証（Haiku） ----
async function verify(id, prevText, since) {
  let p = `要件 ID: ${id}\nworktree: ${WT}\n`
  if (prevText) {
    const files = await changedSince(since)
    p += `\nやり直し（D-PH-51）。前の結果:\n${prevText}\n\n直しが触ったファイル:\n${files || '（なし）'}\n`
  }
  const v = await agent(p, { agentType: 'sd-verifier', schema: VERIFY_SCHEMA, phase: '検証', label: `verify:${id}` })
  if (!v) throw new Error('中断: 動作検証のサブエージェントが返事を返さなかった')
  return v
}

// 検証して、FAIL があれば直して検証し直す。同じ失敗が 3 回で止める
async function verifyLoop(ctx, prevText, since) {
  const seen = {}
  let v = await verify(ctx.id, prevText, since)
  for (let round = 0; ; round++) {
    const fails = v.results.filter(r => r.result === 'FAIL')
    if (!fails.length) return { v }
    const key = fails.map(f => f.condition).sort().join('|')
    seen[key] = (seen[key] || 0) + 1
    if (seen[key] >= 3 || round >= 6) return { v, gaveUp: fails.map(f => `${f.condition}: ${f.evidence}`).join('; ') }
    const snap = await snapshot()
    const fx = await implement(ctx.id, '直し', `直す内容: 動作検証の FAIL を直す。\n${fmtResults(fails)}\n（進める役の補足: ${NOTE}）`)
    ctx.selfResolved.push(...fx.selfResolved)
    if (fx.stopped) return { v, stopped: fx.stopped }
    if (fx.gaveUp) return { v, gaveUp: fx.gaveUp }
    v = await verify(ctx.id, fmtResults(v.results), snap)
  }
}

// ---- レビュー（Opus） ----
async function review(id, range, verifySummary, prev) {
  const r = await agent(
    `要件 ID: ${id}\nworktree: ${WT}\n範囲: ${range}\n動作検証の結果: ${verifySummary}\n` +
    (prev && prev.length ? `\n前のレビューの重大・要修正:\n${prev.map(fmtFinding).join('\n')}\n` : ''),
    { agentType: 'sd-reviewer', schema: REVIEW_SCHEMA, phase: 'レビュー', label: `review:${id}` })
  if (!r) throw new Error('中断: レビューのサブエージェントが返事を返さなかった')
  return r
}

const selfLines = ctx => ctx.selfResolved.map(s => `自己解決: ${oneLine(s)}`)

// 要件 1 件のレビュー（手順 6）。返り値は 1 行
async function reviewStep(ctx, hash) {
  let r = await review(ctx.id, `Base=${hash}~1 Head=${hash}`, ctx.v.summary)
  let ser = serious(r)
  if (!ser.length) {
    const h = await commit(`reviewed:${ctx.id}`,
      [`レビューした: ${ctx.id}`, '', `レビュー済み: ${ctx.id}`, ...minor(r).map(f => `軽微: ${fmtFinding(f)}`)].join('\n'), [], true)
    return line(ctx.id, ctx.status, h, `${ctx.v.summary}。レビュー: 指摘なし${minor(r).length ? `（軽微 ${minor(r).length} 件）` : ''}`)
  }
  ctx.selfResolved = []
  let v = ctx.v, gaveUp = ''
  for (let trip = 0; ser.length && trip < 2; trip++) {
    const snap = await snapshot()
    const fx = await implement(ctx.id, '直し',
      `直す内容: レビューの指摘（重大と要修正）を直す。\n${ser.map(fmtFinding).join('\n')}\n（進める役の補足: ${NOTE}）`)
    ctx.selfResolved.push(...fx.selfResolved)
    if (fx.stopped) return line(ctx.id, '判断が要る', hash, `レビューの直しで止めた: ${fx.stopped}`)
    if (fx.gaveUp) { gaveUp = fx.gaveUp; break }
    const vl = await verifyLoop(ctx, fmtResults(v.results), snap)
    v = vl.v
    if (vl.stopped) return line(ctx.id, '判断が要る', hash, `レビューの直しの検証で止めた: ${vl.stopped}`)
    if (vl.gaveUp) { gaveUp = `直せなかった: ${vl.gaveUp}`; break }
    r = await review(ctx.id, `再レビュー Since=${snap}`, v.summary, ser)
    ser = serious(r)
  }
  const left = ser.length > 0 || !!gaveUp
  const status = left ? '実装済み・未検証' : (allPass(v) ? '検証済み' : '実装済み・未検証')
  const why = gaveUp || (ser.length ? 'レビューの指摘が残った' : '')
  const h = await commit(`review-fix:${ctx.id}`, [
    `レビューの指摘を直した: ${ctx.id}`, '',
    `レビュー済み: ${ctx.id}`,
    `動作検証: ${oneLine(v.summary)}`,
    ...(why ? [`残った: ${why}`] : []),
    ...ser.map(f => `残った指摘: ${fmtFinding(f)}`),
    ...minor(r).map(f => `軽微: ${fmtFinding(f)}`),
    ...selfLines(ctx),
  ].join('\n'), [{ id: ctx.id, status, note: why || v.summary }])
  return line(ctx.id, status, h, `${v.summary}。レビュー: 直した${why ? `（${why}）` : ''}`)
}

// ---- 要件 1 件（手順 0〜7） ----
// 振り分けを続けるかを後で決めるため、実装に使ったモデルをコミットに残す（D-PH-79）
const modelLines = ctx => ctx.model ? [`実装のモデル: ${ctx.model === 'opus' ? 'Opus（易）' : 'Fable（難）'}`] : []

async function runOne(id) {
  const ctx = { id, selfResolved: [] }
  const st = await ops(`start:${id}`, run1(`-Action start -Id ${id}`), '出力の `dirty=<数> brief=<True か False> easy=<True か False>` の 1 行')
  const dirty = Number((st.match(/dirty=(\d+)/) || [])[1] || 0) > 0
  const hasBrief = /brief=True/i.test(st)
  let easy = /easy=True/i.test(st)
  const fixNote = (NOTE.match(/直す内容[:：]\s*([\s\S]*)/) || [])[1]

  let title = ''
  if (fixNote) {
    log(`${id}: 直す内容があるので、直しから始める`)
    const fx = await implement(id, '直し', NOTE)
    ctx.selfResolved.push(...fx.selfResolved); title = fx.title
    if (fx.stopped) return line(id, '判断が要る', null, fx.stopped)
    if (fx.gaveUp) ctx.gaveUp = fx.gaveUp
  } else if (dirty) {
    log(`${id}: 未コミットの変更があるので、動作検証から始める`)
  } else {
    let cautions = ''
    if (!hasBrief) {
      const b = await agent(`要件 ID: ${id}\nworktree: ${WT}`, { agentType: 'sd-brief', phase: '準備', label: `brief:${id}` })
      if (!b) throw new Error('中断: 下調べのサブエージェントが返事を返さなかった')
      const c = String(b).trim().split('\n').pop().split('|').map(s => s.trim())
      easy = c[3] === '易'
      const ca = c.slice(4).join(' | ')
      if (ca && ca !== 'なし') cautions = ca
    }
    // 易の実装だけ Opus。直しは Fable（エージェントの既定）に上げる（D-PH-79）
    ctx.model = easy ? 'opus' : 'fable'
    const im = await implement(id, '実装', `${NOTE}${cautions ? `\n下調べの気をつける所: ${cautions}` : ''}`, easy ? 'opus' : undefined)
    ctx.selfResolved.push(...im.selfResolved); title = im.title
    if (im.stopped) return line(id, '判断が要る', null, im.stopped)
    if (im.gaveUp) ctx.gaveUp = im.gaveUp
  }

  let v = null
  if (!ctx.gaveUp) {
    const vl = await verifyLoop(ctx, null, null)
    v = vl.v
    if (vl.stopped) return line(id, '判断が要る', null, vl.stopped)
    if (vl.gaveUp) ctx.gaveUp = vl.gaveUp
  }
  if (ctx.gaveUp) {
    const reason = `直せなかった: ${ctx.gaveUp}`
    const h = await commit(`wip:${id}`, [`作りかけ: ${id}`, '', id, ...(v ? [`動作検証: ${oneLine(v.summary)}`] : []), reason, ...modelLines(ctx), ...selfLines(ctx)].join('\n'),
      [{ id, status: '実装済み・未検証', note: reason }])
    return line(id, '実装済み・未検証', h, reason)
  }

  ctx.v = v
  ctx.status = allPass(v) ? '検証済み' : '実装済み・未検証'
  const hash = await commit(`impl:${id}`, [
    title || `${id} を作った`, '',
    id,
    `動作検証: ${oneLine(v.summary)}`,
    ...modelLines(ctx),
    ...selfLines(ctx),
    `レビュー待ち: ${id}`,
  ].join('\n'), [{ id, status: ctx.status, note: v.summary }])

  try {
    return await reviewStep(ctx, hash)
  } catch (e) {
    // レビュー待ちの印が残るので、まとまりの終わりに Finish-Group が REVIEW_PENDING で拾う
    return line(id, ctx.status, hash, `${v.summary}。レビューは中断（${e.message}）。まとめてレビューで拾う`)
  }
}

// ---- まとめてレビュー（D-PH-34） ----
async function batchReview(bids) {
  const found = await ops('find-commits', run1(`-Action find-commits -Id '${bids.join(',')}'`), '出力の `<ID> <ハッシュか なし>` の行をそのまま')
  const map = {}
  for (const l of found.split('\n')) { const [id, h] = l.trim().split(/\s+/); if (id) map[id] = h }
  const targets = bids.filter(id => map[id] && map[id] !== 'なし')
  const missing = bids.filter(id => !targets.includes(id))

  const reviews = await parallel(targets.map(id => () => review(id, `Base=${map[id]}~1 Head=${map[id]}`, `コミット ${map[id]} の本文の「動作検証:」の行`)))
  const state = {}
  targets.forEach((id, i) => { state[id] = { r: reviews[i], ser: serious(reviews[i]), v: null, gaveUp: '', selfResolved: [] } })
  const dead = targets.filter(id => !state[id].r)
  if (dead.length) return line(bids[0], '中断', null, `レビューのサブエージェントが返事を返さなかった: ${dead.join(',')}`)

  let fixed = false
  for (let trip = 0; trip < 2; trip++) {
    const todo = targets.filter(id => state[id].ser.length && !state[id].gaveUp)
    if (!todo.length) break
    fixed = true
    const snap = await snapshot()
    const fx = await implement(todo.join(','), '直し',
      `直す内容: まとめてレビューの指摘（重大と要修正）を直す。\n` +
      todo.map(id => `${id}:\n${state[id].ser.map(fmtFinding).join('\n')}`).join('\n') + `\n（進める役の補足: ${NOTE}）`)
    todo.forEach(id => state[id].selfResolved.push(...fx.selfResolved))
    if (fx.stopped) return line(bids[0], '判断が要る', null, `まとめてレビューの直しで止めた: ${fx.stopped}`)
    for (const id of todo) {
      if (fx.gaveUp) { state[id].gaveUp = fx.gaveUp; continue }
      const ctx = { id, selfResolved: state[id].selfResolved }
      const prev = state[id].v ? fmtResults(state[id].v.results) : `コミット ${map[id]} の本文の「動作検証:」の行（git -C ${WT} show -s ${map[id]}）`
      const vl = await verifyLoop(ctx, prev, snap)
      state[id].v = vl.v
      if (vl.stopped) return line(id, '判断が要る', null, `まとめてレビューの直しの検証で止めた: ${vl.stopped}`)
      if (vl.gaveUp) state[id].gaveUp = `直せなかった: ${vl.gaveUp}`
    }
    const again = todo.filter(id => !state[id].gaveUp)
    const rr = await parallel(again.map(id => () => review(id, `再レビュー Since=${snap}`, state[id].v.summary, state[id].ser)))
    again.forEach((id, i) => {
      if (!rr[i]) { state[id].gaveUp = '再レビューが中断した'; return }
      state[id].r = rr[i]; state[id].ser = serious(rr[i])
    })
  }

  const statuses = []
  const body = []
  for (const id of targets) {
    const s = state[id]
    const why = s.gaveUp || (s.ser.length ? 'レビューの指摘が残った' : '')
    body.push(`レビュー済み: ${id}`)
    if (s.v) body.push(`動作検証（${id}）: ${oneLine(s.v.summary)}`)
    if (why) body.push(`残った（${id}）: ${why}`)
    body.push(...s.ser.map(f => `残った指摘（${id}）: ${fmtFinding(f)}`))
    body.push(...minor(s.r).map(f => `軽微（${id}）: ${fmtFinding(f)}`))
    body.push(...[...new Set(s.selfResolved)].map(x => `自己解決: ${oneLine(x)}`))
    if (why) statuses.push({ id, status: '実装済み・未検証', note: why })
    else if (s.v) statuses.push({ id, status: allPass(s.v) ? '検証済み' : '実装済み・未検証', note: s.v.summary })
  }
  const title = `${fixed ? 'まとめてレビューの指摘を直した' : 'まとめてレビューした'}: ${targets.join(',')}`
  const h = targets.length ? await commit('batch', [title, '', ...body].join('\n'), statuses, true) : null
  const left = statuses.filter(s => s.status !== '検証済み').map(s => s.id)
  return line(bids[0], left.length ? '実装済み・未検証' : '検証済み', h,
    `まとめてレビュー済み（${targets.length} 件）。` +
    (fixed ? '指摘を直した。' : '') +
    (left.length ? `未検証が残った: ${left.join(',')}。` : '') +
    (missing.length ? `レビュー待ちのコミットが見つからない: ${missing.join(',')}` : ''))
}

// ---- 入口 ----
const errLine = (id, e) => {
  const m = String(e?.message || e)
  const state = m.startsWith('止めた') ? '止めた' : '中断'
  return line(id, state, null, m.replace(/^(止めた|中断):\s*/, ''))
}

const batchMatch = NOTE.match(/まとめてレビュー[:：]\s*([A-Za-z0-9_\-,\s]+)/)
if (A.batchReview || batchMatch) {
  const bids = A.batchReview ? IDS : batchMatch[1].split(',').map(s => s.trim()).filter(Boolean)
  try { return await batchReview(bids) } catch (e) { return errLine(bids[0], e) }
}

const out = []
for (const id of IDS) {
  let l
  try { l = await runOne(id) } catch (e) { l = errLine(id, e) }
  out.push(l)
  log(l)
  const st = l.split('|')[1].trim()
  if (st === '判断が要る' || st === '止めた' || st === '中断') break
}
return out.join('\n')
