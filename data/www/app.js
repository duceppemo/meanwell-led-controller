/* LED controller web UI - vanilla JS, talks to the /api endpoints */
const $ = s => document.querySelector(s);
const $$ = s => [...document.querySelectorAll(s)];
const COLORS = ['#f6c344', '#4fc3f7', '#ff7b7b', '#7ddc8a', '#c792ea', '#ffab70', '#64ffda', '#f48fb1'];
const TZ = [
  ['Eastern (New York / Montreal)', 'EST5EDT,M3.2.0,M11.1.0'],
  ['Central (Chicago / Winnipeg)', 'CST6CDT,M3.2.0,M11.1.0'],
  ['Mountain (Denver / Edmonton)', 'MST7MDT,M3.2.0,M11.1.0'],
  ['Arizona (no DST)', 'MST7'],
  ['Pacific (Los Angeles / Vancouver)', 'PST8PDT,M3.2.0,M11.1.0'],
  ['Alaska', 'AKST9AKDT,M3.2.0,M11.1.0'],
  ['Hawaii', 'HST10'],
  ['Atlantic (Halifax)', 'AST4ADT,M3.2.0,M11.1.0'],
  ['Newfoundland', 'NST3:30NDT,M3.2.0,M11.1.0'],
  ['UTC', 'UTC0'],
  ['UK / Ireland / Portugal', 'GMT0BST,M3.5.0/1,M10.5.0'],
  ['Central Europe', 'CET-1CEST,M3.5.0,M10.5.0/3'],
  ['Eastern Europe', 'EET-2EEST,M3.5.0/3,M10.5.0/4'],
  ['India', 'IST-5:30'],
  ['China / Singapore', 'CST-8'],
  ['Japan / Korea', 'JST-9'],
  ['Australia East (Sydney)', 'AEST-10AEDT,M10.1.0,M4.1.0/3'],
  ['Australia East (Brisbane, no DST)', 'AEST-10'],
  ['New Zealand', 'NZST-12NZDT,M9.5.0,M4.1.0/3'],
];

let cfg = null, prof = null, st = null, selProf = 0, selCh = 0, manualTimer = null;

/* ---------------- helpers ---------------- */
async function api(path, body, method) {
  // X-Requested-With marks the call as coming from this page: the firmware rejects
  // state-changing requests without it, so a page on another site cannot send them.
  const o = { method: method || (body ? 'POST' : 'GET'), headers: { 'X-Requested-With': 'ledctrl' } };
  if (body) { o.headers['Content-Type'] = 'application/json'; o.body = JSON.stringify(body); }
  const ac = new AbortController(), to = setTimeout(() => ac.abort(), 6000);
  o.signal = ac.signal;
  let r;
  try { r = await fetch('/api/' + path, o); }
  catch (e) { throw new Error(e.name === 'AbortError' ? 'The controller did not answer' : 'Cannot reach the controller'); }
  finally { clearTimeout(to); }
  let j = null; try { j = await r.json(); } catch (e) { }
  if (!r.ok) throw new Error((j && j.error) || r.statusText);
  return j;
}
function toast(msg, err, ms) {
  const t = $('#toast'); t.textContent = msg; t.className = 'show' + (err ? ' err' : '');
  clearTimeout(t._t); t._t = setTimeout(() => t.className = '', ms || 2600);
}
const fail = e => toast(e.message || String(e), true);
// a save the controller took, but with parts refused (a pin already in use, a bad hostname)
// or kept (pins from another board's backup): show that instead of a plain "saved"
function savedToast(msg, r) {
  const extra = [r && r.note, r && r.warning].filter(Boolean).join('. ');
  if (extra) toast(msg + ', but: ' + extra, !!(r && r.warning), 8000); else toast(msg);
}
function hhmm(m) { m = ((Math.round(m) % 1440) + 1440) % 1440; return String(Math.floor(m / 60)).padStart(2, '0') + ':' + String(m % 60).padStart(2, '0'); }
// Display units from Settings → Units. The API and the config always use 24 h and °C.
const is12 = () => !!(cfg && cfg.units && cfg.units.clock === '12h');
const isF = () => !!(cfg && cfg.units && cfg.units.temp === 'F');
const tUnit = () => isF() ? '°F' : '°C';
const cToU = c => isF() ? c * 9 / 5 + 32 : c;
function h12(h) { return ((h % 12) || 12) + ''; }
// minutes since midnight as shown to the user (hhmm() stays 24 h: it feeds <input type="time">)
function clk(m) {
  m = ((Math.round(m) % 1440) + 1440) % 1440;
  const h = Math.floor(m / 60), mm = String(m % 60).padStart(2, '0');
  return is12() ? h12(h) + ':' + mm + (h < 12 ? ' AM' : ' PM') : String(h).padStart(2, '0') + ':' + mm;
}
// the controller's "YYYY-MM-DD HH:MM:SS"
function nowText(s) {
  const m = /^(.*) (\d\d):(\d\d):(\d\d)$/.exec(s || '');
  if (!m || !is12()) return s;
  return m[1] + ' ' + h12(+m[2]) + ':' + m[3] + ':' + m[4] + (+m[2] < 12 ? ' AM' : ' PM');
}
function toMin(s) { const [h, m] = (s || '0:0').split(':').map(Number); return (h * 60 + m) % 1440; }
const esc = s => String(s == null ? '' : s).replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' })[c]);
function fmt(v, d = 0) { return (v == null || isNaN(v)) ? '–' : Number(v).toFixed(d); }
function getPath(o, p) { return p.split('.').reduce((a, k) => a == null ? a : a[k], o); }
function setPath(o, p, v) { const ks = p.split('.'); let a = o; for (let i = 0; i < ks.length - 1; i++) { if (a[ks[i]] == null) a[ks[i]] = {}; a = a[ks[i]]; } a[ks[ks.length - 1]] = v; }
function bindForm(root, obj) {
  root.querySelectorAll('[data-k]').forEach(el => {
    const v = getPath(obj, el.dataset.k);
    if (el.type === 'checkbox') el.checked = !!v;
    else if ('temp' in el.dataset) {
      // shown in the chosen unit; the unit is remembered so readForm converts back correctly
      el.dataset.unit = isF() ? 'F' : 'C';
      el.value = v == null ? '' : Math.round(cToU(v) * 10) / 10;
    } else el.value = v == null ? '' : v;
  });
  root.querySelectorAll('.tu').forEach(e => e.textContent = tUnit());
}
// Browser validation (min, max, step, pattern, minlength) never runs because the forms are
// not submitted, so check it here. Returns false and points at the first bad field.
function formValid(root) {
  for (const el of root.querySelectorAll('input, select')) {
    if (!el.checkValidity()) {
      const lbl = el.closest('label'), name = lbl ? lbl.textContent.trim().split('\n')[0] : (el.getAttribute('aria-label') || el.dataset.k);
      toast((name || 'A field') + ': ' + el.validationMessage, true);
      el.focus();
      return false;
    }
  }
  return true;
}
// Body for POST /api/config. Leaves out values other controls own, so saving a form never
// rolls them back to what they were when the page loaded: Wi-Fi network and password (set
// with Connect), master level (dashboard slider), the acclimation start (Start now) and the
// channels' Sync and On / Off switches (dashboard).
function configBody() {
  const b = JSON.parse(JSON.stringify(cfg));
  delete b.master;
  if (b.wifi) { delete b.wifi.ssid; delete b.wifi.pass; }
  if (b.acclimation) delete b.acclimation.startEpoch;
  (b.channels || []).forEach(c => { delete c.sync; delete c.off; });
  return b;
}
function readForm(root, obj) {
  root.querySelectorAll('[data-k]').forEach(el => {
    let v;
    if (el.type === 'checkbox') v = el.checked;
    else if (el.type === 'number' || 'num' in el.dataset) v = el.value === '' ? getPath(obj, el.dataset.k) : Number(el.value);
    else v = el.value;
    if ('temp' in el.dataset && el.dataset.unit === 'F' && el.value !== '') v = Math.round((v - 32) * 5 / 9 * 100) / 100;
    setPath(obj, el.dataset.k, v);
  });
}

