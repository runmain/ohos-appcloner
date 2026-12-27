#!/usr/bin/env node
'use strict';
// Exercise the real HistoryStore ArkTS source against isolated FileOps mocks.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const root = path.resolve(__dirname, '../..');
const sdk = process.env.OHOS_SDK_HOME || '/Applications/DevEco-Studio.app/Contents/sdk/default/openharmony';
const ts = require(path.join(sdk, 'ets/build-tools/ets-loader/node_modules/typescript'));
const files = new Map();
const dirs = new Set();
const fileOps = {
  exists: p => files.has(p) || dirs.has(p),
  mkdir: p => dirs.add(p),
  list: p => [...new Set([...files.keys()].filter(f => f.startsWith(p + '/')).map(f => f.slice(p.length + 1).split('/')[0]))],
  size: p => Buffer.byteLength(files.get(p)),
  readText: p => files.get(p),
  writeJsonAtomic: (p, value) => files.set(p, value),
  unlink: p => files.delete(p)
};
const cache = new Map();
function load(filename) {
  filename = path.resolve(filename);
  if (filename.endsWith('/shared/contracts/FileOps.ets')) return { FileOps: fileOps };
  if (cache.has(filename)) return cache.get(filename).exports;
  const module = { exports: {} };
  cache.set(filename, module);
  const result = ts.transpileModule(fs.readFileSync(filename, 'utf8'), {
    compilerOptions: { target: ts.ScriptTarget.ES2021, module: ts.ModuleKind.CommonJS,
      experimentalDecorators: true, importsNotUsedAsValues: ts.ImportsNotUsedAsValues.Remove }, fileName: filename
  });
  new Function('require', 'exports', 'module', 'ObservedV2', 'Trace', result.outputText)(
    name => name === 'libapk_dock_engine.so' ? {} : load(path.resolve(path.dirname(filename), name + '.ets')),
    module.exports, module, type => type, () => {});
  return module.exports;
}
const models = path.join(root, 'entry/src/main/ets/apps/features/dockpadding/models');
const { HistoryStore } = load(path.join(models, 'HistoryStore.ets'));
const report = { outputApkPath: '/files/staging/123-1/test-dock-100-tenths.apk',
  packageName: 'com.appcloner.fixture', versionCode: '9', helperDexMode: 'merged_primary',
  certificateSha256: 'a'.repeat(64), inputSha256: 'b'.repeat(64), outputSha256: 'c'.repeat(64),
  patchedActivities: 1, patchedApplication: 0, trackedEntryCount: 5, elapsedMs: 12, v2Verified: true,
  manifestSha256: 'd'.repeat(64), manifestBytes: 8192, manifestVerified: true,
  protectedContentSha256: 'e'.repeat(64), protectedEntryCount: 5 };
const history = new HistoryStore('/files');
history.load();
files.set(report.outputApkPath, 'verified test APK bytes');
const item = history.add('123-1', 'test.apk', 100, report);
assert.equal(item.exportStatus, 'not_exported');
assert.equal(typeof history.markExportVerified, 'function');
assert.equal(typeof history.markWrittenUnverified, 'function');
const meta = '/files/staging/123-1/history.json';
const initial = JSON.parse(files.get(meta));
assert.equal(initial.schemaVersion, 2);
assert.equal(initial.integrityStatus, 'verified');
history.markWrittenUnverified(item);
assert.equal(JSON.parse(files.get(meta)).exportStatus, 'written_unverified');
history.markExportFailed(item);
assert.equal(item.exportStatus, 'failed');
history.markExportVerified(item, 126);
assert.equal(JSON.parse(files.get(meta)).readbackMs, 126);
history.markExportFailed(item);
assert.equal(item.exportStatus, 'verified');
history.markWrittenUnverified(item);
assert.equal(item.exportStatus, 'written_unverified');
assert.equal(item.hasVerifiedExport, true);
const legacy = { ...initial, schemaVersion: 1, exported: true, report: { ...report } };
delete legacy.exportStatus;
delete legacy.integrityStatus;
for (const key of ['manifestVerified','manifestBytes','manifestSha256','protectedEntryCount','protectedContentSha256']) {
  delete legacy.report[key];
}
files.set(meta, JSON.stringify(legacy));
history.load();
assert.equal(history.items.length, 1);
assert.equal(history.items[0].exportStatus, 'written_unverified');
assert.equal(history.items[0].integrityStatus, 'legacy_unverified');
assert.equal(history.items[0].hasVerifiedExport, false);
history.load();
assert.equal(history.items[0].exportStatus, 'written_unverified');
for (const bad of [{ manifestVerified: false }, { manifestBytes: 0 }, { protectedEntryCount: -1 },
  { outputSha256: 'bad' }, { protectedContentSha256: 'bad' }, { v2Verified: 'true' }]) {
  assert.throws(() => history.add('123-1', 'test.apk', 100, { ...report, ...bad }));
}
console.log('export status model contracts passed');
