import { createScene } from './scene.js';

const $ = id => document.getElementById(id);
const all = selector => document.querySelectorAll(selector);
const launcher = window.launcher;
const calm = matchMedia('(prefers-reduced-motion: reduce)');
const scene = createScene($('scene'));

let mode = 'solo', gameMode = 'classic', busy = false, page = 'play', initialized = false;
let state, displayedInstall, launcherUpdate, updateDismissed = false, releaseChanges;
let sprintAcknowledged = false, sprintSaving = false;

/* ---------- Copy ---------- */
const RULES = {
  classic: { title: ['Brace', 'for impact.'], text: 'The original island, the familiar drop. Your next session starts here.', note: 'Solo practice or a private match with friends.' },
  thanos: { title: ['Wield', 'the power.'], text: 'The whole island. Find the Infinity Gauntlet. Become Thanos.', note: 'Full map, Gauntlet drop and a normal storm. No Showdown respawns. Experimental.' },
  infinity: { title: ['Infinity.', 'Your way.'], text: 'One random Thanos. Ten second chances. A fixed endgame arena.', note: 'Random Thanos, 10 respawns, retained loot and a fixed arena. Experimental.' }
};
const JOIN = { title: ['Drop in', 'together.'], text: 'Your friend is already on the island. Paste their invitation and go.', note: 'Your host chooses the game mode.' };
const NOTES = {
  solo: 'Play on your own. Your mode is preselected in the host window. Click Start server, then Play in Fortnite.',
  host: 'Use the same LAN or VPN. Copy an invitation once hosting starts. When everyone is on the island, click Start Bus in the host window.',
  join: 'You both need Fortnite 4.2 and the same LAN or VPN network.'
};
const thanosNote = 'Thanos is preselected in the host window. Click Start server, then Play in Fortnite. Start the bus when everyone is ready.';
const showdownNote = 'Click Start server in the host window. Once everyone has joined the island, click Start Bus. The server chooses Thanos automatically.';

/* ---------- Helpers ---------- */
function showError(error) { $('error-text').textContent = error?.message || String(error); $('error-banner').hidden = false; }
function hideError() { $('error-banner').hidden = true; }
async function safely(action) { try { return await action(); } catch (error) { showError(error); } }
function headline(lines, text) {
  const signature = lines.join('|') + text;
  if ($('hero-title').dataset.signature === signature) return;
  $('hero-title').dataset.signature = signature;
  $('hero-title').setAttribute('aria-label', lines.join(' '));
  $('hero-title').replaceChildren(...lines.map(line => {
    const row = document.createElement('span'), inner = document.createElement('span');
    row.className = 'line'; inner.textContent = line; row.append(inner); return row;
  }));
  const next = $('hero-description').cloneNode(false); next.textContent = text; $('hero-description').replaceWith(next);
}
function icon(name) {
  const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg'), use = document.createElementNS('http://www.w3.org/2000/svg', 'use');
  use.setAttribute('href', `#i-${name}`); svg.setAttribute('aria-hidden', 'true'); svg.append(use); return svg;
}