// Synced channels act as one: the first of them (the leader) gives the schedule for all.
// isSynced / syncLeader take the channel list of /api/config or of /api/status.
const isSynced = c => !!(c && c.enabled && c.sync);
function syncLeader(chs) { return chs.findIndex(isSynced); }
// the channel whose curve channel i follows
function curveOf(chs, i) { return isSynced(chs[i]) ? syncLeader(chs) : i; }
const liveCh = () => cfg.channels.slice(0, cfg.numChannels);

/* ---------------- tabs ---------------- */
$$('nav button').forEach(b => b.onclick = () => {
  $$('nav button').forEach(x => x.classList.toggle('active', x === b));
  $$('.tab').forEach(x => x.classList.toggle('active', x.id === 'tab-' + b.dataset.tab));
  if (b.dataset.tab === 'sched') drawGraph();
});

/* ---------------- dashboard ---------------- */
function renderStatus() {
  const e = st.engine;
  $('#devName').textContent = st.name;
  $('#clock').textContent = nowText(st.time.now) + (st.time.synced ? '' : st.time.approx ? ' (approx.)' : ' (clock not set)');
  const pm = $('#pillMode');
  pm.textContent = e.mode.toUpperCase() + (e.mode === 'manual' && e.manualSource === 'knob' ? ' · KNOB' : '') +
    (e.modeTimeoutS > 0 ? ' · ' + Math.ceil(e.modeTimeoutS / 60) + ' min' : '');
  pm.className = 'pill m-' + e.mode;
  $('#pillWifi').textContent = st.wifi.connected ? st.wifi.ssid + ' ' + st.wifi.rssi + ' dBm' : st.wifi.ap ? 'AP ' + st.wifi.apSsid : 'offline';
  $('#pillTemp').textContent = st.sensors.temp == null ? 'no temp sensor' : fmt(cToU(st.sensors.temp), 1) + ' ' + tUnit() + (st.sensors.hum != null ? ' · ' + fmt(st.sensors.hum) + ' %RH' : '');
  $$('#modeBtns button').forEach(b => b.classList.toggle('active', b.dataset.mode === e.mode));
  if (document.activeElement !== $('#master')) $('#master').value = st.master;
  $('#masterVal').textContent = fmt(st.master) + ' %';

  const list = $('#chList');
  if (list.children.length !== e.channels.length) {
    list.innerHTML = e.channels.map((c, i) => `<div class="ch">
      <div class="row"><span class="dot" style="background:${COLORS[i]}"></span><b class="nm"></b>
        <button type="button" class="tgl syn" data-i="${i}">Sync</button><button type="button" class="tgl onoff" data-i="${i}"></button>
        <span class="pct"></span></div>
      <div class="bar"><div class="fill" style="background:${COLORS[i]}"></div><div class="tgt"></div></div>
      <input type="range" min="0" max="100" step="1" class="man" data-i="${i}" aria-label="Manual level, ${esc(c.name)}">
      <div class="sub muted small"></div></div>`).join('');
    list.querySelectorAll('.man').forEach(r => r.oninput = () => moveManual(r));
    list.querySelectorAll('.syn').forEach(b => b.onclick = () => setChannels([{ index: +b.dataset.i, sync: !st.engine.channels[b.dataset.i].sync }]));
    list.querySelectorAll('.onoff').forEach(b => b.onclick = () => setChannels([{ index: +b.dataset.i, off: !st.engine.channels[b.dataset.i].off }]));
  }
  // one channel has nothing to sync with, and Off does the same; a channel that was left
  // switched off always shows its button, or it could not be switched on again
  const used = e.channels.filter(c => c.enabled).length, allSync = e.channels.every(c => !c.enabled || c.sync);
  $('#btnSyncAll').style.display = used > 1 ? '' : 'none';
  $('#btnSyncAll').textContent = allSync ? 'Unsync all' : 'Sync all';
  takeSwitches(e.channels);
  e.channels.forEach((c, i) => {
    const d = list.children[i];
    d.querySelector('.nm').textContent = c.name;
    d.querySelector('.pct').textContent = c.off && c.output < 0.5 ? 'off' : fmt(c.output) + ' %';
    const syn = d.querySelector('.syn'), oo = d.querySelector('.onoff');
    syn.style.display = c.enabled && used > 1 ? '' : 'none';
    syn.classList.toggle('on', !!c.sync); syn.setAttribute('aria-pressed', !!c.sync);
    syn.setAttribute('aria-label', 'Sync ' + c.name + ' with the other synced channels');
    oo.style.display = c.enabled && (used > 1 || c.off) ? '' : 'none';
    oo.textContent = c.off ? 'Off' : 'On';
    oo.classList.toggle('on', !c.off); oo.setAttribute('aria-pressed', !c.off);
    oo.setAttribute('aria-label', c.name + ' on');
    d.querySelector('.fill').style.width = c.output + '%';
    d.querySelector('.tgt').style.left = c.target + '%';
    d.querySelector('.sub').textContent = 'driver ' + fmt(c.driver, 1) + ' %' + (c.enabled ? '' : ' · disabled') + (c.enabled && c.off ? ' · switched off' : '');
    const r = d.querySelector('.man');
    r.style.display = e.mode === 'manual' ? '' : 'none';
    if (document.activeElement !== r) r.value = c.manual;
  });

  $('#nowProfile').textContent = e.profile;
  $('#nowMoon').textContent = fmt(e.moon * 100) + ' % illuminated';
  $('#nowCloud').textContent = e.cloud < 0.999 ? 'dimmed to ' + fmt(e.cloud * 100) + ' %' : 'clear';
  $('#nowThermal').textContent = e.shutdown ? 'SHUTDOWN (over temperature)' : e.thermal < 0.999 ? 'dimmed to ' + fmt(e.thermal * 100) + ' %' : 'ok';
  $('#nowAccl').textContent = e.acclimation < 0.999 ? fmt(e.acclimation * 100) + ' %' : 'off / complete';
  $('#nowRelay').textContent = e.relay ? 'on' : 'off';
  $('#btnAcclNow').disabled = !st.time.known;
  $('#btnAcclNow').title = st.time.known ? '' : 'Set the clock first (Settings → Time)';
  $('#btnPreview').textContent = e.mode === 'preview' ? 'Stop preview (' + clk(e.simMinute || 0) + ')' : 'Preview day (60 s)';
  $('#btnStorm').textContent = e.stormS > 0 ? 'Stop storm (' + e.stormS + ' s)' : 'Storm (60 s)';
  if ($('#tab-sched').classList.contains('active')) drawGraph();
  if ($('#tab-sys').classList.contains('active')) renderSys();
}
// Sync and On / Off belong to the dashboard, here and on the panel: take them over from the
// status, so the schedule tab follows a change made somewhere else.
function takeSwitches(chs) {
  if (!cfg) return;
  let changed = false;
  chs.forEach((c, i) => {
    const k = cfg.channels[i]; if (!k) return;
    if (!!k.sync !== !!c.sync) { k.sync = !!c.sync; changed = true; }
    k.off = !!c.off;
  });
  if (changed && prof) renderSched();
}
function setChannels(channels) { return api('channels', { channels }).then(poll).catch(fail); }
$('#btnSyncAll').onclick = () => {
  const chs = st.engine.channels, on = !chs.every(c => !c.enabled || c.sync);
  // a disabled channel is not marked: enabled later, it would take over the group
  setChannels(chs.map((c, index) => ({ index, sync: on && c.enabled })));
};
// a synced slider takes the other synced ones with it
function moveManual(r) {
  const chs = st.engine.channels, v = r.value;
  const move = () => { if (isSynced(chs[r.dataset.i])) $$('#chList .man').forEach(o => { if (isSynced(chs[o.dataset.i])) o.value = v; }); };
  move();
  clearTimeout(manualTimer);
  manualTimer = setTimeout(() => {
    move();   // a status that came in since may have put the others back
    const levels = $$('#chList .man').map(r => Number(r.value));
    api('mode', { mode: 'manual', levels }).catch(fail);
  }, 120);
}
$$('#modeBtns button').forEach(b => b.onclick = () => {
  const body = { mode: b.dataset.mode };
  // start Manual from the level before master scaling: the engine applies master again
  if (b.dataset.mode === 'manual') body.levels = st.engine.channels.map(c => Math.round(c.base != null ? c.base : c.output));
  api('mode', body).then(poll).catch(fail);
});
$('#pause').onchange = e => {
  const s = Number(e.target.value); e.target.value = '';
  if (s) api('mode', { mode: 'off', timeoutS: s }).then(poll).catch(fail);
};
$('#master').onchange = e => api('master', { master: Number(e.target.value) }).then(poll).catch(fail);
$('#master').oninput = e => $('#masterVal').textContent = e.target.value + ' %';
$('#btnPreview').onclick = () => api('preview', st.engine.mode === 'preview' ? { stop: true } : { seconds: 60 }).then(poll).catch(fail);
$('#btnStorm').onclick = () => {
  if (st.engine.stormS > 0) return api('storm', { stop: true }).then(poll).catch(fail);
  if (!cfg.effects.lightning.enabled) return toast('Enable lightning in Effects first', true);
  api('storm', { seconds: 60 }).then(poll).catch(fail);
};

