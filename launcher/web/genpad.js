// "Set up a controller" (launcher/kzsf_genpad.py, B33): a pad SDL has no mapping for is taught one control at a time.
// app.js calls owlGenpad() from the Controller page (action 'genpad_open'); the steps' words come from the launcher.
'use strict';

async function owlGenpad() {
  const info = await api().genpad_state();
  if (!info) return;
  if (info.error) return message(info.error);
  let target = '';
  if (info.pads.length) {
    const body = h('div', h('div.card-title', T('genpad_label')), h('p', T('genpad_help')),
      h('ul.support-list', info.pads.map(p => h('li', h('b', p.name), ' ', p.saved ? T('genpad_status_saved') : T('genpad_status_unmapped')))));
    const buttons = [{ label: T('cancel'), value: null }];
    info.pads.forEach(p => buttons.push({ label: p.name, value: p.guid, primary: !p.saved }));
    target = await modal(body, buttons, true);
    if (target === null) return;
  }
  const first = await api().genpad_start(target);
  if (!first || first.error) return message((first && first.error) || '');
  const root = document.getElementById('modal-root');
  const say = h('p.gp-step', ''), note = h('div.gp-note', ''), bar = h('div.progress-bar', { style: 'width:0%' });
  const save = h('button.btn.primary', { disabled: true, onclick: () => finish('save') }, T('genpad_save'));
  const finish = async (what) => {
    clearInterval(timer);
    let text = '';
    if (what === 'save') {
      const r = await api().genpad_save();
      text = r && (r.error || r.text);
    } else api().genpad_cancel();
    root.replaceChildren();
    if (text) message(text);
  };
  const show = (s) => {
    say.textContent = s.waiting ? s.message : (s.step || s.message);
    note.textContent = s.waiting ? '' : (s.step ? s.message : '');
    bar.style.width = `${Math.round(100 * s.index / s.total)}%`;
    save.disabled = !s.can_save;
  };
  const poll = async () => { const r = await api().genpad_poll(); if (r && r.state) show(r.state); };
  const act = async (name) => { const r = await api()[name](); if (r && r.state) show(r.state); };
  root.replaceChildren(h('div.modal-back', h('div.modal', h('div.card-title', T('genpad_label')), say, note,
    h('div.progress', bar),
    h('div.buttons', h('button.btn', { onclick: () => finish('cancel') }, T('cancel')),
      h('button.btn', { onclick: () => act('genpad_back') }, T('genpad_back')),
      h('button.btn', { onclick: () => act('genpad_skip') }, T('genpad_skip')), save))));
  show(first.state);
  const timer = setInterval(poll, 250);
}