/* ---------- Settings ---------- */
function settingsInput() {
  const autoSprint = $('auto-sprint').checked;
  return { autoSprint, ...(autoSprint && sprintAcknowledged ? { autoSprintBetaAcknowledged: 1 } : {}), mode, gameMode, gamePath: $('game-path').value, host: $('host-address').value };
}
function saveSettings() {
  if (initialized && !busy && !sprintSaving) return safely(() => launcher.saveSettings(settingsInput()));
}
function renderSprint() {
  $('sprint-state').textContent = $('auto-sprint').checked ? 'Beta enabled. Switch it off and restart Fortnite if movement glitches.' : 'Off. Your normal sprint controls are used.';
  $('auto-sprint').disabled = $('sprint-beta-enable').disabled = busy || sprintSaving;
  $('sprint-beta-cancel').disabled = sprintSaving;
}
function cancelSprint() { if (sprintSaving) return; $('sprint-beta').close(); $('auto-sprint').focus(); }
async function setSprint(enabled) {
  if (busy || sprintSaving) return;
  const previous = $('auto-sprint').checked, acknowledged = sprintAcknowledged;
  $('auto-sprint').checked = sprintAcknowledged = enabled; sprintSaving = true; renderSprint();
  try {
    if (await launcher.saveSettings(settingsInput()) !== true) throw new Error('Settings could not be saved while a session is starting.');
    $('sprint-beta').close(); $('sprint-beta-error').textContent = '';
  } catch (error) {
    $('auto-sprint').checked = previous; sprintAcknowledged = acknowledged;
    if ($('sprint-beta').open) $('sprint-beta-error').textContent = error.message; else showError(error);
  } finally { sprintSaving = false; renderSprint(); $('auto-sprint').focus(); }
}
$('auto-sprint').onchange = () => {
  const enabling = $('auto-sprint').checked;
  // The switch stays off until the warning is explicitly accepted and saved.
  $('auto-sprint').checked = !enabling;
  if (!enabling) return setSprint(false);
  $('sprint-beta-error').textContent = ''; $('sprint-beta').showModal(); $('sprint-beta-cancel').focus();
};
$('sprint-beta-cancel').onclick = cancelSprint;
$('sprint-beta-enable').onclick = () => setSprint(true);
$('sprint-beta').addEventListener('cancel', event => { event.preventDefault(); cancelSprint(); });

function updateFolder() {
  const value = $('game-path').value.trim();
  $('install-title').textContent = value ? 'Fortnite 4.2' : 'Already have Fortnite 4.2?';
  $('install-subtitle').textContent = value || 'Select your existing game folder.';
  $('install-subtitle').title = value;
  $('edit-folder').textContent = value ? 'Change folder' : 'Choose folder';
  renderPlay(); saveSettings();
}
const browseFolder = () => safely(async () => { const chosen = await launcher.browse(); if (chosen) { $('game-path').value = chosen; updateFolder(); } });

/* ---------- Navigation ---------- */
function placeMark() {
  const active = document.querySelector('.nav.active');
  active.parentElement.style.setProperty('--x', `${active.offsetLeft}px`);
  active.parentElement.style.setProperty('--w', `${active.offsetWidth}px`);
}
function showPage(name) {
  page = name; document.body.dataset.page = name;
  all('.page').forEach(el => {
    const shown = el.id === `page-${name}`;
    if (shown && el.hidden) { el.classList.remove('enter'); void el.offsetWidth; el.classList.add('enter'); }
    el.hidden = !shown;
  });
  all('.nav').forEach(el => {
    el.classList.toggle('active', el.dataset.page === name);
    if (el.dataset.page === name) el.setAttribute('aria-current', 'page'); else el.removeAttribute('aria-current');
  });
  $(`page-${name}`).scrollTop = 0;
  placeMark(); renderScene();
}
function renderScene() {
  const name = page !== 'play' || mode === 'join' ? 'rift' : gameMode;
  document.body.dataset.scene = name;
  scene.show(name); scene.shift(page === 'play' ? 0 : .10);
}

/* ---------- Play ---------- */
function selectMode(value) {
  mode = value;
  all('.mode').forEach((el, index) => {
    const selected = el.dataset.mode === mode; el.classList.toggle('selected', selected); el.setAttribute('aria-pressed', selected);
    if (selected) el.parentElement.style.setProperty('--at', index);
  });
  $('join-row').hidden = mode !== 'join';
  renderPlay(); if (state) renderAddresses(); saveSettings();
}
function selectRules(value) { gameMode = value; renderPlay(); saveSettings(); }
function renderPlay() {
  const joining = mode === 'join', copy = joining ? JOIN : RULES[gameMode], missing = !$('game-path').value.trim();
  all('[data-rules]').forEach(el => {
    const selected = !joining && el.dataset.rules === gameMode;
    el.classList.toggle('selected', selected); el.setAttribute('aria-pressed', selected); el.disabled = busy || joining;
  });
  if (!busy) headline(copy.title, copy.text);
  $('rules-description').textContent = copy.note;
  $('mode-note').textContent = joining ? NOTES.join : gameMode === 'infinity' ? showdownNote : gameMode === 'thanos' ? thanosNote : NOTES[mode];
  $('launch-label').textContent = missing ? 'Download Fortnite 4.2' : joining ? 'Join friend' : mode === 'host' ? 'Host & play' : 'Launch Fortnite';
  $('launch-hint').textContent = missing ? '8.3 GiB download, 32 GiB free space' : joining ? 'Your host must be running first.' : 'Components are prepared automatically.';
  renderScene();
}
async function start(action) {
  hideError();
  const missing = !$('game-path').value.trim();
  if (action === 'launch' && missing) { showPage('play'); await launcher.downloadGame(); return; }
  if (missing) { showPage('setup'); $('game-path').focus(); throw new Error('Choose your Fortnite folder first.'); }
  if (action === 'launch' && mode === 'join' && !$('host-address').value.trim()) { showPage('play'); $('host-address').focus(); throw new Error('Enter your host’s VPN or LAN IPv4 address.'); }
  await launcher.start(action, settingsInput());
  showPage(action === 'launch' ? 'play' : 'activity');
}

