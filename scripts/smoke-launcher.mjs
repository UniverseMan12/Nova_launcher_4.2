// Runs the packaged launcher on an isolated Windows CI runner: first use, a second
// launch, both kinds of in-app update, and the move from the Electron 0.4.5 release.
import assert from 'node:assert/strict';
import fs from 'node:fs/promises';
import http from 'node:http';
import net from 'node:net';
import os from 'node:os';
import path from 'node:path';
import { createHash, randomUUID } from 'node:crypto';
import { spawn, execFile } from 'node:child_process';
import { promisify } from 'node:util';
import { setTimeout as delay } from 'node:timers/promises';
import { chromium, expect } from '@playwright/test';

if (process.env.GITHUB_ACTIONS !== 'true' || process.platform !== 'win32') throw new Error('This installs and updates real launchers, so it runs only on the isolated Windows CI runner.');
const root = process.cwd(), dist = path.join(root, 'dist'), { version } = JSON.parse(await fs.readFile('package.json', 'utf8'));
const temporary = await fs.mkdtemp(path.join(await fs.realpath(os.tmpdir()), 'nova-smoke-'));
const release = kind => path.join(dist, `NOVA-DROP-${version}-x64-${kind}.exe`), fixture = path.join(root, 'build', 'update-fixture.exe');
const LEGACY = '0.4.5', legacyHashes = { nsis: '41430d84b81bcff334411a010761f54235b8830418bec18c7a8aab61ec2412f2', portable: 'd6276f5998515319691b13a9e4d3dee09d1b91d569515a355ca7d19af884c8f4' };
const hash = async file => createHash('sha256').update(await fs.readFile(file)).digest('hex');
const exists = file => fs.access(file).then(() => true, () => false);
const readJson = async file => JSON.parse(await fs.readFile(file, 'utf8'));
const settings = { autoSprint: false, mode: 'host', gameMode: 'infinity', gamePath: 'C:/Games/My Fortnite 4.2', host: '25.1.2.3', multiplayerName: 'Player_abcdef123456' };

async function until(check, message, timeout = 90000) {
  for (const end = Date.now() + timeout; Date.now() < end; await delay(250)) if (await check()) return;
  throw new Error(message);
}
async function freePort() {
  const server = net.createServer(); await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
  const { port } = server.address(); await new Promise(resolve => server.close(resolve)); return port;
}
async function run(file, args, timeout = 180000) {
  // Verbatim, because NSIS needs /D= last and unquoted.
  const child = spawn(file, args, { windowsVerbatimArguments: true, stdio: 'ignore', windowsHide: true, timeout });
  return new Promise((resolve, reject) => { child.once('error', reject); child.once('close', resolve); });
}
async function ps(script, env = {}) {
  const { stdout } = await promisify(execFile)('powershell.exe', ['-NoProfile', '-NonInteractive', '-Command', `[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false);${script}`], { windowsHide: true, encoding: 'utf8', env: { ...process.env, ...env } });
  return stdout.trim();
}
const pids = async folder => JSON.parse(await ps(`ConvertTo-Json -Compress @(Get-CimInstance Win32_Process | Where-Object { $_.ExecutablePath -and $_.ExecutablePath.StartsWith($env:NOVA_FOLDER,'OrdinalIgnoreCase') } | ForEach-Object { [int]$_.ProcessId })`, { NOVA_FOLDER: folder }) || '[]');

