// The Rust launcher validates first (launcher/src/settings.rs); this check keeps
// the session engine safe on its own. Bump when the experimental behavior or its known risks materially change.
export const AUTO_SPRINT_BETA_ACKNOWLEDGEMENT = 1;

export function validateOptions(value) {
  if (!value || typeof value !== 'object' || !['solo', 'host', 'join'].includes(value.mode)) throw new Error('Choose Solo, Host or Join.');
  if (typeof value.gamePath !== 'string' || !value.gamePath.trim() || value.gamePath.length > 2048) throw new Error('Choose the folder containing FortniteGame and Engine.');
  const host = String(value.host ?? '').trim();
  if (host.length > 64) throw new Error('The host address is too long.');
  const gameMode = value.gameMode ?? 'classic';
  if (!['classic', 'thanos', 'infinity'].includes(gameMode)) throw new Error('Choose Classic, Thanos or Infinity Showdown.');
  if (value.autoSprint !== undefined && typeof value.autoSprint !== 'boolean') throw new Error('Invalid Auto-Sprint setting.');
  if (value.autoSprint === true && value.autoSprintBetaAcknowledged !== AUTO_SPRINT_BETA_ACKNOWLEDGEMENT) throw new Error('Auto-Sprint is an experimental beta. Enable it in Settings after reading the warning.');
  return { autoSprint: value.autoSprint === true, ...(value.autoSprint === true ? {autoSprintBetaAcknowledged:AUTO_SPRINT_BETA_ACKNOWLEDGEMENT} : {}), mode: value.mode, gamePath: value.gamePath.trim(), host, gameMode };
}
