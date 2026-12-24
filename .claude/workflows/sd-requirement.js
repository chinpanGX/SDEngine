export const meta = {
  name: 'sd-requirement',
  description: 'SDEngine の要件を、下調べ、実装、コミット、レビューまで進め、要件ごとに 1 行を返す（D-PH-73、D-PH-81）',
  whenToUse: '/run-plan の進める役が、要件ごと、またはまとめてレビューのときに呼ぶ。args: { ids, worktree, note }',
  phases: [
    { title: '準備', detail: '続きの判定、下調べ（Sonnet）' },
    { title: '実装', detail: '実装と直し（Fable。易の実装は Opus）' },
    { title: 'コミット', detail: '状態の欄とコミット（Haiku）' },
    { title: 'レビュー', detail: 'コードレビュー（Opus）' },
  ],
}

// 要件 1 件の流れ（旧 requirement.md。D-PH-25 を D-PH-73 で置き換え）。
// 返り値は 1 要件 1 行: `<ID> | <状態> | <コミット> | <要約>`。
// 状態: 実装済み・未検証 / 判断が要る / 止めた / 中断（サブエージェントが返事を返さなかった。同じ引数で起こし直す）
// 要件ごとの動作検証はしない。テストは平日 11:00 の定期テストで確かめる（D-PH-81）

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
const REVIEW_SCHEMA = {
  type: 'object', additionalProperties: false, required: ['verdict', 'findings', 'selfResolvedChecks', 'checked'],
  properties: {
    verdict: { type: 'string', enum: ['指摘なし', '指摘あり'] },
    // 自己解決の行ごとの判定。観点に反する行は、ここではなく findings に書かせる
    selfResolvedChecks: {
      type: 'array',
      items: {
        type: 'object', additionalProperties: false,
        required: ['text', 'verdict', 'reason'],
        properties: {
          text: { type: 'string' },
          verdict: { type: 'string', enum: ['妥当', '利用者が決める'] },
          reason: { type: 'string' },
        },
      },
    },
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

// まとまりのレビュー役の返事。指摘ごとに、直すときに触る要件の ID を持つ
const GROUP_SCHEMA = {
  type: 'object', additionalProperties: false, required: ['verdict', 'findings', 'checked'],
  properties: {
    verdict: { type: 'string', enum: ['指摘なし', '指摘あり'] },
    findings: {
      type: 'array',
      items: {
        type: 'object', additionalProperties: false,
        required: ['severity', 'file', 'line', 'summary', 'basis', 'fix', 'ids'],
        properties: {
          severity: { type: 'string', enum: ['重大', '要修正', '軽微'] },
          file: { type: 'string' },
          line: { type: 'integer' },
          summary: { type: 'string' },
          basis: { type: 'string' },
          fix: { type: 'string' },
          ids: { type: 'array', items: { type: 'string' } },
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
const fmtFinding = f => `[${f.severity}] ${f.file}:${f.line} ${f.summary}（根拠: ${f.basis}）直し方: ${f.fix}`
const serious = r => (r?.findings || []).filter(f => f.severity !== '軽微')
const minor = r => (r?.findings || []).filter(f => f.severity === '軽微')
// 最後の報告で利用者に見せるのは、この行だけ。自己解決の全部は多すぎて見直せないため
const userAsks = r => (r?.selfResolvedChecks || []).filter(c => c.verdict === '利用者が決める')
  .map(c => `利用者の判断: ${oneLine(c.text).replace(/^自己解決:\s*/, '')}（${oneLine(c.reason)}）`)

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

// 状態の欄の書き換えとコミット。statuses: [{id, status, note}]
function commit(label, message, statuses, allowEmpty) {
  const st = (statuses || []).map((s, i) =>
    `${i + 1}. pwsh -NoProfile -File C:\\Work\\SDEngine\\Tools\\Docs\\Set-PlanStatus.ps1 -Root ${WT} -Id ${s.id} -Status ${s.status}` +
    (s.note ? ` -Note "${oneLine(s.note).replace(/"/g, "'")}"` : '')).join('\n')
  const n = (statuses || []).length
  const msg = `${WT}\\Build\\commit-msg.txt`
  return ops(`commit:${label}`,
    `${st}${n ? '\n' : ''}${n + 1}. pwsh -NoProfile -Command "if (Test-Path -LiteralPath '${msg}') { Remove-Item -Force -LiteralPath '${msg}' }" で前の残りを消す（残っていると Write が「File has not been read yet」で失敗し、古い本文でコミットされるため）。\n` +
    `${n + 2}. 下の「本文」を ${msg} に Write で書く。Write が失敗したら ${n + 3} を実行せずに止める。\n` +
    `${n + 3}. ${OPS_PS1} -Action commit -MessageFile '${msg}'${allowEmpty ? ' -AllowEmpty' : ''}（git add -A、コミット、本文のファイルの削除をまとめて行う）\n\n本文:\n\`\`\`text\n${message}\n\`\`\``,
    `${n + 3} の出力の最後の行（短いハッシュ）だけ`)
}

// ---- 実装者（Fable。下調べが易とした要件の実装だけ Opus。D-PH-79）。引き継ぎは 3 回まで ----
async function implement(id, kind, note, model) {
  let n = note
  const out = { selfResolved: [], title: '', checks: '' }
  for (let handoffs = 0; ; handoffs++) {
    const r = await agent(
      `要件 ID: ${id}\nworktree: ${WT}\n種類: ${kind}\n補足: ${n}\n\n` +
      '報告は StructuredOutput で返す（エージェントの説明の「報告」の表）。',
      { agentType: 'sd-implementer', schema: IMPL_SCHEMA, phase: '実装', label: `${kind}:${id}${handoffs ? ` 続き${handoffs}` : ''}`, ...(model ? { model } : {}) })
    if (!r) throw new Error(`中断: ${kind}のサブエージェントが返事を返さなかった`)
    out.selfResolved.push(...r.selfResolved.filter(s => s.trim()))
    if (r.title.trim()) out.title = r.title.trim()
    if (r.commands.trim()) out.checks = `${r.commands.trim()}${r.failures.trim() && r.failures.trim() !== 'なし' ? `（失敗: ${r.failures.trim()}）` : ''}`
    // 「完了」で stopped に「無し。…」の覚え書きを入れる実装者がいるので、止めたかは result だけで決める
    if (r.result === '止めた') return { ...out, stopped: r.stopped.trim() || '実装者が止めた' }
    if (r.result !== '引き継ぎ') return out
    if (handoffs >= 3) return { ...out, gaveUp: '引き継ぎが 3 回を超えた' }
    n = `続き: ${WT}\\Build\\handoff\\${id.split(',')[0].trim()}.md を読み、残りの作業だけを行う`
  }
}

// ---- レビュー（Opus） ----
// selfResolved: まだコミットに書かれていない自己解決の行（直しの分）と、コミットしたばかりの実装の分
async function review(id, range, prev, selfResolved) {
  const sr = (selfResolved || []).filter(s => s.trim())
  const r = await agent(
    `要件 ID: ${id}\nworktree: ${WT}\n範囲: ${range}\n動作検証の結果: なし（D-PH-81。要件ごとの動作検証はしない）\n` +
    (sr.length ? `\n自己解決の行:\n${sr.map(s => `自己解決: ${oneLine(s)}`).join('\n')}\n` : '') +
    (prev && prev.length ? `\n前のレビューの重大・要修正:\n${prev.map(fmtFinding).join('\n')}\n` : ''),
    { agentType: 'sd-reviewer', schema: REVIEW_SCHEMA, phase: 'レビュー', label: `review:${id}` })
  if (!r) throw new Error('中断: レビューのサブエージェントが返事を返さなかった')
  return r
}

const selfLines = ctx => ctx.selfResolved.map(s => `自己解決: ${oneLine(s)}`)
// 実装者が通したビルドとテスト（要件ごとの動作検証の代わりの最小の確かめ。D-PH-81）
const checkLine = ctx => ctx.checks ? [`実装者のビルドとテスト: ${oneLine(ctx.checks)}`] : []

// 要件 1 件のレビュー（手順 6）。返り値は 1 行。直したあとも動作検証はしない（D-PH-81）
async function reviewStep(ctx, hash) {
  let r = await review(ctx.id, `Base=${hash}~1 Head=${hash}`, null, ctx.selfResolved)
  let ser = serious(r)
  const asks = userAsks(r)
  if (!ser.length) {
    const h = await commit(`reviewed:${ctx.id}`,
      [`レビューした: ${ctx.id}`, '', `レビュー済み: ${ctx.id}`, ...minor(r).map(f => `軽微: ${fmtFinding(f)}`), ...asks].join('\n'), [], true)
    return line(ctx.id, '実装済み・未検証', h, `レビュー: 指摘なし${minor(r).length ? `（軽微 ${minor(r).length} 件）` : ''}${asks.length ? `（利用者の判断 ${asks.length} 件）` : ''}`)
  }
  ctx.selfResolved = []
  ctx.checks = ''
  let gaveUp = ''
  for (let trip = 0; ser.length && trip < 2; trip++) {
    const snap = await snapshot()
    const fx = await implement(ctx.id, '直し',
      `直す内容: レビューの指摘（重大と要修正）を直す。\n${ser.map(fmtFinding).join('\n')}\n（進める役の補足: ${NOTE}）`)
    ctx.selfResolved.push(...fx.selfResolved)
    if (fx.checks) ctx.checks = fx.checks
    if (fx.stopped) return line(ctx.id, '判断が要る', hash, `レビューの直しで止めた: ${fx.stopped}`)
    if (fx.gaveUp) { gaveUp = fx.gaveUp; break }
    r = await review(ctx.id, `再レビュー Since=${snap}`, ser, fx.selfResolved)
    ser = serious(r)
    asks.push(...userAsks(r))
  }
  const why = gaveUp || (ser.length ? 'レビューの指摘が残った' : '')
  const h = await commit(`review-fix:${ctx.id}`, [
    `レビューの指摘を直した: ${ctx.id}`, '',
    `レビュー済み: ${ctx.id}`,
    ...checkLine(ctx),
    ...(why ? [`残った: ${why}`] : []),
    ...ser.map(f => `残った指摘: ${fmtFinding(f)}`),
    ...minor(r).map(f => `軽微: ${fmtFinding(f)}`),
    ...selfLines(ctx),
    ...asks,
  ].join('\n'), why ? [{ id: ctx.id, status: '実装済み・未検証', note: why }] : [], true)  // 直しが work/ の文書だけだと、ブランチの変更は無い
  return line(ctx.id, '実装済み・未検証', h, `レビュー: 直した${why ? `（${why}）` : ''}${asks.length ? `（利用者の判断 ${asks.length} 件）` : ''}`)
}

// ---- 要件 1 件（手順 0〜7） ----
// 振り分けを続けるかを後で決めるため、実装に使ったモデルをコミットに残す（D-PH-79）
const modelLines = ctx => ctx.model ? [`実装のモデル: ${ctx.model === 'opus' ? 'Opus（易）' : 'Fable（難）'}`] : []

async function runOne(id) {
  const ctx = { id, selfResolved: [], checks: '' }
  const st = await ops(`start:${id}`, run1(`-Action start -Id ${id}`), '出力の `dirty=<数> brief=<True か False> easy=<True か False>` の 1 行')
  const dirty = Number((st.match(/dirty=(\d+)/) || [])[1] || 0) > 0
  const hasBrief = /brief=True/i.test(st)
  let easy = /easy=True/i.test(st)
  const fixNote = (NOTE.match(/直す内容[:：]\s*([\s\S]*)/) || [])[1]

  let title = ''
  if (fixNote) {
    log(`${id}: 直す内容があるので、直しから始める`)
    const fx = await implement(id, '直し', NOTE)
    ctx.selfResolved.push(...fx.selfResolved); title = fx.title; ctx.checks = fx.checks
    if (fx.stopped) return line(id, '判断が要る', null, fx.stopped)
    if (fx.gaveUp) ctx.gaveUp = fx.gaveUp
  } else if (dirty) {
    log(`${id}: 未コミットの変更があるので、そのままコミットしてレビューに回す`)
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
    ctx.selfResolved.push(...im.selfResolved); title = im.title; ctx.checks = im.checks
    if (im.stopped) return line(id, '判断が要る', null, im.stopped)
    if (im.gaveUp) ctx.gaveUp = im.gaveUp
  }

  if (ctx.gaveUp) {
    const reason = `直せなかった: ${ctx.gaveUp}`
    const h = await commit(`wip:${id}`, [`作りかけ: ${id}`, '', id, reason, ...checkLine(ctx), ...modelLines(ctx), ...selfLines(ctx)].join('\n'),
      [{ id, status: '実装済み・未検証', note: reason }])
    return line(id, '実装済み・未検証', h, reason)
  }

  const hash = await commit(`impl:${id}`, [
    title || `${id} を作った`, '',
    id,
    ...checkLine(ctx),
    ...modelLines(ctx),
    ...selfLines(ctx),
    `レビュー待ち: ${id}`,
  ].join('\n'), [{ id, status: '実装済み・未検証', note: '動作検証は定期テストで（D-PH-81）' }])

  try {
    return await reviewStep(ctx, hash)
  } catch (e) {
    // レビュー待ちの印が残るので、まとまりの終わりに Finish-Group が REVIEW_PENDING で拾う
    return line(id, '実装済み・未検証', hash, `レビューは中断（${e.message}）。まとめてレビューで拾う`)
  }
}

// ---- まとめてレビュー（D-PH-34）。直したあとも動作検証はしない（D-PH-81） ----
async function batchReview(bids) {
  const found = await ops('find-commits', run1(`-Action find-commits -Id '${bids.join(',')}'`), '出力の `<ID> <ハッシュか なし>` の行をそのまま')
  const map = {}
  for (const l of found.split('\n')) { const [id, h] = l.trim().split(/\s+/); if (id) map[id] = h }
  const targets = bids.filter(id => map[id] && map[id] !== 'なし')
  const missing = bids.filter(id => !targets.includes(id))

  const reviews = await parallel(targets.map(id => () => review(id, `Base=${map[id]}~1 Head=${map[id]}`)))
  const state = {}
  // まとめてレビューでは、自己解決の行はレビュー役がコミットの本文から読む（sd-reviewer.md）
  targets.forEach((id, i) => { state[id] = { r: reviews[i], ser: serious(reviews[i]), gaveUp: '', selfResolved: [], asks: userAsks(reviews[i]) } })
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
    if (fx.gaveUp) { todo.forEach(id => { state[id].gaveUp = fx.gaveUp }); continue }
    const rr = await parallel(todo.map(id => () => review(id, `再レビュー Since=${snap}`, state[id].ser, fx.selfResolved)))
    todo.forEach((id, i) => {
      if (!rr[i]) { state[id].gaveUp = '再レビューが中断した'; return }
      state[id].r = rr[i]; state[id].ser = serious(rr[i]); state[id].asks.push(...userAsks(rr[i]))
    })
  }

  const statuses = []
  const body = []
  for (const id of targets) {
    const s = state[id]
    const why = s.gaveUp || (s.ser.length ? 'レビューの指摘が残った' : '')
    body.push(`レビュー済み: ${id}`)
    if (why) body.push(`残った（${id}）: ${why}`)
    body.push(...s.ser.map(f => `残った指摘（${id}）: ${fmtFinding(f)}`))
    body.push(...minor(s.r).map(f => `軽微（${id}）: ${fmtFinding(f)}`))
    body.push(...[...new Set(s.selfResolved)].map(x => `自己解決: ${oneLine(x)}`))
    body.push(...[...new Set(s.asks)].map(a => a.replace(/^利用者の判断:/, `利用者の判断（${id}）:`)))
    if (why) statuses.push({ id, status: '実装済み・未検証', note: why })
  }
  const title = `${fixed ? 'まとめてレビューの指摘を直した' : 'まとめてレビューした'}: ${targets.join(',')}`
  const h = targets.length ? await commit('batch', [title, '', ...body].join('\n'), statuses, true) : null
  return line(bids[0], '実装済み・未検証', h,
    `まとめてレビュー済み（${targets.length} 件）。` +
    (fixed ? '指摘を直した。' : '') +
    (statuses.length ? `指摘が残った: ${statuses.map(s => s.id).join(',')}。` : '') +
    (missing.length ? `レビュー待ちのコミットが見つからない: ${missing.join(',')}` : ''))
}

// ---- まとまりのレビュー（D-PH-90）。要件ごとのレビューでは見えない、要件をまたぐ問題を見る ----
async function groupReview(gids) {
  const greview = async (range, prev) => {
    const r = await agent(
      `worktree: ${WT}\nまとまりの要件: ${gids.join(',')}\n範囲: ${range}\n` +
      (prev && prev.length ? `\n前のレビューの重大・要修正:\n${prev.map(fmtFinding).join('\n')}\n` : ''),
      { agentType: 'sd-group-reviewer', schema: GROUP_SCHEMA, phase: 'レビュー', label: `group-review${prev ? ' 再' : ''}` })
    if (!r) throw new Error('中断: まとまりのレビュー役が返事を返さなかった')
    return r
  }
  // 指摘が要件 ID を持たなければ、まとまりの全部の要件を渡す（実装者は ID から作業の計画を探すため）
  const targetIds = fs => { const s = [...new Set(fs.flatMap(f => f.ids || []).filter(id => gids.includes(id)))]; return s.length ? s : gids }

  let r = await greview('Base=origin/main Head=HEAD（まとまり全体）')
  let ser = serious(r)
  let gaveUp = ''
  let fixed = false
  const self = []
  for (let trip = 0; ser.length && trip < 2; trip++) {
    fixed = true
    const snap = await snapshot()
    const fx = await implement(targetIds(ser).join(','), '直し',
      `直す内容: まとまりのレビューの指摘（重大と要修正）を直す。\n${ser.map(fmtFinding).join('\n')}\n（進める役の補足: ${NOTE}）`)
    self.push(...fx.selfResolved)
    if (fx.stopped) return line(gids[0], '判断が要る', null, `まとまりのレビューの直しで止めた: ${fx.stopped}`)
    if (fx.gaveUp) { gaveUp = fx.gaveUp; break }
    r = await greview(`再レビュー Since=${snap}`, ser)
    ser = serious(r)
  }
  const why = gaveUp || (ser.length ? 'まとまりのレビューの指摘が残った' : '')
  const h = await commit('group', [
    `${fixed ? 'まとまりのレビューの指摘を直した' : 'まとまりのレビューをした'}: ${gids.join(',')}`, '',
    `まとまりのレビュー済み: ${gids.join(',')}`,
    ...(why ? [`残った: ${why}`] : []),
    ...ser.map(f => `残った指摘: ${fmtFinding(f)}`),
    ...minor(r).map(f => `軽微: ${fmtFinding(f)}`),
    ...[...new Set(self)].map(x => `自己解決: ${oneLine(x)}`),
  ].join('\n'), [], true)
  return line(gids[0], '実装済み・未検証', h,
    `まとまりのレビュー済み。${fixed ? '指摘を直した。' : '指摘なし。'}${why ? `${why}（${ser.length} 件）。` : ''}`)
}

// ---- 入口 ----
const errLine = (id, e) => {
  const m = String(e?.message || e)
  const state = m.startsWith('止めた') ? '止めた' : '中断'
  return line(id, state, null, m.replace(/^(止めた|中断):\s*/, ''))
}

const groupMatch = NOTE.match(/まとまりのレビュー[:：]\s*([A-Za-z0-9_\-,\s]+)/)
if (A.groupReview || groupMatch) {
  const gids = A.groupReview ? IDS : groupMatch[1].split(',').map(s => s.trim()).filter(Boolean)
  try { return await groupReview(gids) } catch (e) { return errLine(gids[0], e) }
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