async function place(name) {
  const folder = path.join(temporary, `${name} Ü & it's`), data = path.join(folder, 'data'), port = await freePort();
  await fs.mkdir(path.join(data, 'updates'), { recursive: true });
  const env = { ...process.env, LAUNCHER_TEST_DATA: data, WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS: `--remote-debugging-port=${port}` };
  return { folder, data, port, env, cache: path.join(data, 'updates') };
}
const launch = (exe, env) => {
  const child = spawn(exe, [], { env, stdio: 'ignore' });
  return { child, closed: new Promise((resolve, reject) => { child.once('error', reject); child.once('close', resolve); }) };
};
async function attach(port, expected = version) {
  let browser, page;
  await until(async () => {
    try {
      browser = await chromium.connectOverCDP(`http://127.0.0.1:${port}`, { timeout: 3000 });
      page = browser.contexts()[0]?.pages().find(item => item.url().includes('tauri'));
      if (page) return true;
      await browser.close();
    } catch {}
    return false;
  }, 'The launcher window did not open.');
  await expect(page.locator('#app-version')).toHaveText(expected, { timeout: 30000 });
  await expect(page.locator('#startup')).toBeHidden();
  return { browser, page };
}
async function quit({ browser, page }, folder) {
  await page.evaluate(() => { void window.launcher.close(); }).catch(() => {});
  await browser.close().catch(() => {});
  await until(async () => !(await pids(folder)).length, 'The launcher left processes behind after closing.', 30000);
}
async function step(name, action) { const start = Date.now(); await action(); console.log(`PASS (${((Date.now() - start)/1000).toFixed(0)} s): ${name}`); }

async function firstUse() {
  const { folder, data, port, env } = await place('first'), game = path.join(folder, 'game'), exe = path.join(folder, 'NOVA DROP.exe');
  for (const name of ['Engine', 'FortniteGame/Binaries/Win64', 'FortniteGame/Content/Paks']) await fs.mkdir(path.join(game, name), { recursive: true });
  const binary = Buffer.alloc(512); binary.write('MZ'); binary.writeUInt32LE(128, 60); binary.write('PE\0\0', 128); binary.writeUInt16LE(0x8664, 132); binary.write('++Fortnite+Release-4.2-CL-4072250 ', 200);
  await fs.writeFile(path.join(game, 'FortniteGame/Binaries/Win64/FortniteClient-Win64-Shipping.exe'), binary);
  await fs.writeFile(path.join(game, 'FortniteGame/Content/Paks/test.pak'), 'fixture');
  await fs.copyFile(release('portable'), exe);
  const first = launch(exe, env), app = await attach(port), { page } = app;
  const errors = []; page.on('pageerror', error => errors.push(error.message));
  await expect(page.locator('#changelog')).toBeHidden();
  await expect.poll(() => page.evaluate(() => Number(document.getElementById('scene').dataset.drawn || 0)), { timeout: 20000 }).toBeGreaterThan(5);
  await page.screenshot({ path: path.join(dist, 'launcher-preview.png') });
  await page.locator('[data-rules=thanos]').click(); await delay(2500); await page.screenshot({ path: path.join(dist, 'launcher-thanos.png') });
  assert.equal((await readJson(path.join(data, 'settings.json'))).gameMode, 'thanos');

  const engine = async (action, expected, timeout) => {
    await page.locator('nav [data-page=setup]').click();
    if (!await page.locator('.advanced').evaluate(el => el.open)) await page.locator('.advanced summary').click();
    await page.locator(`#${action}`).click();
    await expect(page.locator('#activity-list')).toContainText(expected, { timeout }); await expect(page.locator('#check')).toBeEnabled({ timeout: 30000 });
  };
  await page.locator('nav [data-page=setup]').click(); await page.locator('#game-path').fill(path.join(folder, 'missing'));
  await engine('check', 'missing FortniteGame', 90000);
  await page.locator('nav [data-page=setup]').click(); await page.locator('#game-path').fill(game);
  await engine('check', 'Fortnite 4.2 verified', 45000);
  await engine('prepare', 'Components ready', 180000);
  await expect(page.locator('#error-banner')).toBeHidden();

  assert.equal(await launch(exe, env).closed, 0, 'A second launch must hand over to the open window.');
  assert.equal(first.child.exitCode, null, 'The open launcher was closed by a second launch.');
  await engine('check', 'Fortnite 4.2 verified', 45000);

  await page.locator('nav [data-page=play]').click(); await page.locator('[data-mode=join]').click(); await page.locator('#host-address').fill('8.8.8.8'); await page.locator('#launch').click();
  await expect(page.locator('#error-banner')).toContainText('host Hamachi', { timeout: 30000 });
  assert.match(await page.evaluate(() => window.launcher.start('download', { mode: 'solo', gamePath: 'C:/x' }).catch(error => error.message)), /Unknown action/);
  assert.match(await page.evaluate(() => window.launcher.link('file:///C:/Windows').catch(error => error.message)), /Unknown link/);
  assert.match(await page.evaluate(() => window.__TAURI__.core.invoke('plugin:opener|open_url', { url: 'https://example.com' }).catch(String)), /not allowed/);
  // Closing during work must stop the worker before the launcher exits.
  await page.evaluate(game => { void window.launcher.start('prepare', { mode: 'solo', gamePath: game }).then(() => window.launcher.close()); }, game);
  assert.equal(await Promise.race([first.closed, delay(45000, 'timeout', { ref: false })]), 0);
  await app.browser.close().catch(() => {}); await until(async () => !(await pids(folder)).length, 'Closing during work left processes behind.', 30000);
  assert.deepEqual(errors, []);
}

