// Runs the real interface against tests/ui/mock-tauri.js. The Rust commands have
// their own tests; scripts/smoke-launcher.mjs covers both together on Windows.
import { test, expect } from '@playwright/test';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url)), ui = path.resolve(here, '../../desktop/ui');
const mock = fs.readFileSync(path.join(here, 'mock-tauri.js'), 'utf8').replace(/^\/\/.*$/gm, '').trim();
const { security } = JSON.parse(fs.readFileSync(path.resolve(here, '../../launcher/tauri.conf.json'), 'utf8')).app;
const commands = page => page.evaluate(() => mock.calls.map(([name]) => name));
const last = (page, name) => page.evaluate(name => mock.calls.filter(call => call[0] === name).at(-1)?.[1], name);
const event = (message, state = 'info') => ({ type: 'status', state, message, time: '2026-12-31T12:00:00.000Z' });

async function open(page, options = {}, motion = 'reduce') {
  const errors = []; page.on('pageerror', error => errors.push(error.message));
  page.on('console', message => { if (/Content Security Policy|shader/i.test(message.text())) errors.push(message.text()); });
  await page.emulateMedia({ reducedMotion: motion });
  await page.route('http://launcher.test/**', route => {
    const file = path.join(ui, new URL(route.request().url()).pathname);
    return fs.existsSync(file) ? route.fulfill({ path: file, headers: { 'content-security-policy': security.csp } }) : route.fulfill({ status: 404 });
  });
  await page.addInitScript(`(${mock})(${JSON.stringify(options)})`);
  await page.goto('http://launcher.test/index.html');
  await expect(page.locator('#app-version')).toHaveText('0.5.0');
  return errors;
}
const game = { settings: { mode: 'solo', gameMode: 'classic', gamePath: 'C:/Games/Fortnite-4.2', host: '' } };

test('Auto-Sprint needs explicit acceptance every time and keeps focus', async ({ page }) => {
  await open(page, game);
  await page.locator('nav [data-page=setup]').click();
  await expect(page.locator('#sprint-known-issues')).toContainText('moonwalking');
  const toggle = page.locator('#auto-sprint'), dialog = page.locator('#sprint-beta');
  await toggle.click();
  await expect(toggle).not.toBeChecked(); await expect(page.locator('#sprint-beta-cancel')).toBeFocused();
  await page.locator('#sprint-beta-cancel').click();
  await expect(toggle).toBeFocused(); await expect(toggle).not.toBeChecked();
  await toggle.click(); await page.keyboard.press('Escape'); await expect(dialog).toBeHidden();
  await toggle.click(); await page.evaluate(() => { mock.failSave = true; }); await page.locator('#sprint-beta-enable').click();
  await expect(page.locator('#sprint-beta-error')).toContainText('read-only'); await expect(toggle).not.toBeChecked();
  await page.evaluate(() => { mock.failSave = false; }); await page.locator('#sprint-beta-enable').click();
  await expect(dialog).toBeHidden(); await expect(toggle).toBeChecked();
  expect((await last(page, 'save_settings')).options).toMatchObject({ autoSprint: true, autoSprintBetaAcknowledged: 1 });
  await toggle.click(); await expect(toggle).not.toBeChecked();
  expect((await last(page, 'save_settings')).options.autoSprintBetaAcknowledged).toBeUndefined();
  await toggle.click(); await expect(dialog).toBeVisible();
  await page.evaluate(() => mock.state({ busy: true, phase: 'launch', action: 'launch' }));
  await expect(dialog).toBeHidden(); await expect(toggle).toBeDisabled();
});

test('the changelog appears after an upgrade, once, and can be reopened', async ({ page }) => {
  await open(page, { ...game, showChanges: true });
  await expect(page.locator('#changelog')).toBeVisible(); await expect(page.locator('#changelog')).toContainText('Rebuilt in Rust');
  await page.locator('#changelog-done').click(); await expect(page.locator('#changelog')).toBeHidden();
  await page.reload(); await expect(page.locator('#app-version')).toHaveText('0.5.0'); await expect(page.locator('#changelog')).toBeHidden();
  await page.locator('#open-changelog').click(); await expect(page.locator('#changelog')).toBeVisible();
  await page.keyboard.press('Escape'); await expect(page.locator('#changelog')).toBeHidden(); await expect(page.locator('#open-changelog')).toBeFocused();
});

