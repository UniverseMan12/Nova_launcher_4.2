// A stand-in for the Rust side, installed before the page loads. It mirrors the
// command names and replies of launcher/src/main.rs so UI tests run anywhere.
(options => {
  const listeners = {}, calls = [];
  const saved = JSON.parse(sessionStorage.getItem('settings') || 'null') || options.settings || { mode: 'solo', gameMode: 'classic', gamePath: '', host: '', autoSprint: false };
  const update = { phase: 'unsupported', version: null, received: 0, total: 0, message: 'Updates are available in installed and portable Windows builds.', checkOnStart: true };
  const state = { busy: false, phase: 'idle', action: null, message: 'Ready when you are.', events: [], addresses: [], progress: null, installedPath: null, version: '0.5.0' };
  const seen = sessionStorage.getItem('seen');
  const commands = {
    initial: () => ({ ...state, settings: saved, update, whatsNew: { version: '0.5.0', show: Boolean(options.showChanges && !seen), changes: [{ title: 'Rebuilt in Rust', text: 'Smaller and quicker.' }, { title: 'A new look', text: 'Every screen has been redrawn.' }] } }),
    save_settings: ({ options: value }) => { if (window.mock.failSave) throw 'Test settings file is read-only'; Object.assign(saved, value); sessionStorage.setItem('settings', JSON.stringify(value)); return true; },
    acknowledge_changes: () => { sessionStorage.setItem('seen', '1'); return true; },
    browse: () => window.mock.folder, download_game: () => Boolean(window.mock.folder),
    update_preference: ({ value }) => { update.checkOnStart = value; return true; }
  };
  window.mock = {
    calls, saved, folder: null, failSave: false,
    state: value => (listeners['launcher:state'] || []).forEach(run => run({ payload: { ...state, ...value } })),
    update: value => (listeners['launcher:update'] || []).forEach(run => run({ payload: { ...update, ...value } }))
  };
  window.__TAURI__ = {
    core: { invoke: async (name, args) => { calls.push([name, args]); return structuredClone(await (commands[name] || (() => true))(args || {})); } },
    event: { listen: async (name, run) => { (listeners[name] ||= []).push(run); return () => {}; } }
  };
})
