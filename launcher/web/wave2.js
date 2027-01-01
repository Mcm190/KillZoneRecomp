// First setup, the 60-second test's results and history, and the previous version (launcher/kzsf_wizard.py,
// kzsf_tune.py, kzsf_keep.py through kzsf_wave2_api.py). Both launcher looks: app.js calls owlWave2Start() once
// the state is in, owlWizard() / owlTuneResults() / owlGoBack() from the Advanced buttons (actions 'wizard',
// 'tune_results', 'go_back') and owlWave2Event() for the 'wave2' events. Everything is drawn with app.js's
// h(), modal(), message() and toast(); nothing here changes a setting without a click.
'use strict';

const wz = { view: null, status: '', inWizard: false };

function WT(key, values) {
  const texts = (wz.view && wz.view.texts) || {};
  let text = texts['wz_' + key] ?? texts['tn_' + key] ?? key;
  for (const [k, v] of Object.entries(values || {})) text = text.split(`{${k}}`).join(v);
  return text;
}

(function wave2Style() {
  const style = document.createElement('style');
  style.textContent = `
.modal:has(.wz-page) { width: min(760px, calc(100vw - 40px)); max-height: calc(100vh - 40px); display: flex; flex-direction: column; }
.modal:has(.wz-page) > p { overflow-y: auto; min-height: 0; margin-bottom: 16px; white-space: normal; }
.wz-steps { display: flex; gap: 6px; margin: 4px 0 14px; flex-wrap: wrap; }
.wz-steps span { font-size: 12px; padding: 3px 8px; border-radius: 999px; border: 1px solid var(--line-strong, rgba(255,255,255,.2)); opacity: .55; }
.wz-steps span.on { opacity: 1; border-color: var(--accent); color: var(--accent); }
.wz-steps span.ok::before { content: '✓ '; }
.wz-line { margin: 5px 0; }
.wz-line.estimate::after { content: ' (' attr(data-est) ')'; opacity: .65; font-size: 12px; }
.wz-pick { font-weight: 700; margin: 8px 0; }
.wz-note { font-size: 12.5px; opacity: .72; margin-top: 6px; }
.wz-table { width: 100%; border-collapse: collapse; margin: 8px 0; font-size: 13px; }
.wz-table th, .wz-table td { padding: 5px 7px; border-bottom: 1px solid var(--line, rgba(255,255,255,.08)); text-align: left; vertical-align: top; }
.wz-choice { display: block; margin: 6px 0; cursor: pointer; }
.wz-choice input { margin-right: 8px; }
.wz-problems { margin: 6px 0 0 18px; padding: 0; }
.wz-problems li { margin: 3px 0; }
.wz-copy { width: 100%; font: 12px/1.4 Consolas, monospace; background: transparent; color: inherit; border: 1px solid var(--line-strong, rgba(255,255,255,.2)); border-radius: 6px; padding: 8px; resize: vertical; }
.wz-progress { height: 6px; background: var(--line, rgba(255,255,255,.1)); border-radius: 3px; overflow: hidden; margin-top: 10px; }
.wz-progress > div { height: 100%; background: var(--accent); width: 0%; }
`;
  document.head.append(style);
})();

// -- start: the note after a go-back that failed, the note after an update, the wizard for a new player -----

async function owlWave2Start() {
  const w = (S && S.wave2) || {};
  if (w.back_failed) await message(w.back_failed);
  if (w.kept_note) {
    await message(w.kept_note.text);
    api().keep_note_seen();
  }
  if (w.wizard) {
    await owlWizard();
    return true;
  }
  return false;
}

function stepsBar(active) {
  return h('div.wz-steps', wz.view.steps.map(s =>
    h(`span${s.id === active ? '.on' : ''}${s.state === 'ok' ? '.ok' : ''}`, s.title)));
}

function stepOf(id) { return wz.view.steps.find(s => s.id === id) || { text: '' }; }

// -- the wizard -------------------------------------------------------------------------------------