async function install(installer, folder) {
  assert.equal(await run(installer, ['/S', `/D=${folder}`]), 0, 'Silent installation failed.');
  assert(await exists(path.join(folder, 'NOVA DROP.exe')) && await exists(path.join(folder, 'Uninstall NOVA DROP.exe')));
}
async function verifyUpdated(kind, spot, target) {
  const app = await attach(spot.port);
  await expect(app.page.locator('#launcher-update')).toContainText(`Updated to NOVA DROP ${version}`).catch(async error => {
    // A successful receipt is quiet until the panel is opened.
    await app.page.locator('#open-updates').click(); await expect(app.page.locator('#update-message')).toContainText('Updated to').catch(() => { throw error; });
  });
  await expect(app.page.locator('#game-path')).toHaveValue(settings.gamePath);
  assert.deepEqual(await readJson(path.join(spot.data, 'settings.json')), settings);
  assert.equal(await hash(target), await hash(release('portable')), 'The updated launcher is not the released EXE.');
  assert.equal(await exists(path.join(spot.cache, 'installing.json')), false);
  if (kind === 'nsis') assert.deepEqual((await fs.readdir(path.dirname(target))).sort(), ['NOVA DROP.exe', 'Uninstall NOVA DROP.exe'], 'Old launcher files were left behind.');
  return app;
}

/** The launcher checks, downloads, exits and is replaced by its own update flow. */
async function inAppUpdate(kind) {
  const spot = await place(`update-${kind}`), target = path.join(spot.folder, 'My launcher', 'NOVA DROP.exe');
  await fs.mkdir(path.dirname(target), { recursive: true });
  if (kind === 'nsis') await install(release('nsis'), path.dirname(target));
  // Same program with a local release feed and an older reported version.
  await fs.copyFile(fixture, target);
  await fs.writeFile(path.join(spot.data, 'settings.json'), JSON.stringify(settings));
  const file = release(kind), name = path.basename(file), size = (await fs.stat(file)).size, base = `https://github.com/UniverseMan12/Nova_launcher_4.2/releases/download/v${version}`;
  const sums = `${await hash(file)}  ${name}\n`, feed = JSON.stringify({ tag_name: `v${version}`, draft: false, prerelease: false, assets: [{ name, size, browser_download_url: `${base}/${name}` }, { name: 'SHA256SUMS.txt', size: sums.length, browser_download_url: `${base}/SHA256SUMS.txt` }] });
  const server = http.createServer(async (request, response) => { response.end(request.url === '/latest' ? feed : request.url === '/SHA256SUMS.txt' ? sums : await fs.readFile(file)); });
  await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
  try {
    const old = launch(target, { ...spot.env, LAUNCHER_TEST_FEED: `http://127.0.0.1:${server.address().port}`, LAUNCHER_TEST_VERSION: '0.4.9' });
    const { browser, page } = await attach(spot.port, '0.4.9');
    // An existing profile without a history shows the changelog; accept it first.
    await page.locator('#changelog-done').click();
    await page.locator('#open-updates').click(); await page.locator('#update-check').click(); await expect(page.locator('#update-message')).toContainText('is available', { timeout: 30000 });
    await page.screenshot({ path: path.join(dist, 'launcher-updates.png') });
    await page.locator('#update-download').click(); await expect(page.locator('#update-install')).toBeEnabled({ timeout: 60000 });
    await page.locator('#update-install').click();
    assert.equal(await Promise.race([old.closed, delay(90000, 'timeout', { ref: false })]), 0, 'The old launcher did not close for its update.');
    await browser.close().catch(() => {});
    const app = await verifyUpdated(kind, spot, target);
    await expect(app.page.locator('#changelog')).toBeVisible(); await app.page.screenshot({ path: path.join(dist, 'launcher-changelog.png') });
    await quit(app, spot.folder);
  } finally { server.close(); server.closeAllConnections(); }
  if (kind === 'portable') {
    const backups = (await fs.readdir(path.dirname(target))).filter(item => item.includes('.nova-backup-'));
    assert.equal(backups.length, 1); assert.equal(await hash(path.join(path.dirname(target), backups[0])), await hash(fixture));
  } else {
    assert.equal(await run(path.join(path.dirname(target), 'Uninstall NOVA DROP.exe'), ['/S', `_?=${path.dirname(target)}`]), 0);
    assert.equal(await exists(target), false); assert.deepEqual(await readJson(path.join(spot.data, 'settings.json')), settings);
  }
}

