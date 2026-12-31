import { createInterface } from 'node:readline';

// The Rust launcher talks to this process over stdin/stdout, one JSON value per
// line. Marked lines are events; anything else on stdout is ordinary log output.
// A closed stdin means the launcher is gone, so the session must clean up.
// Tests that fork this file keep using Node's own IPC channel.
export const MARK = '@nova:';

export function connect() {
  if (typeof process.send === 'function') return {
    send: value => { if (process.connected) process.send(value); },
    onMessage: callback => process.on('message', callback),
    onClose: callback => process.on('disconnect', callback),
    close: () => { if (process.connected) process.disconnect(); }
  };
  const lines = createInterface({ input: process.stdin });
  return {
    send: value => { process.stdout.write(`\n${MARK}${JSON.stringify(value)}\n`); },
    onMessage: callback => lines.on('line', line => { if (line.trim()) callback(JSON.parse(line)); }),
    onClose: callback => lines.on('close', callback),
    close: () => { lines.close(); process.stdin.destroy(); }
  };
}