/* ---------------- schedule ---------------- */
function levelAt(pts, t, smooth) {
  const n = pts.length; if (!n) return 0; if (n === 1) return pts[0][1];
  t = ((t % 1440) + 1440) % 1440;
  let a = null, b = null, ta = 0, tb = 0;
  for (let i = 0; i + 1 < n; i++) if (t >= pts[i][0] && t < pts[i + 1][0]) { a = pts[i]; b = pts[i + 1]; ta = a[0]; tb = b[0]; break; }
  if (!a) { a = pts[n - 1]; b = pts[0]; if (t >= a[0]) { ta = a[0]; tb = b[0] + 1440; } else { ta = a[0] - 1440; tb = b[0]; } }
  const span = tb - ta; if (span <= 0) return b[1];
  let f = Math.min(1, Math.max(0, (t - ta) / span));
  if (smooth) f = 0.5 - 0.5 * Math.cos(f * Math.PI);
  return a[1] + (b[1] - a[1]) * f;
}
const curP = () => prof.profiles[selProf];
function ensureProfileShape(p) {
  p.channels = p.channels || [];
  while (p.channels.length < cfg.maxChannels) p.channels.push([]);
  p.channels.forEach(pts => pts.sort((x, y) => x[0] - y[0]));
}
function renderSched() {
  prof.profiles.forEach(ensureProfileShape);
  if (selProf >= prof.profiles.length) selProf = 0;
  if (selCh >= cfg.numChannels) selCh = 0;
  selCh = curveOf(liveCh(), selCh);
  const sel = $('#profSel');
  sel.innerHTML = prof.profiles.map((p, i) => `<option value="${i}">${esc(p.name)}${i === prof.active ? ' ★' : ''}</option>`).join('');
  sel.value = selProf;
  const p = curP();
  $('#profName').value = p.name; $('#profSmooth').checked = !!p.smooth;
  $('#btnActive').disabled = selProf === prof.active;
  $('#btnAddProf').disabled = prof.profiles.length >= cfg.maxProfiles;
  $('#btnDelProf').disabled = prof.profiles.length <= 1;
  // synced channels share one tab, the leader's
  const chs = liveCh(), group = chs.filter(isSynced);
  $('#chTabs').innerHTML = chs.map((c, i) => curveOf(chs, i) !== i ? '' :
    `<button type="button" data-i="${i}" class="${i === selCh ? 'active' : ''}" style="color:${COLORS[i]}">${esc(isSynced(c) ? group.map(x => x.name).join(' + ') : c.name)}</button>`).join('');
  $('#syncInfo').textContent = group.length > 1 ? group.map(c => c.name).join(', ') + ' are synced: one curve for all of them.' : '';
  $$('#chTabs button').forEach(b => b.onclick = () => { selCh = Number(b.dataset.i); renderSched(); });
  const tb = $('#points tbody');
  tb.innerHTML = p.channels[selCh].map((pt, i) => `<tr>
    <td><input type="time" value="${hhmm(pt[0])}" data-i="${i}" class="pt-t" aria-label="Point ${i + 1} time"></td>
    <td><input type="number" min="0" max="100" step="1" value="${Math.round(pt[1] * 10) / 10}" data-i="${i}" class="pt-l" aria-label="Point ${i + 1} level %"></td>
    <td><button type="button" class="secondary pt-x" data-i="${i}" aria-label="Delete point ${i + 1}">✕</button></td></tr>`).join('');
  // Chromium fires change on every typed segment of a time input: update the graph only,
  // and re-sort / rebuild the table once the field loses focus.
  tb.querySelectorAll('.pt-t').forEach(el => {
    el.onchange = () => { if (el.value) { p.channels[selCh][el.dataset.i][0] = toMin(el.value); drawGraph(); } };
    el.onblur = () => renderSched();
  });
  tb.querySelectorAll('.pt-l').forEach(el => el.onchange = () => { p.channels[selCh][el.dataset.i][1] = Math.min(100, Math.max(0, Number(el.value))); drawGraph(); });
  tb.querySelectorAll('.pt-x').forEach(el => el.onclick = () => { p.channels[selCh].splice(el.dataset.i, 1); renderSched(); });
  $('#btnAddPt').disabled = p.channels[selCh].length >= cfg.maxPoints;
  drawGraph();
}
function drawGraph() {
  if (!prof || !cfg) return;
  const cv = $('#graph'), dpr = window.devicePixelRatio || 1;
  const W = cv.clientWidth || 600, H = 260;
  if (cv.width !== W * dpr) { cv.width = W * dpr; cv.height = H * dpr; }
  const g = cv.getContext('2d'); g.setTransform(dpr, 0, 0, dpr, 0, 0);
  g.clearRect(0, 0, W, H);
  const L = 34, R = 10, T = 10, B = 22, w = W - L - R, h = H - T - B;
  const X = m => L + m / 1440 * w, Y = l => T + h - l / 100 * h;
  g.strokeStyle = '#2a3441'; g.fillStyle = '#8b98a5'; g.font = '11px system-ui'; g.lineWidth = 1;
  for (let hr = 0; hr <= 24; hr += 3) { g.beginPath(); g.moveTo(X(hr * 60), T); g.lineTo(X(hr * 60), T + h); g.stroke(); g.textAlign = 'center'; g.fillText(is12() ? h12(hr) + (hr % 24 < 12 ? 'a' : 'p') : String(hr).padStart(2, '0'), X(hr * 60), H - 6); }
  for (let l = 0; l <= 100; l += 25) { g.beginPath(); g.moveTo(L, Y(l)); g.lineTo(L + w, Y(l)); g.stroke(); g.textAlign = 'right'; g.fillText(l, L - 5, Y(l) + 4); }
  const p = curP();
  for (let c = 0; c < cfg.numChannels; c++) {
    if (!cfg.channels[c].enabled || curveOf(liveCh(), c) !== c) continue;
    const pts = p.channels[c]; if (!pts.length) continue;
    g.strokeStyle = COLORS[c]; g.lineWidth = c === selCh ? 2.5 : 1.2; g.globalAlpha = c === selCh ? 1 : 0.55;
    g.beginPath();
    for (let x = 0; x <= w; x += 2) { const m = x / w * 1440, y = Y(levelAt(pts, m, p.smooth)); x === 0 ? g.moveTo(L + x, y) : g.lineTo(L + x, y); }
    g.stroke();
    if (c === selCh) { g.fillStyle = COLORS[c]; pts.forEach(pt => { g.beginPath(); g.arc(X(pt[0]), Y(pt[1]), 4.5, 0, 7); g.fill(); }); }
  }
  g.globalAlpha = 1;
  if (st && st.time && (st.time.known || st.engine.mode === 'preview')) {
    const m = st.engine.mode === 'preview' ? st.engine.simMinute : st.time.minute;
    g.strokeStyle = '#ff6b6b'; g.lineWidth = 1.5; g.setLineDash([4, 3]);
    g.beginPath(); g.moveTo(X(m), T); g.lineTo(X(m), T + h); g.stroke(); g.setLineDash([]);
  }
}
$('#graph').onclick = ev => {
  const cv = $('#graph'), r = cv.getBoundingClientRect();
  const L = 34, R = 10, T = 10, B = 22, w = r.width - L - R, h = r.height - T - B;
  const m = Math.min(1435, Math.round(Math.max(0, (ev.clientX - r.left - L) / w * 1440) / 5) * 5);
  const l = Math.round(Math.min(100, Math.max(0, (T + h - (ev.clientY - r.top)) / h * 100)));
  const pts = curP().channels[selCh];
  if (pts.length >= cfg.maxPoints) return toast('Max ' + cfg.maxPoints + ' points', true);
  pts.push([m, l]); renderSched();
};
$('#profSel').onchange = e => { selProf = Number(e.target.value); renderSched(); };
$('#profName').onchange = e => { curP().name = e.target.value.slice(0, 19) || 'Profile'; renderSched(); };
$('#profSmooth').onchange = e => { curP().smooth = e.target.checked; drawGraph(); };
$('#btnAddPt').onclick = () => { const pts = curP().channels[selCh]; const last = pts.length ? pts[pts.length - 1] : [600, 50]; pts.push([(last[0] + 60) % 1440, last[1]]); renderSched(); };
$('#btnCopyAll').onclick = () => { const p = curP(), src = p.channels[selCh]; for (let c = 0; c < cfg.maxChannels; c++) if (c !== selCh) p.channels[c] = src.map(pt => [...pt]); renderSched(); toast('Curve copied to all channels'); };
function wizardPts() {
  const rs = toMin($('#wzRise').value), ramp = Math.max(1, Number($('#wzRamp').value)), se = toMin($('#wzSet').value), pk = Math.min(100, Math.max(1, Number($('#wzPeak').value)));
  return [[rs, 0], [(rs + ramp) % 1440, pk], [((se - ramp) % 1440 + 1440) % 1440, pk], [se, 0]];
}
$('#btnWzCh').onclick = () => { curP().channels[selCh] = wizardPts(); renderSched(); };
$('#btnWzAll').onclick = () => { const p = curP(); for (let c = 0; c < cfg.maxChannels; c++) p.channels[c] = wizardPts(); renderSched(); };
$('#btnAddProf').onclick = () => { prof.profiles.push({ name: 'Profile ' + (prof.profiles.length + 1), smooth: true, channels: [] }); selProf = prof.profiles.length - 1; renderSched(); };
$('#btnDelProf').onclick = () => {
  if (!confirm('Delete profile "' + curP().name + '"?')) return;
  prof.profiles.splice(selProf, 1);
  if (prof.active >= prof.profiles.length) prof.active = prof.profiles.length - 1;
  else if (prof.active > selProf) prof.active--;
  selProf = Math.min(selProf, prof.profiles.length - 1); renderSched();
};
// Synced channels follow the leader's curve, so an edited curve is stored for all of them:
// a channel that leaves the group later carries on with the same curve. Profiles whose curve
// was not edited while synced keep each channel's own.
let loadedCurves = new Map();   // profile object -> its curves as loaded, as JSON
function shareCurves(profiles, chs, loaded) {
  const lead = syncLeader(chs);
  if (lead < 0) return;
  for (const p of profiles) {
    const was = loaded.get(p);
    if (was && JSON.stringify(JSON.parse(was)[lead]) === JSON.stringify(p.channels[lead])) continue;
    chs.forEach((c, i) => { if (i !== lead && isSynced(c)) p.channels[i] = p.channels[lead].map(pt => [...pt]); });
  }
}
async function saveProfiles(msg) {
  shareCurves(prof.profiles, liveCh(), loadedCurves);
  try { await api('profiles', prof); toast(msg || 'Schedules saved'); await loadProfiles(); poll(); } catch (e) { fail(e); }
}
$('#btnSaveProf').onclick = () => saveProfiles();
// Only switches the active profile; unsaved curve edits stay unsaved.
$('#btnActive').onclick = async () => {
  try { await api('profiles/active', { index: selProf }); prof.active = selProf; renderSched(); toast('"' + curP().name + '" is now active'); poll(); }
  catch (e) { fail(e); }
};

