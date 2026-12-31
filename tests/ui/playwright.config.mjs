import { defineConfig } from '@playwright/test';
// Windows uses Edge, the same engine as the launcher's WebView2.
const browser = process.env.CHROMIUM_PATH ? { executablePath: process.env.CHROMIUM_PATH } : process.platform === 'win32' ? { channel: 'msedge' } : {};
export default defineConfig({
  testDir: '.', testMatch: '*.spec.mjs', timeout: 45000, fullyParallel: true, reporter: 'list', outputDir: '../../test-results/ui',
  use: { viewport: { width: 1200, height: 820 }, launchOptions: { ...browser, args: ['--use-angle=swiftshader', '--enable-unsafe-swiftshader'] } }
});
