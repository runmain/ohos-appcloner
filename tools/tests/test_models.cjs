#!/usr/bin/env node
'use strict';
// Execute the real ArkTS model sources, with V2 decorators and FileOps mocked.
// Hvigor separately performs the SDK 26 ArkTS type/deprecation checks.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const root = path.resolve(__dirname, '../..');
const sdk = process.env.OHOS_SDK_HOME || '/Applications/DevEco-Studio.app/Contents/sdk/default/openharmony';
const ts = require(path.join(sdk, 'ets/build-tools/ets-loader/node_modules/typescript'));
const files = new Map();
const directories = new Set();
const mockOps = {
  exists: p => files.has(p) || directories.has(p),
  mkdir: p => directories.add(p),
  list: p => [...new Set([...files.keys()].filter(f => f.startsWith(p + '/'))
    .map(f => f.substring(p.length + 1).split('/')[0]))],
  size: p => Buffer.byteLength(files.get(p)),
  readText: p => files.get(p),
  writeJsonAtomic: (p, value) => files.set(p, value),
  unlink: p => files.delete(p)
};
const cache = new Map();
function load(filename) {
  filename = path.resolve(filename);
  if (filename.endsWith('/shared/contracts/FileOps.ets')) return { FileOps: mockOps };
  if (cache.has(filename)) return cache.get(filename).exports;
  const module = { exports: {} };
  cache.set(filename, module);
  const result = ts.transpileModule(fs.readFileSync(filename, 'utf8'), {
    compilerOptions: { target: ts.ScriptTarget.ES2021, module: ts.ModuleKind.CommonJS,
      experimentalDecorators: true, importsNotUsedAsValues: ts.ImportsNotUsedAsValues.Remove },
    fileName: filename
  });
  new Function('require', 'exports', 'module', 'ObservedV2', 'Trace', result.outputText)(
    name => name === 'libapk_dock_engine.so' ? {} : load(path.resolve(path.dirname(filename), name + '.ets')),
    module.exports, module, type => type, () => {});
  return module.exports;
}
const models = path.join(root, 'entry/src/main/ets/apps/features/dockpadding/models');
const { RatioParser } = load(path.join(models, 'RatioParser.ets'));
const { GenerationState } = load(path.join(models, 'GenerationState.ets'));
const { HistoryStore } = load(path.join(models, 'HistoryStore.ets'));
let cases = 0;
for (const [input, ratio] of [['0', 0], [' 0% ', 0], ['0.0', 0], ['0.1%', 1],
  ['5', 50], ['10%', 100], ['10.1%', 101], ['99.9', 999], ['00010.0', 100]]) {
  const result = RatioParser.parse(input);
  assert.equal(result.valid, true, input);
  assert.equal(result.ratioTenths, ratio, input);
  assert.equal(result.normalized, RatioParser.format(ratio), input);
  cases++;
}
for (const input of ['', ' ', '-1', '+1', '1.', '1.00', '100', '999', '1e1', 'Infinity',
  'NaN', '0x10', '%', '10 %', '1,5', '10.1.2', '99.99', '0.01',
  '999999999999999999999', '１０']) {
  const result = RatioParser.parse(input);
  assert.equal(result.valid, false, input);
  assert.notEqual(result.error, '', input);
  cases++;
}
const input = { displayName: 'test.apk', sandboxPath: '/cache/input/test.apk', byteSize: 1000, importId: 'test' };
const report = { outputApkPath: '/files/staging/123-1/test-dock-100-tenths.apk',
  packageName: 'com.appcloner.fixture', versionCode: '9', helperDexMode: 'merged_primary',
  certificateSha256: 'a'.repeat(64), inputSha256: 'b'.repeat(64), outputSha256: 'c'.repeat(64),
  patchedActivities: 1, patchedApplication: 0, trackedEntryCount: 3, elapsedMs: 12, v2Verified: true,
  manifestSha256: 'd'.repeat(64), manifestBytes: 8192, manifestVerified: true,
  protectedContentSha256: 'e'.repeat(64), protectedEntryCount: 5,
  skipNativeLibraries: false, nativeLibrariesPreserved: 1 };