test('updates show each phase, wait for the session and stay out of the way', async ({ page }) => {
  await open(page, game);
  const panel = page.locator('#launcher-update'), update = value => page.evaluate(value => mock.update(value), value);
  await expect(panel).toBeHidden();
  await page.locator('#open-updates').click(); await expect(page.locator('#update-check')).toBeDisabled();
  await page.locator('#update-auto').uncheck(); expect((await last(page, 'update_preference')).value).toBe(false);
  await update({ phase: 'available', version: '0.5.1', message: 'NOVA DROP 0.5.1 is available.' });
  await expect(page.locator('#update-download')).toBeVisible(); await expect(page.locator('#update-install')).toBeHidden();
  await page.locator('#update-later').click(); await expect(panel).toBeHidden(); await expect(page.locator('#open-updates')).toHaveText('Update available');
  await page.locator('#open-updates').click();
  await update({ phase: 'downloading', version: '0.5.1', received: 25, total: 100, message: 'Downloading the launcher update...' });
  await expect(page.locator('#update-progress')).toHaveJSProperty('value', 25); await expect(page.locator('#update-cancel')).toBeVisible();
  await update({ phase: 'ready', version: '0.5.1', message: 'Update downloaded.' }); await expect(page.locator('#update-install')).toBeEnabled();
  await page.evaluate(() => mock.state({ busy: true, phase: 'launch', action: 'launch' }));
  await expect(page.locator('#update-install')).toBeDisabled(); await expect(page.locator('#update-message')).toContainText('Stop your session');
});

test('game modes, squads and the join rules behave and persist', async ({ page }) => {
  await open(page, game);
  await page.locator('[data-rules=thanos]').click(); await expect(page.locator('#rules-description')).toContainText('No Showdown respawns'); await expect(page.locator('#mode-note')).toContainText('Thanos is preselected');
  await page.locator('[data-rules=infinity]').click(); await expect(page.locator('#rules-description')).toContainText('10 respawns'); await expect(page.locator('#mode-note')).toContainText('click Start Bus');
  expect((await last(page, 'save_settings')).options.gameMode).toBe('infinity');
  await page.locator('[data-mode=host]').click(); await expect(page.locator('#launch-label')).toHaveText('Host & play');
  await page.locator('[data-mode=join]').click();
  for (const card of await page.locator('[data-rules]').all()) await expect(card).toBeDisabled();
  await expect(page.locator('#rules-description')).toContainText('Your host chooses');
  await page.locator('#launch').click(); await expect(page.locator('#error-banner')).toContainText('IPv4'); await expect(page.locator('#host-address')).toBeFocused();
  await page.locator('#host-address').fill('FN42:25.1.2.3');
  await page.reload();
  await expect(page.locator('#host-address')).toHaveValue('FN42:25.1.2.3'); await expect(page.locator('[data-mode=join]')).toHaveAttribute('aria-pressed', 'true');
  await page.locator('[data-mode=solo]').click(); await expect(page.locator('[data-rules=infinity]')).toHaveAttribute('aria-pressed', 'true');
});

test('without a game the main button downloads, and choosing a folder unlocks launching', async ({ page }) => {
  await open(page);
  await expect(page.locator('#launch-label')).toHaveText('Download Fortnite 4.2');
  await page.locator('#launch').click(); expect(await commands(page)).toContain('download_game'); await expect(page.locator('#error-banner')).toBeHidden();
  await page.locator('nav [data-page=setup]').click(); await page.locator('.advanced summary').click(); await page.locator('#check').click();
  await expect(page.locator('#error-banner')).toContainText('Choose your Fortnite folder'); await expect(page.locator('#game-path')).toBeFocused();
  await page.locator('nav [data-page=play]').click(); await page.evaluate(() => { mock.folder = 'C:/Existing Fortnite'; }); await page.locator('#edit-folder').click();
  await expect(page.locator('#launch-label')).toHaveText('Launch Fortnite'); await page.locator('#launch').click();
  expect(await last(page, 'start')).toMatchObject({ action: 'launch', options: { gamePath: 'C:/Existing Fortnite' } });
});