async function owlWizard() {
  wz.view = await api().wizard_view();
  if (!wz.view) return;
  wz.inWizard = true;
  // 1. Game folder.
  const folder = stepOf('folder');
  let go = await modal(h('div.wz-page', h('div.card-title', WT('title')), stepsBar('folder'), h('p', folder.text),
    fsr4libBlock(false),  // optional, Linux only
    wz.view.platform_note ? h('p.wz-note', wz.view.platform_note) : null),  // kzsf_linux_notes: Linux only
    [{ label: WT('close'), value: false }, { label: WT('next'), value: true, primary: true }]);
  if (!go) return wizardClosed();
  // 2. Check my setup (runs now; never blocks).
  modal(h('div.wz-page', h('div.card-title', WT('title')), stepsBar('check'), h('p', T('health_running'))), [], true);
  wz.view = await api().wizard_check();
  const check = stepOf('check');
  const shown = (wz.view && wz.view.health_items) || [];
  go = await modal(h('div.wz-page', h('div.card-title', WT('title')), stepsBar('check'), h('p', check.text),
    shown.length ? h('ul.wz-problems', shown.map(i => h('li', h('b', i.title || ''), ' ', i.detail || '',
      i.fix ? h('div.wz-note', i.fix) : null))) : null),
  [{ label: WT('close'), value: false }, { label: T('health_open_check') || WT('step_check'), value: 'open' },
    { label: WT('next'), value: true, primary: true }]);
  if (go === 'open') { wizardClosed(); ui.page = 'health'; renderPage(); return; }
  if (!go) return wizardClosed();
  // 3. The 60-second test, or the card's settings without it.
  const gameOk = stepOf('folder').state === 'ok';
  const buttons = [{ label: WT('skip'), value: 'skip' }];
  if (wz.view.can_test && gameOk) buttons.push({ label: WT('run'), value: 'run', primary: true });
  else buttons[0].primary = true;
  go = await modal(h('div.wz-page', h('div.card-title', WT('title')), stepsBar('test'), h('p', stepOf('test').text),
    h('p.wz-note', WT('hands_off'))), [{ label: WT('close'), value: null }, ...buttons]);
  if (!go) return wizardClosed();
  if (go === 'skip') {
    wz.view = await api().tune_skip();
    return owlTuneResults(true);
  }
  return tuneRun();
}

function wizardClosed() {
  wz.inWizard = false;
}

async function tuneRun() {
  const r = await api().tune_run();
  if (!r || r.error) return message((r && r.error) || '?');
  wz.status = r.text || '';
  modal(h('div.wz-page', h('div.card-title', WT('title')), wz.view ? stepsBar('test') : null,
    h('p#wz-status', wz.status), h('p.wz-note', WT('hands_off'))), [{ label: WT('stop'), value: 'stop', danger: true }], true)
    .then(v => { if (v === 'stop') api().tune_stop(); });
}

// -- the results page (the wizard's step 4, and Advanced > Setup > Test results) ----------------------

function resultBody(inWizard) {
  const v = wz.view;
  const last = v.last;
  const parts = [h('div.card-title', inWizard ? WT('title') : WT('results'))];
  if (inWizard) parts.push(stepsBar('result'));
  if (!last) {
    parts.push(h('p', WT('none')));
    return h('div.wz-page', parts);
  }
  parts.push(h('div.wz-note', `${last.date} · OWL ${last.owl} · ${last.gpu || ''}`
    + (last.hz ? ` · ${WT('screen', { hz: WT('hz', { hz: last.hz }) })}` : '')));
  if (last.tested) parts.push(h('div.wz-note', last.tested));
  parts.push(h('div.wz-pick', last.pick));
  (last.lines || []).forEach((line, i) => {
    const kind = (last.line_kinds || [])[i] || '';
    parts.push(h(`div.wz-line${kind === 'estimate' ? '.estimate' : ''}`, { 'data-est': WT('estimate') }, line));
  });
  if (v.pack_offer && !last.applied) parts.push(h('div.wz-note', WT('pack_offer')));
  if ((v.changed || []).length) parts.push(h('div.wz-note', WT('changed', { what: v.changed.join('; ') })));
  if ((v.history || []).length) {
    parts.push(h('div.card-title', { style: 'margin-top:14px' }, WT('history')), h('table.wz-table',
      h('tr', ['col_date', 'col_pc', 'col_settings', 'col_fps', 'col_low'].map(k => h('th', WT(k)))),
      v.history.map(e => h('tr', h('td', e.date), h('td', e.gpu || ''),
        h('td', (e.pick || '') + (e.applied ? ` (${WT('applied_yes')})` : '')),
        h('td', e.measure && e.measure.fps != null ? e.measure.fps.toFixed(0) : '–'),
        h('td', e.measure && e.measure.low1 != null ? e.measure.low1.toFixed(0) : '–')))));
  }
  return h('div.wz-page', parts);
}

