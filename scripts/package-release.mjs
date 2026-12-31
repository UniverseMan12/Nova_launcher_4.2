// Builds the launcher EXE and its installer into dist/. Run stage-release first.
import fs from 'node:fs';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { ROOT } from '../src/config.js';

if (process.platform !== 'win32') throw new Error('Build the Windows release on Windows.');
const { version } = JSON.parse(fs.readFileSync(path.join(ROOT, 'package.json'), 'utf8'));
const crate = path.join(ROOT, 'launcher'), dist = path.join(ROOT, 'dist');
const run = (command, args) => execFileSync(command, args, { cwd: crate, stdio: 'inherit', windowsHide: true });
fs.mkdirSync(dist, { recursive: true });
run('cargo', ['build', '--release', '--locked', '--features', 'bundled']);
const built = path.join(crate, 'target', 'release', 'nova-drop.exe');
// The same EXE is the portable edition and the installed one.
const portable = path.join(dist, `NOVA-DROP-${version}-x64-portable.exe`);
fs.copyFileSync(built, portable);
const makensis = [process.env.MAKENSIS, 'C:\\Program Files (x86)\\NSIS\\makensis.exe', 'C:\\Program Files\\NSIS\\makensis.exe'].find(file => file && fs.existsSync(file));
if (!makensis) throw new Error('NSIS is missing. Install it from https://nsis.sourceforge.io or set MAKENSIS.');
run(makensis, ['/V2', `/DVERSION=${version}`, `/DSOURCE=${portable}`, `/DOUTPUT=${path.join(dist, `NOVA-DROP-${version}-x64-nsis.exe`)}`, 'installer.nsi']);
for (const name of fs.readdirSync(dist).filter(name => name.endsWith('.exe'))) console.log(`${name}: ${(fs.statSync(path.join(dist, name)).size/1024**2).toFixed(1)} MiB`);
