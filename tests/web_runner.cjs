'use strict';

const fs = require('fs');
const path = require('path');
const { pathToFileURL } = require('url');

async function main() {
  const target = process.argv[2];
  if (!target) {
    console.error('Usage: node web_runner.cjs <path-to-emscripten-es6-module.js>');
    process.exit(2);
  }
  const absJs = path.resolve(target);
  const absWasm = absJs.replace(/\.js$/, '.wasm');
  const wasmBinary = fs.existsSync(absWasm) ? fs.readFileSync(absWasm) : undefined;
  const mod = await import(pathToFileURL(absJs).href);
  let exitCode = 0;
  const instance = await mod.default({
    wasmBinary,
    huxeruiStorageKey: 'lib_formula_tests',
    noInitialRun: false,
    onExit(code) {
      exitCode = code;
    },
  });
  if (typeof instance.callMain === 'function' && exitCode === 0) {
    exitCode = instance.callMain([]) || 0;
  }
  process.exit(exitCode);
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});
