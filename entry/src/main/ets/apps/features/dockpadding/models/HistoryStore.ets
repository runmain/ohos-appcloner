import { FileOps } from '../../../../shared/contracts/FileOps';
import { GenerateReport } from 'libapk_dock_engine.so';
import { ExportStatus, HistoryMetadata, IntegrityStatus } from '../../../../shared/contracts/DockPaddingContracts';

@ObservedV2
export class HistoryItem {
  @Trace id: string;
  @Trace fileName: string;
  @Trace sourceName: string;
  @Trace ratioTenths: number;
  @Trace createdAt: number;
  @Trace exportStatus: ExportStatus;
  @Trace readbackMs: number;
  @Trace hasVerifiedExport: boolean;
  @Trace integrityStatus: IntegrityStatus;
  @Trace report: GenerateReport;

  constructor(metadata: HistoryMetadata) {
    this.id = metadata.id;
    this.fileName = metadata.fileName;
    this.sourceName = metadata.sourceName;
    this.ratioTenths = metadata.ratioTenths;
    this.createdAt = metadata.createdAt;
    this.exportStatus = metadata.exportStatus !== undefined ? metadata.exportStatus :
      (metadata.exported === true ? 'written_unverified' : 'not_exported');
    this.integrityStatus = metadata.integrityStatus !== undefined ? metadata.integrityStatus : 'legacy_unverified';
    this.readbackMs = metadata.schemaVersion === 2 && metadata.readbackMs !== undefined &&
      Number.isSafeInteger(metadata.readbackMs) && metadata.readbackMs >= 0 ? metadata.readbackMs : -1;
    this.hasVerifiedExport = metadata.schemaVersion === 2 &&
      (metadata.hasVerifiedExport === true || this.exportStatus === 'verified');
    this.report = metadata.report;
  }

  metadata(): HistoryMetadata {
    return { schemaVersion: 2, id: this.id, fileName: this.fileName, sourceName: this.sourceName,
      ratioTenths: this.ratioTenths, createdAt: this.createdAt, exportStatus: this.exportStatus,
      integrityStatus: this.integrityStatus, hasVerifiedExport: this.hasVerifiedExport, readbackMs: this.readbackMs, report: this.report };
  }
}

@ObservedV2
export class HistoryStore {
  @Trace items: HistoryItem[] = [];
  private root: string;

  constructor(filesDir: string) {
    this.root = filesDir + '/staging';
  }

  static outputName(sourceName: string, ratioTenths: number): string {
    const stem: string = sourceName.replace(/\.apk$/i, '').replace(/[^A-Za-z0-9_\u4e00-\u9fa5.-]/g, '_').substring(0, 120);
    return stem + '-dock-' + ratioTenths.toString() + '-tenths.apk';
  }

