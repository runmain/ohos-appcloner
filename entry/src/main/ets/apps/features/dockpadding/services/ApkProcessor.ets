import { common } from '@kit.AbilityKit';
import { FileOps } from '../../../../shared/contracts/FileOps';
import { BusinessError } from '@kit.BasicServicesKit';
import { generatePatchedApk, getSignerCertificateFingerprint, GenerateOptions, NativeEngineError,
  ProgressEvent } from 'libapk_dock_engine.so';
import { GenerationPhase } from '../../../../shared/contracts/DockPaddingContracts';
import { AppDependencies } from '../../../shell/AppDependencies';
import { GenerationState } from '../models/GenerationState';
import { HistoryItem, HistoryStore } from '../models/HistoryStore';
import { FileBridge } from './FileBridge';

export class ApkProcessor {
  readonly state: GenerationState;
  readonly history: HistoryStore;
  readonly files: FileBridge;
  private context: common.UIAbilityContext;
  private alive: boolean = true;
  private generation: number = 0;
  private timerId: number = -1;

  constructor(context: common.UIAbilityContext, state: GenerationState, history: HistoryStore) {
    this.context = context;
    this.state = state;
    this.history = history;
    this.files = new FileBridge(context);
  }

  private stopTimer(): void {
    if (this.timerId !== -1) {
      clearInterval(this.timerId);
      this.timerId = -1;
    }
  }

  private startTimer(token: number): void {
    this.stopTimer();
    this.timerId = setInterval(() => {
      if (this.alive && token === this.generation) {
        this.state.tick();
      } else {
        this.stopTimer();
      }
    }, 200);
  }

  dispose(): void {
    this.alive = false;
    this.generation += 1;
    this.stopTimer();
  }

  private message(error: BusinessError): string {
    const native = error as NativeEngineError;
    return (native.stage === undefined ? '' : native.stage + ': ') + error.message;
  }

  async initialize(): Promise<void> {
    this.files.cleanupOrphanedCaches();
    this.history.load();
    try {
      const fingerprint: string | null = await getSignerCertificateFingerprint(this.context.filesDir + '/apk_dock_padding_v1.der');
      if (this.alive) {
        this.state.certificateFingerprint = fingerprint === null ? '' : fingerprint;
      }
    } catch (error) {
      if (this.alive) {
        this.state.errorMessage = this.message(error as BusinessError);
      }
    }
  }

  async selectInput(sandboxName: string = ''): Promise<void> {
    if (this.state.busy) {
      return;
    }
    this.state.beginImport();
    AppDependencies.acquireKeepScreenOn();
    try {
      const input = sandboxName.length === 0 ? await this.files.selectApk() : await this.files.importSandboxSample(sandboxName);
      if (!this.alive) {
        if (input !== undefined) {
          this.files.releaseInput(input);
        }
        return;
      }
      if (input === undefined) {
        this.state.cancelImport();
        return;
      }
      const previous = this.state.input;
      this.state.acceptInput(input);
      if (previous !== undefined) {
        this.files.releaseInput(previous);
      }
    } catch (error) {
      if (this.alive) {
        this.state.fail(this.message(error as BusinessError));
      }
    } finally {
      AppDependencies.releaseKeepScreenOn();
    }
  }

  async generate(): Promise<void> {
    const input = this.state.input;
    if (!this.state.canGenerate || input === undefined) {
      return;
    }
    const ratio: number = this.state.ratioTenths;
    const skipNativeLibraries: boolean = this.state.skipNativeLibraries;
    const token: number = ++this.generation;
    const id: string = FileBridge.newId();
    this.state.beginGeneration();
    this.startTimer(token);
    AppDependencies.acquireKeepScreenOn();
    try {
      await this.files.ensureSpace(input.byteSize);
      const helper: Uint8Array = await this.context.resourceManager.getRawFileContent('runtime_helper.dex');
      const outputName: string = HistoryStore.outputName(input.displayName, ratio);
      const options: GenerateOptions = { inputApkPath: input.sandboxPath,
        outputApkPath: this.history.outputPath(id, outputName),
        workDirPath: this.context.cacheDir + '/jobs/' + id,
        certStoragePath: this.context.filesDir + '/apk_dock_padding_v1.der',
        runtimeHelperDex: helper.buffer.slice(helper.byteOffset, helper.byteOffset + helper.byteLength), ratioTenths: ratio,
        skipNativeLibraries: skipNativeLibraries };
      const report = await generatePatchedApk(options, (event: ProgressEvent) => {
        if (this.alive && token === this.generation) {
          this.state.progress(event);
        }
      });
      // Persist only a Native-verified artifact, even if its former UI has closed.
      this.history.add(id, input.displayName, ratio, report);
      if (this.alive && token === this.generation) {
        this.state.ready(report);
      }
    } catch (error) {
      if (this.alive && token === this.generation) {
        this.state.fail(this.message(error as BusinessError));
      }
    } finally {
      if (token === this.generation) {
        this.stopTimer();
      }
      AppDependencies.releaseKeepScreenOn();
    }
  }

  async exportItem(item: HistoryItem, customFileName?: string): Promise<void> {
    if (this.state.busy || !item.report.v2Verified || !FileOps.exists(item.report.outputApkPath)) {
      return;
    }
    let exportFileName: string = '';
    try {
      exportFileName = customFileName !== undefined
        ? HistoryStore.normalizeExportName(customFileName)
        : HistoryStore.defaultExportNameForItem(item);
    } catch (error) {
      if (this.alive) {
        this.state.errorMessage = (error as Error).message;
      }
      return;
    }
    this.state.exporting = true;
    this.state.errorMessage = '';
    AppDependencies.acquireKeepScreenOn();
    try {
      const exportResult = await this.files.exportApk(item.report.outputApkPath, exportFileName,
        item.report.outputSha256);
      if (exportResult !== undefined) {
        if (exportResult.status === 'verified') {
          this.history.markExportVerified(item, exportResult.elapsedMs);
        } else {
          this.history.markWrittenUnverified(item);
          if (this.alive) {
            this.state.errorMessage = '文件已写入，但系统不允许回读校验；可重新导出到可读取的位置。';
          }
        }
        if (this.alive && this.state.report?.outputApkPath === item.report.outputApkPath) {
          this.state.phase = exportResult.status === 'verified' ? GenerationPhase.Exported : GenerationPhase.Ready;
          this.state.stageMessage = exportResult.status === 'verified' ? '已导出并校验 · 回读 ' +
            GenerationState.formatDuration(exportResult.elapsedMs) : '已写入，无法回读验证';
        }
      }
    } catch (error) {
      try {
        this.history.markExportFailed(item);
      } catch {
        if (this.alive) {
          this.state.errorMessage = '导出记录保存失败，请检查空间并重试';
        }
        return;
      }
      if (this.alive) {
        this.state.errorMessage = this.message(error as BusinessError);
      }
    } finally {
      if (this.alive) {
        this.state.exporting = false;
      }
      AppDependencies.releaseKeepScreenOn();
    }
  }
}