/* ---------------- effects ---------------- */
function renderFx(bind = true) {
  if (bind) bindForm($('#fxForm'), cfg);
  const a = cfg.acclimation;
  // startEpoch: 0 = never started, 1 = waiting for the clock (the controller stamps it once
  // it knows the time), 2 .. 1599999999 = an uptime stored by 0.3.4, counted as finished,
  // later = a real start time
  if (a.enabled && a.startEpoch === 1) {
    $('#acclInfo').textContent = 'waiting for the clock (' + fmt(a.start) + ' % until then)';
  } else if (a.enabled && a.startEpoch > 1 && a.startEpoch < 1600000000) {
    $('#acclInfo').textContent = 'completed';
  } else if (a.enabled && a.startEpoch) {
    const days = (Date.now() / 1000 - a.startEpoch) / 86400;
    $('#acclInfo').textContent = days >= a.days ? 'completed' : 'day ' + Math.floor(days + 1) + ' of ' + a.days + ' (' + fmt(st ? st.engine.acclimation * 100 : 0) + ' %)';
  } else $('#acclInfo').textContent = '';
}
$('#btnSaveFx').onclick = async () => {
  if (!formValid($('#fxForm'))) return;
  readForm($('#fxForm'), cfg);
  try { savedToast('Effects saved', await api('config', configBody())); await loadConfig('fx'); } catch (e) { fail(e); }
};
$('#btnAcclNow').onclick = async () => {
  if (!formValid($('#fxForm'))) return;
  readForm($('#fxForm'), cfg);
  try {
    await api('acclimation/start', { start: cfg.acclimation.start, days: cfg.acclimation.days });
    // take only the acclimation state from the device, so other unsaved edits stay in the form
    const c = await api('config');
    cfg.acclimation = c.acclimation;
    $('[data-k="acclimation.enabled"]').checked = !!c.acclimation.enabled;
    renderFx(false);
    toast('Acclimation started');
  } catch (e) { fail(e); }
};

