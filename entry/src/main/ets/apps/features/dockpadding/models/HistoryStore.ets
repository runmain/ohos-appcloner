import { FileOps } from '../../../../shared/contracts/FileOps';
import { GenerateReport } from 'libapk_dock_engine.so';
import { HistoryMetadata } from '../../../../shared/contracts/DockPaddingContracts';

@ObservedV2
export class HistoryItem {
  @Trace id: string;
  @Trace fileName: string;
  @Trace sourceName: string;
  @Trace ratioTenths: number;
  @Trace createdAt: number;
  @Trace exported: boolean;
  @Trace report: GenerateReport;

  constructor(metadata: HistoryMetadata) {
    this.id = metadata.id;
    this.fileName = metadata.fileName;
    this.sourceName = metadata.sourceName;
    this.ratioTenths = metadata.ratioTenths;
    this.createdAt = metadata.createdAt;
    this.exported = metadata.exported;
    this.report = metadata.report;
  }

  metadata(): HistoryMetadata {
    return { schemaVersion: 1, id: this.id, fileName: this.fileName, sourceName: this.sourceName,
      ratioTenths: this.ratioTenths, createdAt: this.createdAt, exported: this.exported, report: this.report };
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
    return metadata.schemaVersion === 1 && /^\d+-\d+$/.test(metadata.id) &&
      Number.isInteger(metadata.ratioTenths) && metadata.ratioTenths >= 0 && metadata.ratioTenths <= 999 &&
      metadata.report.v2Verified && /^[0-9a-f]{64}$/.test(metadata.report.certificateSha256) &&
      metadata.report.outputApkPath === this.outputPath(metadata.id, metadata.fileName) &&
      FileOps.exists(metadata.report.outputApkPath);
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
          loaded.push(new HistoryItem(metadata));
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
    const metadata: HistoryMetadata = { schemaVersion: 1, id: id, sourceName: sourceName,
      fileName: HistoryStore.outputName(sourceName, ratioTenths), ratioTenths: ratioTenths,
      createdAt: Date.now(), exported: false, report: report };
    if (!this.valid(metadata)) {
      throw new Error('已验证产物与历史路径不一致');
    }
    const item = new HistoryItem(metadata);
    this.persist(item);
    this.items = [item, ...this.items];
    return item;
  }

  markExported(item: HistoryItem): void {
    item.exported = true;
    this.persist(item);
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