/* ---------- The drop: real startup stages from the session engine ---------- */
const HOSTING = ['Game check', 'Components', 'Backend', 'Host window', 'Server', 'Fortnite'];
const GUEST = ['Game check', 'Components', 'Backend', 'Fortnite'];
// [message start, stage name, finished]
const PROGRESS = [
  ['Checking your installation', 'Game check'], ['Preparing launcher files', 'Game check'], ['Preparing components', 'Components'], ['Components ready', 'Components', true],
  ['Starting backend', 'Backend'], ['Backend ready', 'Backend', true], ['Opening server settings', 'Host window'], ['Choose a playlist', 'Host window'],
  ['Starting server', 'Server'], ['Server listening', 'Server', true], ['Starting Fortnite', 'Fortnite'], ['Fortnite ready', 'Fortnite', true]
];
let route = '';
function pointAt(fraction) {
  const path = $('route-done'), point = path.getPointAtLength(path.getTotalLength()*fraction);
  return [point.x/640*100, point.y];
}
function renderDrop() {
  const downloading = state.action === 'download', messages = state.events.map(event => event.message || '');
  const has = start => messages.some(message => message.startsWith(start));
  const ready = has('Fortnite ready.'), choosing = !ready && has('Choose a playlist') && !has('Starting server');
  $('route').hidden = downloading;
  if (state.phase === 'stopping') headline(['Heading', 'back.'], state.message);
  else if (downloading) headline(['Gearing', 'up.'], 'Fortnite 4.2 is on its way. Keep the launcher open while it installs.');
  else if (ready) headline(["You're", 'in.'], has('Fortnite ready. Press Play when') ? 'Press Play in Fortnite when your host is ready.' : mode === 'host' ? 'Press Play in the lobby. Click Start Bus in the host window when everyone is on the island.' : 'Press Play in the Fortnite lobby. Keep the launcher open while you play.');
  else if (choosing) headline(['Your', 'move.'], 'Your mode is selected in the host window. Click Start server there to continue.');
  else headline(['Hold', 'tight.'], state.action === 'launch' ? 'Getting your island ready. This takes longer the first time.' : 'Checking your launcher files. Follow along in Activity.');
  if (downloading) return;
  const stops = state.action !== 'launch' ? HOSTING.slice(0, 2) : mode === 'join' ? GUEST : HOSTING;
  if (route !== stops.join()) {
    route = stops.join();
    $('route-stops').replaceChildren(...stops.map((name, index) => {
      const stop = document.createElement('div'), label = document.createElement('span'), [x, y] = pointAt(index/(stops.length - 1));
      stop.className = 'stop'; stop.style.left = `${x}%`; stop.style.top = `${y}px`; label.textContent = name; stop.append(label); return stop;
    }));
  }
  let at = 0, finished = false;
  for (const message of messages) {
    if (/^Fortnite .+ verified$/.test(message)) finished = true;
    const match = PROGRESS.find(([start]) => message.startsWith(start));
    const index = match ? stops.indexOf(match[1]) : -1;
    if (index >= at) { at = index; finished = Boolean(match[2]); }
  }
  [...$('route-stops').children].forEach((stop, index) => {
    stop.classList.toggle('done', index < at || index === at && finished); stop.classList.toggle('now', index === at && !finished);
  });
  const fraction = at/(stops.length - 1), [x, y] = pointAt(fraction);
  $('glider').style.left = `${x}%`; $('glider').style.top = `${y}px`;
  $('route-done').style.setProperty('--at', fraction);
}

