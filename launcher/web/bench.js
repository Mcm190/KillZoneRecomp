// Benchmark and auto-settings (launcher/kzsf_bench.py, owl-tools/research/BENCHMARK-DESIGN.md): the results of
// the last run with the pick and why, one click to use it, what was not tried, the saved history, a text export,
// and the last session's own numbers (kzsf_report.benchmark). Both looks open it from the Benchmark button.
'use strict';

const bench = { view: null, status: '' };

async function owlBenchPage() {
  bench.view = await api().bench_view();
  if (!bench.view) return;
  const done = await modal(benchBody(), benchButtons(), bench.view.running);
  await benchAnswer(done);
}

function BT(key, values) {
  let text = (bench.view && bench.view.texts[key]) || key;
  for (const [k, v] of Object.entries(values || {})) text = text.split(`{${k}}`).join(v);
  return text;
}

function benchButtons() {
  const v = bench.view;
  if (v.running) return [{ label: BT('stop'), value: 'stop', danger: true }];
  const out = [{ label: T('close'), value: null }, { label: T('bench_session_numbers'), value: 'session' }];
  if (v.last) out.push({ label: BT('export'), value: 'export' });
  if (v.can_undo) out.push({ label: BT('undo'), value: 'undo' });
  if (v.last && v.last.apply) out.push({ label: BT('apply'), value: 'apply', primary: !v.can_run });
  if (v.can_run) out.push({ label: BT('run'), value: 'run', primary: true });
  return out;
}

async function benchAnswer(value) {
  switch (value) {
    case 'session': return showBenchmark();
    case 'stop': await api().bench_stop(); return;
    case 'export': {
      const r = await api().bench_export(0);
      if (r && (r.text || r.error)) toast(r.text || r.error);
      return;
    }
    case 'apply': {
      const r = await api().bench_apply();
      if (!r) return;
      if (r.error) return message(r.error);
      S.values = r.values;
      if (r.pages) S.pages = r.pages;
      if (r.fps) S.fps = r.fps;
      renderPage();
      toast(r.text);
      return;
    }
    case 'undo': {
      const r = await api().bench_undo();
      if (!r) return;
      if (r.error) return message(r.error);
      S = r.state;
      render();
      if (r.ok) toast(r.text); else message(r.text);
      return;
    }
    case 'run_now':  // the first-run question already said what happens
    case 'run': {
      const plan = bench.view.plan;
      const text = h('div', h('p', BT('intro', { n: plan.setups.length, minutes: plan.minutes })),
        h('p', h('b', BT('hands_off'))));
      if (value === 'run' && !await modal(text, [{ label: T('cancel'), value: false },
        { label: BT('run'), value: true, primary: true }])) return;
      const r = await api().bench_run();
      if (r && r.error) return message(r.error);
      bench.status = BT('step_start');
      benchRunning();
      return;
    }
  }
}

function benchRunning() {
  modal(h('div.bench-running', h('div.card-title', BT('title')), h('p#bench-status', bench.status),
    h('p.bench-note', BT('hands_off'))), [{ label: BT('stop'), value: 'stop', danger: true }], true)
    .then(v => { if (v === 'stop') api().bench_stop(); });
}

// 'bench' events: progress while it runs, then the results.
function owlBenchEvent(data) {
  if (data.running) {
    bench.status = data.text;
    const el = document.getElementById('bench-status');
    if (el) el.textContent = data.text;
    return;
  }
  bench.view = data.view;
  document.getElementById('modal-root').replaceChildren();
  modal(benchBody(), benchButtons()).then(benchAnswer);
}

function benchBody() {
  const v = bench.view;
  const last = v.last;
  const parts = [h('div.card-title', BT('title'))];
  if (!last) {
    parts.push(h('p', BT('none')));
  } else {
    parts.push(h('div.card-sub', BT('when', { date: last.date, owl: last.owl, gpu: last.gpu || '' })));
    (last.why || []).forEach(line => parts.push(h('p.bench-why', line)));
    parts.push(h('table.bench-table',
      h('tr', ['col_setup', 'col_fps', 'col_low', 'col_gpu', 'col_result'].map(k => h('th', BT(k)))),
      (last.runs || []).map(run => h(`tr${run.id === last.pick ? '.bench-pick' : ''}`,
        h('td', BT('setup_' + run.id), h('div.bench-note', run.settings || '')),
        h('td', run.fps != null ? run.fps.toFixed(0) : '–'),
        h('td', run.low1 != null ? run.low1.toFixed(0) : '–'),
        h('td', run.gpu_busy != null ? `${run.gpu_busy}%` : '–'),
        h('td', BT(run.result, { code: run.code != null ? run.code : '?' }))))));
    if ((last.skipped || []).length) {
      parts.push(h('div.bench-sub', BT('skipped')), h('ul.bench-skipped', last.skipped.map(s => h('li', s))));
    }
    if ((v.changed || []).length) parts.push(h('p.bench-note', BT('changed', { what: v.changed.join(', ') })));
    parts.push(h('p.bench-note', BT('scene')));
  }
  if ((v.history || []).length > 1) {
    parts.push(h('div.bench-sub', BT('history')), h('table.bench-table.bench-history',
      v.history.slice(1).map(e => {
        const pick = (e.runs || []).find(r => r.id === e.pick) || (e.runs || [])[0] || {};
        return h('tr', h('td', e.date), h('td', `OWL ${e.owl}`), h('td', e.gpu || ''),
          h('td', pick.settings || ''), h('td', pick.fps != null ? `${pick.fps.toFixed(0)} FPS` : '–'),
          h('td', pick.low1 != null ? `1% ${pick.low1.toFixed(0)}` : ''));
      })));
  }
  if (!v.running && v.can_run && v.plan && v.plan.skipped.length && !last) {
    parts.push(h('div.bench-sub', BT('skipped')), h('ul.bench-skipped', v.plan.skipped.map(s => h('li', s))));
  }
  return h('div.bench-page', parts);
}

// First start with a run possible (kzsf_web.Api._bench_offer): one question, skippable. Either answer is kept,
// so it is never asked again; "Not now" changes nothing, and nothing starts without the click.
async function owlBenchOffer() {
  const o = S.bench_offer;
  if (!o) return;
  S.bench_offer = null;
  const body = h('div', h('div.card-title', o.title), h('p', o.text), h('p.bench-note', o.later));
  const yes = await modal(body, [{ label: o.no, value: false }, { label: o.yes, value: true, primary: true }]);
  await api().bench_offer_answer(!!yes);
  if (!yes) return;
  bench.view = await api().bench_view();
  if (bench.view) await benchAnswer('run_now');
}