/* ---------------- settings ---------------- */
function renderSet() {
  const tz = $('#tzSel');
  if (!tz.options.length) {
    tz.innerHTML = '<option value="">custom…</option>' + TZ.map(t => `<option value="${t[1]}">${t[0]}</option>`).join('');
    tz.onchange = () => { if (tz.value) $('[data-k="time.tz"]').value = tz.value; };
  }
  bindForm($('#setForm'), cfg);
  tz.value = TZ.some(t => t[1] === cfg.time.tz) ? cfg.time.tz : '';
  $('#numCh').max = cfg.maxChannels;
  $('#wfSsid').value = $('#wfSsid').value || cfg.wifi.ssid;
  $('#chTable tbody').innerHTML = cfg.channels.slice(0, cfg.maxChannels).map((c, i) => `<tr>
    <td>${i + 1}</td>
    <td><input type="checkbox" data-k="channels.${i}.enabled" aria-label="Channel ${i + 1} enabled"></td>
    <td><input data-k="channels.${i}.name" maxlength="15" style="min-width:110px" aria-label="Channel ${i + 1} name"></td>
    <td><input type="number" min="-1" max="48" data-k="channels.${i}.pin" aria-label="Channel ${i + 1} GPIO"></td>
    <td><input type="checkbox" data-k="channels.${i}.invert" aria-label="Channel ${i + 1} invert"></td>
    <td><input type="number" min="0" max="100" step="0.5" data-k="channels.${i}.min" aria-label="Channel ${i + 1} minimum %"></td>
    <td><input type="number" min="0" max="100" step="0.5" data-k="channels.${i}.max" aria-label="Channel ${i + 1} maximum %"></td>
    <td><input type="number" min="0.2" max="4" step="0.1" data-k="channels.${i}.gamma" aria-label="Channel ${i + 1} gamma"></td>
    <td><input type="checkbox" data-k="channels.${i}.moon" aria-label="Channel ${i + 1} moonlight"></td>
    <td><input type="checkbox" data-k="channels.${i}.effects" aria-label="Channel ${i + 1} effects"></td></tr>`).join('');
  bindForm($('#chTable'), cfg);
  if (st) {
    $('#wifiState').textContent = st.wifi.connected ? 'connected to ' + st.wifi.ssid + ' (' + st.wifi.ip + ')' : st.wifi.ap ? 'access point mode, not connected' : 'not connected';
    $('#timeState').textContent = st.time.synced ? 'NTP synced' : st.time.approx ? 'approximate (restored / manual)' : 'clock not set';
  }
}
$('#btnSaveSet').onclick = async () => {
  if (!formValid($('#setForm'))) return;
  const units = JSON.stringify(cfg.units);
  readForm($('#setForm'), cfg);
  try {
    savedToast('Settings saved', await api('config', configBody())); await loadConfig('set');
    if (JSON.stringify(cfg.units) !== units) { renderFx(); if (st) renderStatus(); }   // show everything in the new units
  } catch (e) { fail(e); }
};
$('#btnScan').onclick = async () => {
  $('#wifiState').textContent = 'scanning…';
  try {
    // the first call starts a scan, which takes up to ~4 s; ask again until results arrive
    let nets = (await api('wifi/scan')).networks;
    for (let i = 0; i < 6 && !nets.length; i++) { await new Promise(r => setTimeout(r, 1500)); nets = (await api('wifi/scan')).networks; }
    nets.sort((a, b) => b.rssi - a.rssi);
    const seen = new Set();
    const list = nets.filter(n => n.ssid && !seen.has(n.ssid) && seen.add(n.ssid));
    $('#scanList').innerHTML = list.map(n => `<button type="button" data-ssid="${esc(n.ssid)}"><span>${n.secure ? '🔒 ' : ''}${esc(n.ssid)}</span><span class="muted">${n.rssi} dBm</span></button>`).join('') || '<div class="muted">nothing found, try again</div>';
    $$('#scanList button[data-ssid]').forEach(d => d.onclick = () => { $('#wfSsid').value = d.dataset.ssid; $('#wfPass').focus(); });
    $('#wifiState').textContent = list.length + ' networks';
  } catch (e) { fail(e); }
};
$('#btnConnect').onclick = async () => {
  const ssid = $('#wfSsid').value.trim(); if (!ssid) return toast('SSID required', true);
  let res;
  try { res = await api('wifi', { ssid, pass: $('#wfPass').value }); } catch (e) { return fail(e); }
  cfg.wifi.ssid = ssid;
  watchWifi(ssid, res.attempt);
};
// Follows a connection attempt and says how it ended. Over the access point the page can
// lose the controller for a few seconds: when it joins the network, the access point moves
// to that network's channel and the phone has to reconnect to it.
async function watchWifi(ssid, attempt) {
  const box = $('#wifiResult'), btn = $('#btnConnect');
  const say = (html, cls) => { box.className = 'wres' + (cls ? ' ' + cls : ''); box.innerHTML = html; };
  const viaAp = st && st.wifi.ap && location.hostname === st.wifi.apIp;
  const host = cfg.device.hostname + '.local';
  btn.disabled = true;
  say('Connecting to <b>' + esc(ssid) + '</b>…');
  const t0 = Date.now(); let seen = Date.now();
  try {
    while (Date.now() - t0 < 60000) {
      await new Promise(r => setTimeout(r, 1500));
      let w;
      try { w = (await api('status')).wifi; seen = Date.now(); }
      catch (e) { if (Date.now() - seen > 20000) break; say('Connecting to <b>' + esc(ssid) + '</b>… (waiting for the controller to answer)'); continue; }
      if (attempt && w.attempt < attempt) continue;   // the save has not been applied yet
      if (w.state === 'connected') {
        const ip = w.ip, links = `<a href="http://${esc(ip)}/">http://${esc(ip)}</a> or <a href="http://${esc(host)}/">http://${esc(host)}</a>`;
        if (viaAp) {
          // the countdown runs here, because the controller is out of reach once its setup network is gone
          const closeAt = Date.now() + (w.apClosesInS >= 0 ? w.apClosesInS : 60) * 1000;
          const done = how => { clearInterval(tick); say(`✓ Connected to <b>${esc(ssid)}</b>. ${how} Rejoin <b>${esc(ssid)}</b> on this device and open ${links}.`, 'ok'); };
          say(`✓ Connected to <b>${esc(ssid)}</b>. Its address there: ${links}.<br>` +
            `This setup network closes in <b id="apLeft"></b> s. Then rejoin <b>${esc(ssid)}</b> on this device and open the address above. ` +
            `The IP works even where <code>.local</code> names do not (some Android phones).` +
            '<br><button type="button" id="btnApClose" class="secondary">Close the setup network now</button>', 'ok');
          const tick = setInterval(() => {
            const el = $('#apLeft'); if (!el) return clearInterval(tick);   // the box shows something else now
            const left = Math.ceil((closeAt - Date.now()) / 1000);
            if (left <= 0) return done('The setup network has closed.');
            el.textContent = left;
          }, 500);
          $('#apLeft').textContent = Math.ceil((closeAt - Date.now()) / 1000);
          $('#btnApClose').onclick = () => api('wifi/apclose', null, 'POST').then(() => done('Setup network closed.'))
            // no answer, or one from another device: the phone has already left the setup network
            .catch(e => /not connected/.test(e.message) ? fail(e) : done('The setup network has already closed.'));
        } else say(`✓ Connected to <b>${esc(ssid)}</b>: ${links}.`, 'ok');
        return;
      }
      if (w.state === 'failed') {
        say(`✗ Could not connect to <b>${esc(ssid)}</b>: ${esc(w.reason || 'no answer')}. Check the name and password and press Connect again.` +
          (viaAp ? ' The setup network stays open.' : ''), 'err');
        return;
      }
    }
    say(`Lost contact with the controller. It has probably joined <b>${esc(ssid)}</b>: rejoin that network and open ` +
      `<a href="http://${esc(host)}/">http://${esc(host)}</a> (or find its IP in your router). ` +
      `If it is not there after a minute, it could not connect and its setup network <b>${esc(st ? st.wifi.apSsid : 'LEDctrl-xxxx')}</b> is back.`, 'err');
  } finally { btn.disabled = false; }
}
$('#btnBrowserTime').onclick = () => api('time', { epoch: Math.floor(Date.now() / 1000) }).then(() => { toast('Clock set'); poll(); }).catch(fail);