/** Replaces the real Electron 0.4.5 release through the helper it ships with. */
async function fromElectron(kind) {
  const spot = await place(`electron-${kind}`), old = path.join(temporary, `old-${kind}.exe`), target = path.join(spot.folder, 'My launcher', 'NOVA DROP.exe');
  const response = await fetch(`https://github.com/UniverseMan12/Nova_launcher_4.2/releases/download/v${LEGACY}/NOVA-DROP-${LEGACY}-x64-${kind}.exe`, { signal: AbortSignal.timeout(120000) });
  assert(response.ok); await fs.writeFile(old, new Uint8Array(await response.arrayBuffer())); assert.equal(await hash(old), legacyHashes[kind]);
  await fs.mkdir(path.dirname(target), { recursive: true });
  if (kind === 'nsis') { await install(old, path.dirname(target)); assert(await exists(path.join(path.dirname(target), 'resources', 'app.asar'))); }
  else await fs.copyFile(old, target);
  await fs.writeFile(path.join(spot.data, 'settings.json'), JSON.stringify(settings));
  const id = randomUUID(), at = name => path.join(spot.cache, name), source = at(path.basename(release(kind))), request = at(`${id}.json`);
  await fs.copyFile(release(kind), source);
  await fs.writeFile(request, JSON.stringify({ id, kind, parentPid: 2147483647, parentStarted: new Date().toISOString(), source, target, version, sha256: await hash(source), currentSha256: await hash(target), ready: at(`${id}.ready`), result: at('update-result.json'), pending: at('installing.json') }));
  await fs.writeFile(`${request}.apply`, 'apply');
  // The helper's output is not captured: the launcher it starts would keep those pipes open.
  const helper = spawn('powershell.exe', ['-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-File', path.join(root, 'desktop', 'install-update.ps1'), '-RequestFile', request], { env: spot.env, stdio: 'ignore', windowsHide: true, timeout: 240000 });
  assert.equal(await new Promise((resolve, reject) => { helper.once('error', reject); helper.once('close', resolve); }), 0, 'The update helper failed.');
  await quit(await verifyUpdated(kind, spot, target), spot.folder);
}

try {
  await step('first use, session engine, second launch, blocked page commands and clean close', firstUse);
  await step('in-app update of the portable launcher', () => inAppUpdate('portable'));
  await step('in-app update of the installed launcher, then uninstall', () => inAppUpdate('nsis'));
  await step(`Electron ${LEGACY} portable to Rust ${version}`, () => fromElectron('portable'));
  await step(`Electron ${LEGACY} installation to Rust ${version}`, () => fromElectron('nsis'));
} catch (error) {
  await fs.mkdir('test-results', { recursive: true });
  for (const folder of await fs.readdir(temporary)) await fs.copyFile(path.join(temporary, folder, 'data', 'launcher.log'), path.join('test-results', `${folder.split(' ')[0]}.log`)).catch(() => {});
  throw error;
} finally {
  for (const pid of await pids(temporary)) try { process.kill(pid); } catch {}
  await delay(1000);
  await fs.rm(temporary, { recursive: true, force: true, maxRetries: 10, retryDelay: 500 }).catch(error => console.warn(`Temporary files were left on the runner: ${error.message}`));
}