test('the glider follows real startup steps and hosts can copy an invitation', async ({ page }) => {
  await open(page, { settings: { ...game.settings, mode: 'host' } });
  const events = [event('Checking your installation...', 'pending'), event('Fortnite 4.2 verified', 'ok'), event('Preparing components...', 'pending'), event('Components ready', 'ok'), event('Starting backend...', 'pending')];
  const show = value => page.evaluate(value => mock.state({ busy: true, phase: 'launch', action: 'launch', ...value }), value);
  await show({ events }); await expect(page.locator('.route .stop.now')).toHaveText('Backend'); await expect(page.locator('.route .stop.done')).toHaveCount(2);
  events.push(event('Backend ready', 'ok'), event('Opening server settings...', 'pending'), event('Choose a playlist in the host window, then click Start server.'));
  await show({ events }); await expect(page.locator('#hero-title')).toHaveAttribute('aria-label', 'Your move.'); await expect(page.locator('#hero-description')).toContainText('Start server');
  events.push(event('Starting server...', 'pending'), event('Server listening', 'ok'), event('Starting Fortnite...', 'pending'), event('Fortnite ready. Press Play in the lobby.', 'ok'), event('Keep this window open. Use Stop session to close the game.'));
  await show({ events, addresses: [{ name: 'Hamachi', address: '25.1.2.3' }] });
  await expect(page.locator('.route .stop.done')).toHaveCount(6); await expect(page.locator('#status-message')).toContainText('Press Play'); await expect(page.locator('#top-status')).toHaveText('In session');
  await page.getByRole('button', { name: 'Copy invitation for Hamachi' }).click(); expect(await last(page, 'copy_invite')).toEqual({ address: '25.1.2.3' });
  await page.locator('#stop').click(); expect(await commands(page)).toContain('stop');
  await page.evaluate(() => mock.state({ busy: false, phase: 'complete', action: 'launch', message: 'All done.' }));
  await expect(page.locator('#addresses')).toBeHidden(); await expect(page.locator('#launch')).toBeVisible();
});

test('download progress, cancelling and the installed folder', async ({ page }) => {
  await open(page);
  const progress = { stage: 'downloading', received: 1024**3, total: 8*1024**3 };
  await page.evaluate(progress => mock.state({ busy: true, phase: 'download', action: 'download', message: 'Downloading', progress }), progress);
  await expect(page.locator('#download-bar')).toHaveJSProperty('value', 12.5); await expect(page.locator('#download-percent')).toHaveText('12%'); await expect(page.locator('#download-info')).toContainText('1.00 / 8.00 GiB');
  await expect(page.locator('#stop')).toHaveText('Cancel installation'); await expect(page.locator('#launch')).toBeHidden();
  await page.evaluate(() => mock.state({ busy: false, phase: 'complete', action: 'download', message: 'Fortnite 4.2 installed. Ready to launch.', installedPath: 'C:/Games/Fortnite-4.2' }));
  await expect(page.locator('#launch-label')).toHaveText('Launch Fortnite'); await expect(page.locator('#game-path')).toHaveValue('C:/Games/Fortnite-4.2'); await expect(page.locator('#status-message')).toContainText('installed');
});