/* ---------------- system ---------------- */
// Live knob check: turn it and watch the counters. Both levels read 1 at rest with the
// common pin on GND; raw changes without edges means noise, edges without clicks means a
// wiring or steps-per-click problem.
function knobText(k) {
  if (!k || k.a < 0) return 'not configured';
  if (!k.running) return 'pins set but not running (reboot after changing them)';
  return `A=${k.levelA} B=${k.levelB}` + (k.btn >= 0 ? ` push=${k.levelBtn}` : '') +
    ` · ${k.rawChanges} raw changes · ${k.edges} edges (${k.skips} skipped) · ${k.clicks} clicks · ${k.presses} presses`;
}
function renderSys() {
  const up = st.uptimeS, d = Math.floor(up / 86400), hh = Math.floor(up % 86400 / 3600), mm = Math.floor(up % 3600 / 60);
  const rows = [['Firmware', st.fw], ['Uptime', (d ? d + 'd ' : '') + hh + 'h ' + mm + 'm'], ['Free heap', Math.round(st.heap / 1024) + ' kB'],
    ['Hostname', st.wifi.hostname + '.local'], ['IP', st.wifi.ip || st.wifi.apIp || '–'], ['MAC', st.wifi.mac], ['Time', nowText(st.time.now) + ' (' + st.time.tz + ')'],
    ['Temperature from', { sht31: 'SHT31-D (temperature and humidity)', ds18b20: 'DS18B20', external: 'external (posted to the API)' }[st.sensors.source] || 'no sensor'],
    ['Knob', knobText(st.knobDiag)],
    ['Settings storage', st.storageError ? 'a save FAILED since boot (NVS full?), check the serial log' : 'ok'],
    ['Changed at startup', st.bootWarnings || 'nothing']];
  $('#sysInfo').innerHTML = rows.map(r => `<tr><td>${r[0]}</td><td>${esc(r[1])}</td></tr>`).join('');
}
$('#btnReboot').onclick = () => confirm('Reboot the controller?') && api('reboot', null, 'POST').then(() => toast('Rebooting…')).catch(fail);
$('#btnAp').onclick = () => api('wifi/ap', null, 'POST').then(() => toast('Access point started')).catch(fail);
$('#btnFactory').onclick = () => confirm('Erase all settings and schedules? The device restarts in access-point mode.') && api('factory', null, 'POST').then(() => toast('Resetting…')).catch(fail);
$('#btnOta').onclick = () => {
  const f = $('#otaFile').files[0]; if (!f) return toast('Choose a .bin file first', true);
  const type = $('#otaType').value;
  if (!confirm('Upload ' + f.name + ' as ' + (type === 'fs' ? 'filesystem' : 'firmware') + '? The device reboots afterwards.')) return;
  const fd = new FormData(); fd.append('update', f, f.name);
  const xhr = new XMLHttpRequest(), prog = $('#otaProg');
  prog.style.display = ''; prog.value = 0; $('#btnOta').disabled = true;
  xhr.upload.onprogress = ev => { if (ev.lengthComputable) prog.value = ev.loaded / ev.total * 100; };
  xhr.onload = () => {
    $('#btnOta').disabled = false; prog.style.display = 'none';
    if (xhr.status === 200) { toast('Update done, rebooting… the page reloads when the controller is back'); reloadWhenBack(); return; }
    let msg = xhr.responseText; try { msg = JSON.parse(msg).error || msg; } catch (e) { }
    toast('Update failed: ' + msg, true);
  };
  xhr.onerror = () => { $('#btnOta').disabled = false; prog.style.display = 'none'; toast('Upload error', true); };
  xhr.open('POST', '/api/update?type=' + type);
  xhr.setRequestHeader('X-Requested-With', 'ledctrl');
  xhr.send(fd);
};
// After an update or reboot: wait for the device to go away and come back, then reload so
// the browser picks up a new web UI.
async function reloadWhenBack() {
  clearTimeout(pollTimer);
  const t0 = Date.now();
  await new Promise(r => setTimeout(r, 4000));
  while (Date.now() - t0 < 90000) {
    try { await api('status'); location.reload(); return; } catch (e) { }
    await new Promise(r => setTimeout(r, 2000));
  }
  poll();
}
$('#restoreFile').onchange = async e => {
  const f = e.target.files[0]; if (!f) return;
  try {
    const j = JSON.parse(await f.text());
    if (!j.config && !j.profiles) throw new Error('not a backup file');
    if (confirm('Restore settings' + (j.profiles ? ' and schedules' : '') + ' from ' + f.name + '?')) {
      savedToast('Restored', await api('restore', j)); await loadConfig(); await loadProfiles(); poll();
    }
  } catch (err) { fail(err); }
  finally { e.target.value = ''; }
};