let speed = 0, sample;
const STAGES = { downloading: 'Downloading', retrying: 'Connection interrupted, resuming', verifying: 'Checking download', inspecting: 'Checking archive', extracting: 'Unpacking game', checking: 'Verifying Fortnite 4.2' };
function renderDownload() {
  $('download-progress').hidden = state.action !== 'download' || !busy;
  const transfer = state.progress, gib = value => (value/1024**3).toFixed(2);
  $('download-rate').textContent = '';
  if (transfer?.total > 0) {
    const percent = Math.min(100, Math.max(0, transfer.received/transfer.total*100));
    $('download-bar').value = percent; $('download-percent').textContent = `${Math.floor(percent)}%`;
    $('download-progress').style.setProperty('--p', percent/100);
    const amount = transfer.stage === 'extracting' ? '' : `, ${gib(transfer.received)} / ${gib(transfer.total)} GiB`;
    $('download-info').textContent = busy ? `${STAGES[transfer.stage] || 'Installing'}: ${percent.toFixed(1)}%${amount}` : state.message;
    const now = performance.now();
    if (transfer.stage !== 'downloading' || sample && transfer.received < sample.received) { sample = undefined; speed = 0; }
    else if (!sample) sample = { now, received: transfer.received };
    else if (now - sample.now >= 1000) {
      const current = (transfer.received - sample.received)/(now - sample.now)*1000;
      speed = speed ? speed*.75 + current*.25 : current; sample = { now, received: transfer.received };
    }
    if (busy && speed > 1024) {
      const minutes = Math.ceil((transfer.total - transfer.received)/speed/60);
      $('download-rate').textContent = `${(speed/1024**2).toFixed(1)} MiB/s, about ${minutes >= 60 ? `${Math.floor(minutes/60)} h ${minutes%60} min` : `${minutes} min`} left`;
    }
  } else {
    $('download-bar').removeAttribute('value'); $('download-percent').textContent = ''; $('download-progress').style.setProperty('--p', 0);
    $('download-info').textContent = transfer && busy ? STAGES[transfer.stage] || 'Installing...' : state.message;
  }
  if (state.phase === 'stopping') $('download-info').textContent = state.message;
}
function renderAddresses() {
  $('addresses').hidden = mode !== 'host' || !state.busy || !state.addresses.length;
  const signature = JSON.stringify([state.busy, state.phase === 'stopping', state.addresses]);
  if ($('addresses').dataset.signature === signature) return;
  $('addresses').dataset.signature = signature;
  const cards = state.addresses.map(address => {
    const item = document.createElement('div'), details = document.createElement('div'), title = document.createElement('strong'), ip = document.createElement('span'), copy = document.createElement('button');
    item.className = 'address'; title.textContent = address.name; ip.textContent = address.address; copy.textContent = 'Copy invite';
    copy.disabled = !state.busy || state.phase === 'stopping'; copy.setAttribute('aria-label', `Copy invitation for ${address.name}`);
    copy.onclick = () => safely(async () => { await launcher.copyInvite(address.address); copy.textContent = 'Copied'; });
    details.append(title, ip); item.append(details, copy); return item;
  });
  const hint = document.createElement('p'); hint.className = 'address-help';
  hint.textContent = 'Choose your shared VPN or LAN. Send the invitation to your friend; they paste it into Join friend.';
  $('addresses').replaceChildren(...cards, hint);
}
let shownEvents = 0;
function renderActivity() {
  const count = state.events.length;
  $('activity-count').textContent = count; $('activity-count').hidden = !count; placeMark();
  if (!count) return;
  if (count < shownEvents) shownEvents = 0;
  $('activity-list').replaceChildren(...state.events.map((event, index) => {
    const row = document.createElement('div'), time = document.createElement('time'), text = document.createElement('span');
    row.className = `event ${event.state || event.type}${index >= shownEvents ? ' fresh' : ''}`;
    time.textContent = new Date(event.time).toLocaleTimeString('en-GB'); text.textContent = event.message;
    row.append(time, icon(event.type === 'failure' || event.state === 'error' ? 'close' : event.state === 'ok' ? 'check' : event.state === 'warning' ? 'alert' : 'min'), text); return row;
  }));
  if (count !== shownEvents) $('page-activity').scrollTop = $('page-activity').scrollHeight;
  shownEvents = count;
}