test('errors are shown as text, stay dismissed and never run markup', async ({ page }) => {
  await open(page, game);
  const failed = { busy: false, phase: 'error', action: 'check', message: '<img src=x onerror=window.pwned=1>', events: [{ type: 'failure', message: '<b>broken</b>', time: '2026-12-31T12:00:00.000Z' }] };
  await page.evaluate(value => mock.state(value), failed);
  await expect(page.locator('#error-banner')).toContainText('<img'); expect(await page.locator('#error-banner img, #activity-list b').count()).toBe(0); expect(await page.evaluate(() => window.pwned)).toBeUndefined();
  await page.locator('#error-close').click(); await page.evaluate(value => mock.state(value), failed); await expect(page.locator('#error-banner')).toBeHidden();
  await expect(page.locator('#top-status')).toHaveText('Needs attention');
});

test('motion: startup clears by itself, scenes animate, and the GPU rests during a match', async ({ page }) => {
  const errors = await open(page, game, 'no-preference');
  await expect(page.locator('#startup')).toBeHidden({ timeout: 4000 });
  const drawn = () => page.evaluate(() => Number(document.getElementById('scene').dataset.drawn || 0));
  await expect.poll(drawn).toBeGreaterThan(3);
  await page.locator('[data-rules=thanos]').click(); await expect(page.locator('body')).toHaveAttribute('data-scene', 'thanos');
  const before = await drawn();
  // The mode change is the heaviest picture, and busy test PCs draw it on a shared CPU.
  await expect.poll(drawn, { timeout: 15000 }).toBeGreaterThan(before + 2);
  await page.evaluate(value => { document.hasFocus = () => false; mock.state({ busy: true, phase: 'launch', action: 'launch', events: [value] }); }, event('Fortnite ready. Press Play in the lobby.', 'ok'));
  await page.waitForTimeout(400); const resting = await drawn(); await page.waitForTimeout(600); expect(await drawn() - resting).toBeLessThanOrEqual(1);
  expect(errors).toEqual([]);
});

test('reduced motion skips the intro and draws a still scene', async ({ page }) => {
  const errors = await open(page, game);
  await expect(page.locator('#startup')).toBeHidden();
  await page.waitForTimeout(500); const drawn = () => page.evaluate(() => document.getElementById('scene').dataset.drawn);
  const count = await drawn(); expect(Number(count)).toBeGreaterThan(0); await page.waitForTimeout(500); expect(await drawn()).toBe(count);
  expect(errors).toEqual([]);
});

for (const [width, height] of [[940, 700], [1200, 820], [1600, 1000]]) test(`every page fits ${width}x${height}`, async ({ page }) => {
  await page.setViewportSize({ width, height }); await open(page, game);
  const shot = name => page.screenshot({ path: `test-results/${name}-${width}.png` });
  const fits = async () => { expect(await page.evaluate(() => [...document.querySelectorAll('.page:not([hidden])'), document.documentElement].every(el => el.scrollWidth <= el.clientWidth))).toBe(true); };
  for (const mode of ['solo', 'host', 'join']) {
    await page.locator(`[data-mode=${mode}]`).click(); await fits();
    await expect(page.locator('#launch')).toBeInViewport({ ratio: 1 }); await expect(page.locator('#edit-folder')).toBeInViewport({ ratio: 1 }); await expect(page.locator('#hero-title')).toBeInViewport({ ratio: 1 });
    expect(await page.locator('#page-play').evaluate(el => el.scrollHeight <= el.clientHeight)).toBe(true);
    await shot(`play-${mode}`);
  }
  await page.locator('nav [data-page=setup]').click(); await fits(); await page.locator('#auto-sprint').click(); await expect(page.locator('#sprint-beta-enable')).toBeInViewport(); await shot('sprint'); await page.locator('#sprint-beta-cancel').click(); await shot('settings');
  await page.evaluate(events => mock.state({ busy: true, phase: 'launch', action: 'launch', events, addresses: [{ name: 'Hamachi', address: '25.1.2.3' }, { name: 'Ethernet', address: '192.168.1.20' }] }), [event('Fortnite 4.2 verified', 'ok'), event('Starting server...', 'pending')]);
  await page.locator('nav [data-page=play]').click(); await fits(); await expect(page.locator('#stop')).toBeInViewport({ ratio: 1 }); await shot('drop');
  await page.locator('nav [data-page=activity]').click(); await fits(); await shot('activity');
});