/* ---------------- loading / polling ---------------- */
// which = 'fx' or 'set' rebinds only that form, so unsaved edits on the other one survive
async function loadConfig(which) {
  cfg = await api('config');
  if (which !== 'set') renderFx();
  if (which !== 'fx') renderSet();
  if (prof) renderSched();
}
async function loadProfiles() {
  prof = await api('profiles');
  if (cfg) prof.profiles.forEach(ensureProfileShape);
  loadedCurves = new Map(prof.profiles.map(p => [p, JSON.stringify(p.channels)]));
  if (cfg) renderSched();
}
let pollTimer = null, failures = 0, bootWarned = false;
async function poll() {
  clearTimeout(pollTimer);
  try {
    st = await api('status'); failures = 0; renderStatus();
    // stored settings this firmware refused at boot: say so once per page load
    if (st.bootWarnings && !bootWarned) { bootWarned = true; toast('At startup the controller changed some saved settings: ' + st.bootWarnings, true, 10000); }
  }
  catch (e) { failures++; }
  // after two missed polls the values on screen are stale: say so until it answers again
  document.body.classList.toggle('offline', failures >= 2);
  pollTimer = setTimeout(poll, st && st.engine.mode === 'preview' ? 700 : 2000);
}
(async () => {
  try { await loadConfig(); await loadProfiles(); await poll(); }
  catch (e) { fail(e); setTimeout(() => location.reload(), 4000); }
})();
window.addEventListener('resize', drawGraph);
