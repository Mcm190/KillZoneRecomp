// "Your last session" (launcher/kzsf_session.py): one card on the Home page of both looks, in plain words, from
// the newest game.log. S.last_session comes with the state and again when the game closes ('last_session').
'use strict';

function lastSessionCard() {
  const s = S.last_session;
  if (!s || !s.text) return null;
  return h(`section.card.last-session.${s.tone || 'info'}`,
    h('div.card-head', h('div', h('div.card-title', s.title), s.when ? h('div.card-sub', s.when) : null)),
    h('div.card-help', h('div.ls-text', s.text), s.try ? h('div.ls-try', s.try) : null,
      s.old ? h('div.ls-old', s.old) : null));
}
