'use strict';
const assert = require('node:assert/strict');
const crypto = require('node:crypto');
const fs = require('node:fs');
const path = require('node:path');
const sdk = process.env.OHOS_SDK_HOME || '/Applications/DevEco-Studio.app/Contents/sdk/default/openharmony';
const ts = require(path.join(sdk, 'ets/build-tools/ets-loader/node_modules/typescript'));
const filename = path.resolve(__dirname, '../../entry/src/main/ets/apps/features/dockpadding/services/FileBridge.ets');
const js = ts.transpileModule(fs.readFileSync(filename, 'utf8').replace('@Concurrent',''), {
  fileName: filename, compilerOptions: {target: ts.ScriptTarget.ES2021, module: ts.ModuleKind.CommonJS}
}).outputText;
const bytes = Buffer.alloc(1048576 + 57, 33);
const sha = crypto.createHash('sha256').update(bytes).digest('hex');
async function scenario(mode) {
  const handles = new Map();
  const dest = Buffer.alloc(bytes.length);
  let written = 0;
  let reads = 0;
  const fileIo = {
    OpenMode: { READ_ONLY: 0, WRITE_ONLY: 1, CREATE: 2, TRUNC: 4, NOFOLLOW: 8 },
    openSync(p, flags) {
      const fd = p === 'source' ? 1 : flags & 1 ? 2 : 3;
      if (fd === 3) {
        assert.ok(!handles.has(2), 'writer still open when readback began');
        reads++;
        if (mode === 'denied' || mode === 'io') throw Object.assign(new Error('read error'), {code: mode === 'denied' ? 13900012 : 13900005});
        if (mode === 'changed') dest[9] ^= 1;
      }
      handles.set(fd, 0);
      return {fd};
    },
    statSync(fd) { return {size: fd === 2 ? written : bytes.length}; },
    readSync(fd, b) {
      const start = handles.get(fd);
      const src = fd === 1 ? bytes : dest;
      if (fd === 3 && mode === 'short' && start) return 0;
      const n = src.copy(Buffer.from(b), 0, start, Math.min(src.length, start + b.byteLength));
      handles.set(fd, start + n);
      return n;
    },
    writeSync(fd, b) {
      const n = Buffer.from(b).copy(dest, written, 0, Math.min(b.byteLength, 215333));
      written += n;
      return n;
    },
    fsyncSync() {}, closeSync(f) {assert.ok(handles.delete(f.fd));}
  };
  const modules = {
    '@kit.CoreFileKit': {fileIo, picker: {DocumentViewPicker: class {async save() {return mode === 'cancel' ? [] : ['target'];}}}},
    '@kit.ArkTS': {taskpool: {Task: class {constructor(fn,...args) { this.run = () => fn(...args); }}, execute: t => t.run()}},
    '@kit.CryptoArchitectureKit': {cryptoFramework: {createMd(alg) {
      const hash = crypto.createHash(alg); return {updateSync: d => hash.update(d.data), digestSync: () => ({data: hash.digest()})};
    }}}
  };
  const exports = {};
  new Function('require', 'exports', 'canIUse', js)(name => name.endsWith('FileOps') ? {FileOps: {exists: () => true, close: fileIo.closeSync}} : modules[name] || {}, exports, cap => mode !== 'unsupported' && cap === 'SystemCapability.Security.CryptoFramework.MessageDigest');
  const bridge = new exports.FileBridge({filesDir: '/files', cacheDir: '/cache'});
  const operation = bridge.exportApk('source', 'fixture.apk', mode === 'bad' ? '0'.repeat(64) : sha);
  if (['io','changed','short','bad','unsupported'].includes(mode)) await assert.rejects(operation);
  else if (mode === 'cancel') assert.equal(await operation, undefined);
  else {
    const result = await operation;
    assert.equal(result.status, mode === 'denied' ? 'written_unverified' : 'verified');
    assert.equal(result.sha256, sha);
    assert.equal(result.bytes, bytes.length);
    assert.deepEqual(dest, bytes);
  }
  if (['cancel','unsupported'].includes(mode)) assert.equal(written, 0);
  assert.equal(handles.size, 0);
  assert.equal(reads, ['cancel','bad','unsupported'].includes(mode) ? 0 : 1);
}
(async () => {
  for (const mode of ['ok','denied','cancel','bad','io','short','changed','unsupported']) await scenario(mode);
  console.log('FileBridge: 8 scenarios passed');
})().catch(e => {console.error(e); process.exitCode = 1;});