  static defaultExportName(sourceName: string, version: string): string {
    const rawStem: string = sourceName.trim().replace(/\.apk$/i, '');
    const cleanStem: string = rawStem
      .replace(/[\/\\:*?"<>|\x00-\x1f]/g, '_')
      .replace(/^\.+|\.+$/g, '')
      .substring(0, 120);
    const stem: string = cleanStem.length > 0 ? cleanStem : 'app';
    const cleanVersion: string = version.trim()
      .replace(/[\/\\:*?"<>|\x00-\x1f\s]/g, '_')
      .replace(/^\.+|\.+$/g, '')
      .substring(0, 40);
    return cleanVersion.length > 0 ? stem + '.' + cleanVersion + '.apk' : stem + '.apk';
  }

  static defaultExportNameForItem(item: HistoryItem): string {
    const vName: string = item.report.versionName !== undefined ? item.report.versionName.trim() : '';
    const version: string = vName.length > 0 ? vName : item.report.versionCode;
    return HistoryStore.defaultExportName(item.sourceName, version);
  }

  static normalizeExportName(rawName: string): string {
    const trimmed: string = rawName.trim();
    if (trimmed.length === 0) {
      throw new Error('导出文件名不能为空');
    }
    if (trimmed === '.' || trimmed === '..' || trimmed.includes('..')) {
      throw new Error('文件名不能包含 ".."');
    }
    if (/[\/\\:*?"<>|\x00-\x1f]/.test(trimmed)) {
      throw new Error('文件名不能包含 / \\ : * ? " < > | 等非法字符');
    }
    const normalized: string = /\.apk$/i.test(trimmed) ? trimmed : trimmed + '.apk';
    const stem: string = normalized.replace(/\.apk$/i, '').trim();
    if (stem.length === 0 || stem === '.' || stem.startsWith('.')) {
      throw new Error('请输入有效的 APK 文件名');
    }
    if (normalized.length > 180) {
      throw new Error('文件名过长，请控制在 180 个字符以内');
    }
    return normalized;
  }

  outputPath(id: string, fileName: string): string {
    if (!/^\d+-\d+$/.test(id) || !/^[A-Za-z0-9_\u4e00-\u9fa5.-]+\.apk$/.test(fileName)) {
      throw new Error('暂存文件身份无效');
    }
    return this.root + '/' + id + '/' + fileName;
  }

  private valid(metadata: HistoryMetadata): boolean {
    const report = metadata.report;
    const legacyIntegrity = metadata.schemaVersion === 1 || metadata.integrityStatus === 'legacy_unverified';
    // Legacy skip=true artifacts omitted libraries. Leave their files intact but out of export history.
    const validReport = report !== undefined && report.v2Verified === true &&
      (report.skipNativeLibraries !== true || (report.nativeLibrariesPreserved !== undefined &&
        Number.isSafeInteger(report.nativeLibrariesPreserved) && report.nativeLibrariesPreserved >= 0)) &&
      /^[0-9a-f]{64}$/.test(report.outputSha256) && /^[0-9a-f]{64}$/.test(report.certificateSha256) &&
      (legacyIntegrity || (metadata.integrityStatus === 'verified' && report.manifestVerified === true &&
      Number.isSafeInteger(report.manifestBytes) && report.manifestBytes > 0 &&
      /^[0-9a-f]{64}$/.test(report.manifestSha256) &&
      /^[0-9a-f]{64}$/.test(report.protectedContentSha256) &&
      Number.isInteger(report.protectedEntryCount) && report.protectedEntryCount > 0));
    const validStatus: boolean = metadata.schemaVersion === 1
      ? typeof metadata.exported === 'boolean'
      : metadata.schemaVersion === 2 && (metadata.exportStatus === 'not_exported' ||
        metadata.exportStatus === 'verified' || metadata.exportStatus === 'written_unverified' ||
        metadata.exportStatus === 'failed');
    return validStatus && validReport && /^\d+-\d+$/.test(metadata.id) &&
      Number.isInteger(metadata.ratioTenths) && metadata.ratioTenths >= 0 && metadata.ratioTenths <= 999 &&
      report.outputApkPath === this.outputPath(metadata.id, metadata.fileName) &&
      FileOps.exists(report.outputApkPath);
  }

  load(): void {
    if (!FileOps.exists(this.root)) {
      FileOps.mkdir(this.root, true);
    }
    const loaded: HistoryItem[] = [];
    for (const id of FileOps.list(this.root)) {
      if (!/^\d+-\d+$/.test(id)) {
        continue;
      }
      const metadataPath: string = this.root + '/' + id + '/history.json';
      if (!FileOps.exists(metadataPath) || FileOps.size(metadataPath) > 16384) {
        continue;
      }
      try {
        const metadata = JSON.parse(FileOps.readText(metadataPath)) as HistoryMetadata;
        if (metadata.id === id && this.valid(metadata)) {
          const migrated: HistoryMetadata = metadata.schemaVersion === 1
            ? { schemaVersion: 2, id: metadata.id, fileName: metadata.fileName,
              sourceName: metadata.sourceName, ratioTenths: metadata.ratioTenths,
              createdAt: metadata.createdAt, report: metadata.report,
              exportStatus: metadata.exported === true ? 'written_unverified' : 'not_exported',
              integrityStatus: 'legacy_unverified' }
            : metadata;
          const item = new HistoryItem(migrated);
          loaded.push(item);
        }
      } catch (error) {
        // Incomplete metadata stays non-exportable; previously valid entries remain.
      }
    }
    this.items = loaded.sort((a: HistoryItem, b: HistoryItem) => b.createdAt - a.createdAt);
  }

  private persist(item: HistoryItem): void {
    const path: string = this.root + '/' + item.id + '/history.json';
    FileOps.writeJsonAtomic(path, JSON.stringify(item.metadata()));
  }

  add(id: string, sourceName: string, ratioTenths: number, report: GenerateReport): HistoryItem {
    const metadata: HistoryMetadata = { schemaVersion: 2, id: id, sourceName: sourceName,
      fileName: HistoryStore.outputName(sourceName, ratioTenths), ratioTenths: ratioTenths,
      createdAt: Date.now(), exportStatus: 'not_exported', integrityStatus: 'verified', report: report };
    if (!this.valid(metadata)) {
      throw new Error('Manifest、受保护内容或暂存路径校验失败');
    }
    const item = new HistoryItem(metadata);
    this.persist(item);
    this.items = [item, ...this.items];
    return item;
  }

  private recordExport(item: HistoryItem, status: ExportStatus, readbackMs: number = -1): void {
    const next = item.metadata();
    next.exportStatus = status;
    next.readbackMs = readbackMs;
    next.hasVerifiedExport = item.hasVerifiedExport || status === 'verified';
    FileOps.writeJsonAtomic(this.root + '/' + item.id + '/history.json', JSON.stringify(next));
    item.hasVerifiedExport = next.hasVerifiedExport;
    item.readbackMs = readbackMs;
    item.exportStatus = status;
  }

  markExportVerified(item: HistoryItem, readbackMs: number = -1): void {
    this.recordExport(item, 'verified', readbackMs);
  }

  markWrittenUnverified(item: HistoryItem): void {
    this.recordExport(item, 'written_unverified');
  }

  markExportFailed(item: HistoryItem): void {
    if (item.exportStatus !== 'verified') {
      this.recordExport(item, 'failed');
    }
  }

  deleteConfirmed(item: HistoryItem): void {
    const path: string = this.outputPath(item.id, item.fileName);
    if (path !== item.report.outputApkPath) {
      throw new Error('历史文件路径不一致');
    }
    // Delete only the explicitly confirmed artifact and its own metadata, not a directory.
    if (FileOps.exists(path)) {
      FileOps.unlink(path);
    }
    const metadata: string = this.root + '/' + item.id + '/history.json';
    if (FileOps.exists(metadata)) {
      FileOps.unlink(metadata);
    }
    this.items = this.items.filter((entry: HistoryItem) => entry.id !== item.id);
  }
}