/* ---------- State from the launcher ---------- */
function render(next) {
  const wasBusy = busy, wasError = state?.phase === 'error';
  state = next; busy = state.busy;
  if (launcherUpdate) renderUpdate(launcherUpdate);
  if (state.installedPath && state.installedPath !== displayedInstall) { displayedInstall = state.installedPath; $('game-path').value = state.installedPath; updateFolder(); }
  if (busy && !wasBusy) $('hero-title').dataset.signature = '';
  $('lobby').hidden = busy; $('drop').hidden = !busy;
  for (const el of all('.mode, #game-path, #host-address, #browse, #check, #prepare, #launch, #edit-folder')) el.disabled = busy;
  renderPlay(); renderSprint();
  if (busy && $('sprint-beta').open && !sprintSaving) cancelSprint();
  if (busy) renderDrop();
  renderDownload(); renderAddresses(); renderActivity();
  $('stop').hidden = !busy; $('stop').disabled = state.phase === 'stopping';
  $('stop').textContent = state.action === 'download' ? 'Cancel installation' : 'Stop session';
  const playing = busy && state.events.some(event => event.message?.startsWith('Fortnite ready.')), failed = state.phase === 'error';
  $('top-status').textContent = failed ? 'Needs attention' : state.phase === 'stopping' ? 'Stopping' : playing ? 'In session' : busy && state.action === 'download' ? 'Installing' : busy ? 'Getting ready' : 'Ready';
  const pill = document.querySelector('.status-pill'); pill.classList.toggle('error', failed); pill.classList.toggle('working', busy && !failed);
  const meaningful = state.events.filter(event => !event.message?.startsWith('Keep this window open.')).at(-1)?.message;
  $('status-message').textContent = busy && !failed && state.phase !== 'stopping' ? meaningful || state.message : state.message;
  $('status-message').title = $('status-message').textContent;
  if (failed && !wasError) showError(state.message);
  if (!failed && busy) hideError();
  scene.fall(busy && !playing && state.action === 'launch' ? 1 : busy && !playing ? .35 : 0);
  // Leave the graphics card to Fortnite once it is running and in front.
  rest();
}
function rest() {
  const playing = state?.busy && state.events.some(event => event.message?.startsWith('Fortnite ready.'));
  scene.rest(Boolean(playing && !document.hasFocus()));
}
addEventListener('focus', rest); addEventListener('blur', rest);

/* ---------- Updates and changelog ---------- */
function renderUpdate(value) {
  launcherUpdate = value;
  if (['available','ready','downloading','installing','error'].includes(value.phase) && !updateDismissed) $('launcher-update').hidden = false;
  $('update-title').textContent = value.version ? `NOVA DROP ${value.version}` : 'Launcher updates';
  $('update-message').textContent = value.phase === 'ready' && busy ? 'Update downloaded. Stop your session before restarting the launcher.' : value.message;
  $('update-auto').checked = value.checkOnStart !== false;
  $('update-check').disabled = ['checking','downloading','installing','unsupported'].includes(value.phase);
  $('update-check').hidden = ['ready','available','downloading'].includes(value.phase);
  $('update-download').hidden = !['available','error'].includes(value.phase) || !value.version;
  $('update-install').hidden = value.phase !== 'ready'; $('update-install').disabled = busy;
  $('update-cancel').hidden = $('update-progress').hidden = value.phase !== 'downloading';
  $('update-later').disabled = value.phase === 'installing';
  $('update-later').textContent = ['available','ready'].includes(value.phase) ? 'Later' : 'Close';
  $('update-progress').value = value.total ? Math.round(value.received/value.total*100) : 0;
  const hot = ['available','ready'].includes(value.phase);
  $('open-updates').textContent = hot ? 'Update available' : 'Updates'; $('open-updates').classList.toggle('hot', hot);
}
function showChanges() {
  if (!releaseChanges) return;
  $('changelog-version').textContent = releaseChanges.version;
  $('changelog-items').replaceChildren(...releaseChanges.changes.map((change, index) => {
    const item = document.createElement('section'), title = document.createElement('h3'), text = document.createElement('p');
    title.textContent = change.title; text.textContent = change.text; item.style.animationDelay = `${.12 + index*.08}s`; item.append(title, text); return item;
  }));
  if (!$('changelog').open) $('changelog').showModal();
  $('changelog-done').focus();
}
async function closeChanges() {
  try { await launcher.acknowledgeChanges(); $('changelog-error').textContent = ''; $('changelog').close(); }
  catch (error) { $('changelog-error').textContent = error.message; }
}