const state = new GenerationState();
assert.equal(state.skipNativeLibraries, false);
state.setSkipNativeLibraries(true);
assert.equal(state.skipNativeLibraries, true);
assert.equal(state.canGenerate, false);
state.acceptInput(input);
assert.equal(state.canGenerate, true);
state.setRatio('100');
assert.equal(state.canGenerate, false);
state.setRatio('10');
state.beginImport();
state.setRatio('15');
state.setSkipNativeLibraries(false);
assert.equal(state.ratioTenths, 100);
assert.equal(state.skipNativeLibraries, true);
assert.equal(state.busy, true);
state.cancelImport();
assert.equal(state.phase, 'prepared');
state.setSkipNativeLibraries(false);
assert.equal(state.skipNativeLibraries, false);
state.beginGeneration();
assert.equal(state.busy, true);
assert.equal(state.canGenerate, false);
state.progress({ step: 2, totalSteps: 5, percent: 20, message: 'dex' });
for (const event of [{ step: 1, totalSteps: 5, percent: 25 },
  { step: 3, totalSteps: 5, percent: 19 }, { step: 3, totalSteps: 6, percent: 25 },
  { step: 6, totalSteps: 5, percent: 99 }, { step: 3, totalSteps: 5, percent: 101 }]) {
  state.progress({ ...event, message: 'ignored' });
  assert.equal(state.percent, 20);
  assert.equal(state.step, 2);
}
assert.throws(() => state.ready({ ...report, v2Verified: false }));
assert.throws(() => state.ready({ ...report, certificateSha256: 'bad' }));
assert.throws(() => state.ready({ ...report, patchedActivities: 0, patchedApplication: 0 }));
state.ready(report);
assert.equal(state.phase, 'ready');
assert.equal(state.percent, 100);
state.progress({ step: 4, totalSteps: 5, percent: 50, message: 'late' });
assert.equal(state.percent, 100);
state.exporting = true;
assert.equal(state.busy, true);
state.exporting = false;
state.fail('verified failure');
assert.equal(state.report, undefined);
assert.equal(state.canGenerate, true);
cases++;

// Per-step & total elapsed time tracking contracts
assert.equal(GenerationState.formatDuration(-1), '--');
assert.equal(GenerationState.formatDuration(0), '0.0s');
assert.equal(GenerationState.formatDuration(1250), '1.3s');
assert.equal(GenerationState.formatDuration(65000), '1m 05s');
const timed = new GenerationState();
timed.acceptInput(input);
timed.beginGeneration(1000);
assert.equal(timed.totalElapsedMs, 0);
assert.equal(timed.stepElapsedMs(1), 0);
assert.equal(timed.stepElapsedMs(2), -1);
timed.tick(1500);
assert.equal(timed.totalElapsedMs, 500);
assert.equal(timed.stepElapsedMs(1), 500);
// Clock skew backwards must never produce negative elapsed time
timed.tick(1200);
assert.equal(timed.totalElapsedMs, 500);
timed.progress({ step: 1, totalSteps: 5, percent: 10, message: 'precheck' }, 1800);
assert.equal(timed.stepElapsedMs(1), 800);
timed.progress({ step: 2, totalSteps: 5, percent: 25, message: 'dex' }, 2500);
assert.equal(timed.stepElapsedMs(1), 1500);
assert.equal(timed.stepElapsedMs(2), 0);
timed.tick(3100);
assert.equal(timed.stepElapsedMs(1), 1500);
assert.equal(timed.stepElapsedMs(2), 600);
assert.equal(timed.totalElapsedMs, 2100);
timed.progress({ step: 3, totalSteps: 5, percent: 50, message: 'repack' }, 3500);
assert.equal(timed.stepElapsedMs(2), 1000);
timed.progress({ step: 4, totalSteps: 5, percent: 70, message: 'sign' }, 4100);
assert.equal(timed.stepElapsedMs(3), 600);
timed.progress({ step: 5, totalSteps: 5, percent: 90, message: 'verify' }, 4700);
assert.equal(timed.stepElapsedMs(4), 600);
timed.ready(report, 5200);
assert.equal(timed.stepElapsedMs(5), 500);
assert.equal(timed.totalElapsedMs, 4200);
// Ticks after completion must be ignored
timed.tick(9999);
assert.equal(timed.totalElapsedMs, 4200);
assert.equal(timed.stepElapsedMs(5), 500);
assert.equal(timed.stepElapsedMs(0), -1);
assert.equal(timed.stepElapsedMs(6), -1);
cases++;
const history = new HistoryStore('/files');
history.load();
files.set(report.outputApkPath, 'verified test APK bytes');
const incompleteIntegrityReport = { ...report };
incompleteIntegrityReport.outputApkPath = '/files/staging/122-1/test-dock-100-tenths.apk';
delete incompleteIntegrityReport.manifestSha256;
delete incompleteIntegrityReport.manifestVerified;
delete incompleteIntegrityReport.protectedContentSha256;
files.set(incompleteIntegrityReport.outputApkPath, 'verified test APK bytes');
assert.throws(() => history.add('122-1', 'test.apk', 100, incompleteIntegrityReport), /integrity|manifest/i,
  'history must reject reports without verified manifest/protected-content integrity');