async function owlTuneResults(inWizard) {
  if (!inWizard || !wz.view) wz.view = await api().wizard_view();
  if (!wz.view) return;
  const last = wz.view.last;
  const buttons = [{ label: inWizard ? WT('keep') : WT('close'), value: 'keep' }];
  if (last) buttons.push({ label: WT('copy'), value: 'copy' });
  if (wz.view.can_undo && !inWizard) buttons.push({ label: WT('undo'), value: 'undo' });
  if (last && last.apply && !last.applied) buttons.push({ label: WT('use'), value: 'use', primary: true });
  if (!inWizard && wz.view.can_test) buttons.push({ label: WT('run'), value: 'run', primary: !(last && last.apply && !last.applied) });
  const choice = await modal(resultBody(inWizard), buttons);
  switch (choice) {
    case 'copy': {
      const r = await api().tune_summary(last.file);
      if (r && r.text) {
        const copied = await navigator.clipboard.writeText(r.text).then(() => true, () => false);
        if (copied) toast(WT('copied'));
        else await copyByHand(r.text);  // the browser version may refuse the clipboard: the text, marked
      }
      return owlTuneResults(inWizard);
    }
    case 'use': {
      const r = await api().tune_apply(last.file);
      if (!r) return;
      if (r.error) return message(r.error);
      S.values = r.values;
      if (r.pages) S.pages = r.pages;
      if (r.fps) S.fps = r.fps;
      if (r.view) wz.view = r.view;
      renderPage();
      toast(r.text);
      if (inWizard) return wizardDone();
      return;
    }
    case 'undo': {
      const r = await api().tune_undo();
      if (!r) return;
      if (r.error) return message(r.error);
      S = r.state;
      render();
      if (r.ok) toast(r.text); else message(r.text);
      return;
    }
    case 'run':
      return tuneRun();
    case 'keep':
      if (inWizard) return wizardDone();
      return;
  }
}

async function copyByHand(text) {
  const box = h('textarea.wz-copy', { readonly: true, rows: 12 });
  box.value = text;
  const shown = modal(h('div.wz-page', h('div.wz-note', WT('copy_by_hand')), box), [{ label: WT('close'), value: true }]);
  box.focus();
  box.select();
  await shown;
}

async function wizardDone() {
  await api().wizard_finish();
  wz.inWizard = false;
  await modal(h('div.wz-page', h('div.card-title', WT('title')), stepsBar('done'), h('p', stepOf('done').text)),
    [{ label: WT('close'), value: true, primary: true }]);
}

// -- the previous version ------------------------------------------------------------------------------

async function owlGoBack() {
  const info = await api().keep_info();
  if (!info) return;
  if (info.error) return message(info.error);
  if (info.state === 'fetch') {
    const buttons = [{ label: info.cancel, value: false }];
    if (!info.bad) buttons.push({ label: info.go, value: true, primary: true });
    if (!await modal(info.text, buttons)) return;
    const r = await api().keep_fetch();
    if (!r || r.error) return message((r && r.error) || '?');
    return fetchProgress('…', 0);
  }
  let choice = (info.choices[0] || {}).value || 'kept';
  const radios = info.choices.map(c => h('label.wz-choice', h('input', {
    type: 'radio', name: 'wz-settings', value: c.value, checked: c.value === choice ? true : null,
    onchange: () => { choice = c.value; },
  }), c.label));
  const go = await modal(h('div.wz-page', h('p', info.text), radios, h('div.wz-note', info.space)),
    [{ label: info.cancel, value: false }, { label: info.go, value: true, primary: true }]);
  if (!go) return;
  const r = await api().keep_go(choice);
  if (r && r.error) message(r.error);
}

function fetchProgress(text, pct) {
  const root = document.getElementById('modal-root');
  let box = root.querySelector('.wz-fetch');
  if (!box) {
    box = h('div.modal.wz-fetch', h('p.wz-text', ''), h('div.wz-progress', h('div')),
      h('div.buttons', h('button.btn', { onclick: () => api().keep_cancel() }, T('cancel'))));
    root.replaceChildren(h('div.modal-back', box));
  }
  box.querySelector('.wz-text').textContent = text;
  const bar = box.querySelector('.wz-progress');
  bar.style.visibility = pct === null || pct === undefined ? 'hidden' : 'visible';
  if (pct !== null && pct !== undefined) bar.firstChild.style.width = `${pct}%`;
}

// -- 'wave2' events ----------------------------------------------------------------------------------

async function owlWave2Event(data) {
  if (!data) return;
  if (data.kind === 'tune') {
    if (data.running) {
      wz.status = data.text;
      const el = document.getElementById('wz-status');
      if (el) el.textContent = data.text;
      return;
    }
    document.getElementById('modal-root').replaceChildren();
    if (data.view) wz.view = data.view;
    if (data.error) await message(data.error);
    return owlTuneResults(wz.inWizard);
  }
  if (data.kind === 'fetch') {
    if (data.running) return fetchProgress(data.text, data.pct);
    document.getElementById('modal-root').replaceChildren();
    if (data.pages) { S.pages = data.pages; renderPage(); }
    if (data.error) return message(data.error);
    if (data.info) return owlGoBack();
  }
}