/* ---------- Events ---------- */
all('[data-page]').forEach(el => { if (el.matches('button')) el.onclick = () => showPage(el.dataset.page); });
all('[data-mode]').forEach(el => { el.onclick = () => selectMode(el.dataset.mode); });
all('[data-link]').forEach(el => { el.onclick = () => safely(() => launcher.link(el.dataset.link)); });
all('[data-rules]').forEach(el => {
  el.onclick = () => selectRules(el.dataset.rules);
  el.addEventListener('pointermove', event => {
    if (calm.matches || el.disabled) return;
    const box = el.getBoundingClientRect();
    el.style.setProperty('--ry', `${((event.clientX - box.left)/box.width - .5)*9}deg`); el.style.setProperty('--rx', `${(.5 - (event.clientY - box.top)/box.height)*9}deg`);
  });
  el.addEventListener('pointerleave', () => { el.style.setProperty('--rx', '0deg'); el.style.setProperty('--ry', '0deg'); });
});
$('edit-folder').onclick = $('browse').onclick = browseFolder;
$('back-play').onclick = () => showPage('play');
$('game-path').oninput = updateFolder;
$('host-address').oninput = saveSettings;
for (const action of ['launch','check','prepare']) $(action).onclick = () => safely(() => start(action));
$('stop').onclick = () => safely(() => launcher.stop());
$('open-logs').onclick = () => safely(() => launcher.logs());
for (const action of ['minimize','maximize','close']) $(action).onclick = () => safely(() => launcher[action]());
$('error-close').onclick = hideError;
$('open-updates').onclick = () => { updateDismissed = !$('launcher-update').hidden; $('launcher-update').hidden = updateDismissed; };
$('update-later').onclick = () => { updateDismissed = true; $('launcher-update').hidden = true; };
$('update-check').onclick = () => { updateDismissed = false; safely(() => launcher.updateCheck()); };
$('update-download').onclick = () => { updateDismissed = false; safely(() => launcher.updateDownload()); };
$('update-cancel').onclick = () => safely(() => launcher.updateCancel());
$('update-install').onclick = () => safely(() => launcher.updateInstall());
$('update-auto').onchange = () => safely(() => launcher.updatePreference($('update-auto').checked));
$('open-changelog').onclick = showChanges;
$('changelog-close').onclick = $('changelog-done').onclick = closeChanges;
$('changelog').addEventListener('cancel', event => { event.preventDefault(); closeChanges(); });
addEventListener('resize', placeMark);
// This is an app window: no browser menu over it, except for copying text.
addEventListener('contextmenu', event => { if (!event.target.closest('input') && !getSelection().toString()) event.preventDefault(); });

launcher.subscribe(render);
launcher.subscribeUpdate(renderUpdate);
setTimeout(() => { $('startup').hidden = true; }, calm.matches ? 0 : 1650);
document.fonts.ready.then(placeMark);
safely(async () => {
  const initial = await launcher.initial(), saved = initial.settings;
  renderUpdate(initial.update); releaseChanges = initial.whatsNew;
  $('app-version').textContent = initial.version;
  $('game-path').value = saved.gamePath || ''; $('host-address').value = saved.host || '';
  sprintAcknowledged = saved.autoSprintBetaAcknowledged === 1;
  $('auto-sprint').checked = saved.autoSprint === true && sprintAcknowledged;
  gameMode = saved.gameMode in RULES ? saved.gameMode : 'classic';
  selectMode(saved.mode in NOTES ? saved.mode : 'solo');
  showPage('play'); updateFolder(); render(initial); initialized = true;
  if (releaseChanges?.show) showChanges();
});