const item = history.add('123-1', 'test.apk', 100, report);
assert.equal(item.exportStatus, 'not_exported');
assert.equal(JSON.parse(files.get('/files/staging/123-1/history.json')).report.v2Verified, true);
history.markExportVerified(item);
assert.equal(JSON.parse(files.get('/files/staging/123-1/history.json')).exportStatus, 'verified');
files.set('/files/staging/124-1/history.json', '{incomplete');
files.set('/files/staging/125-1/history.json', JSON.stringify({ id: '125-1', schemaVersion: 0 }));
history.load();
assert.equal(history.items.length, 1);
assert.equal(history.items[0].exportStatus, 'verified');
assert.throws(() => history.add('126-1', 'test.apk', 100, { ...report, v2Verified: false }));
assert.equal(files.has('/files/staging/126-1/history.json'), false);
assert.throws(() => history.outputPath('../escape', 'test.apk'));
assert.throws(() => history.outputPath('123-1', '../test.apk'));
files.set('/files/apk_dock_padding_v1.der', 'persistent certificate');
history.deleteConfirmed(history.items[0]);
assert.equal(files.has(report.outputApkPath), false);
assert.equal(files.has('/files/staging/123-1/history.json'), false);
assert.equal(files.has('/files/apk_dock_padding_v1.der'), true);
assert.equal(history.items.length, 0);
const skippedReport = { ...report, outputApkPath: '/files/staging/127-1/test-dock-100-tenths.apk',
  skipNativeLibraries: true, nativeLibrariesPreserved: 34 };
files.set(skippedReport.outputApkPath, 'APK with preserved native libraries');
history.add('127-1', 'test.apk', 100, skippedReport);
assert.equal(JSON.parse(files.get('/files/staging/127-1/history.json')).report.skipNativeLibraries, true);
assert.equal(JSON.parse(files.get('/files/staging/127-1/history.json')).report.nativeLibrariesPreserved, 34);
const oldNativeRecord = JSON.parse(files.get('/files/staging/127-1/history.json'));
delete oldNativeRecord.report.nativeLibrariesPreserved;
oldNativeRecord.report.skippedNativeLibraries = 34;
files.set('/files/staging/127-1/history.json', JSON.stringify(oldNativeRecord));
const legacyNativeHistory = new HistoryStore('/files');
legacyNativeHistory.load();
assert.equal(legacyNativeHistory.items.some(item => item.id === '127-1'), false);
assert.equal(files.has(skippedReport.outputApkPath), true);
for (const count of [-1, 1.5, null, '34']) {
  assert.throws(() => history.add('127-1', 'test.apk', 100, { ...skippedReport, nativeLibrariesPreserved: count }));
}
cases++;

const generationPage = fs.readFileSync(path.join(root,
  'entry/src/main/ets/apps/features/dockpadding/pages/DockPaddingPage.ets'), 'utf8');
assert.match(generationPage, /skip-native-libraries-toggle/);
assert.match(generationPage, /setSkipNativeLibraries\(enabled\)/);
cases++;

// Default export filename (<source>.<version>.apk) & user-editable filename validation contracts
assert.equal(HistoryStore.defaultExportName('baidumap.apk', '22.2.1'), 'baidumap.22.2.1.apk');
assert.equal(HistoryStore.defaultExportName('baidumap.APK', '1655'), 'baidumap.1655.apk');
assert.equal(HistoryStore.defaultExportName('baidumap.apk', ''), 'baidumap.apk');
assert.equal(HistoryStore.defaultExportName('百度地图.apk', '22.2.1'), '百度地图.22.2.1.apk');
assert.equal(HistoryStore.defaultExportName('bad/name:1.apk', '1.0/beta'), 'bad_name_1.1.0_beta.apk');
assert.equal(HistoryStore.normalizeExportName('custom_map'), 'custom_map.apk');
assert.equal(HistoryStore.normalizeExportName('  baidumap.22.2.1.apk  '), 'baidumap.22.2.1.apk');
assert.equal(HistoryStore.normalizeExportName('车机导航.v2.APK'), '车机导航.v2.APK');
for (const bad of ['', '   ', '.apk', '..', '../escape.apk', 'dir/file.apk', 'dir\\file.apk', 'a:b.apk', 'a*b.apk', 'a?b.apk', 'a"b.apk', 'a<b.apk', 'a>b.apk', 'a|b.apk']) {
  assert.throws(() => HistoryStore.normalizeExportName(bad), bad);
}
cases++;
console.log(JSON.stringify({ passed: true, cases, ratioCases: 29,
  modelContracts: ['RatioParser', 'GenerationState', 'HistoryStore'],
  execution: 'real ArkTS source; V2 decorator and isolated FileOps mocks' }, null, 2));
