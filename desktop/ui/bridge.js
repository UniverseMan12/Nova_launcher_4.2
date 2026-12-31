// The only door between this page and the Rust launcher. Every call goes to a
// validated command; the page has no file, shell or network access of its own.
const { invoke } = window.__TAURI__.core;
const { listen } = window.__TAURI__.event;
const call = async (name, args) => {
  try { return await invoke(name, args); }
  catch (error) { throw new Error(typeof error === 'string' ? error : error?.message || String(error)); }
};
const subscribe = name => callback => {
  const stop = listen(name, event => callback(event.payload));
  return () => stop.then(unlisten => unlisten());
};
window.launcher = Object.freeze({
  initial: () => call('initial'),
  browse: () => call('browse'),
  downloadGame: () => call('download_game'),
  start: (action, options) => call('start', { action, options }),
  stop: () => call('stop'),
  saveSettings: options => call('save_settings', { options }),
  copyInvite: address => call('copy_invite', { address }),
  acknowledgeChanges: () => call('acknowledge_changes'),
  link: key => call('link', { key }),
  logs: () => call('logs'),
  minimize: () => call('minimize'),
  maximize: () => call('maximize'),
  close: () => call('close'),
  updateCheck: () => call('update_check'),
  updateDownload: () => call('update_download'),
  updateCancel: () => call('update_cancel'),
  updateInstall: () => call('update_install'),
  updatePreference: value => call('update_preference', { value }),
  subscribe: subscribe('launcher:state'),
  subscribeUpdate: subscribe('launcher:update')
});
