import { GenerateReport, ProgressEvent } from 'libapk_dock_engine.so';
import { GenerationPhase, ImportedApk } from '../../../../shared/contracts/DockPaddingContracts';
import { RatioParser } from './RatioParser';

@ObservedV2
export class GenerationState {
  @Trace phase: GenerationPhase = GenerationPhase.Idle;
  @Trace input: ImportedApk | undefined = undefined;
  @Trace ratioText: string = '10';
  @Trace ratioTenths: number = 100;
  @Trace ratioError: string = '';
  @Trace skipNativeLibraries: boolean = false;
  @Trace step: number = 0;
  @Trace percent: number = 0;
  @Trace stageMessage: string = '';
  @Trace errorMessage: string = '';
  @Trace report: GenerateReport | undefined = undefined;
  @Trace certificateFingerprint: string = '';
  @Trace exporting: boolean = false;
  @Trace startedAtMs: number = 0;
  @Trace currentStepStartedAtMs: number = 0;
  @Trace nowMs: number = 0;
  @Trace stepDurationsMs: number[] = [-1, -1, -1, -1, -1];

  static formatDuration(ms: number): string {
    if (!Number.isFinite(ms) || ms < 0) {
      return '--';
    }
    if (ms < 60000) {
      return (ms / 1000).toFixed(1) + 's';
    }
    const totalSeconds: number = Math.floor(ms / 1000);
    const minutes: number = Math.floor(totalSeconds / 60);
    const seconds: number = totalSeconds % 60;
    const secText: string = seconds < 10 ? '0' + seconds.toString() : seconds.toString();
    return minutes.toString() + 'm ' + secText + 's';
  }

  get busy(): boolean {
    return this.phase === GenerationPhase.Importing || this.phase === GenerationPhase.Generating || this.exporting;
  }

  get canGenerate(): boolean {
    return this.input !== undefined && this.ratioError.length === 0 && !this.busy;
  }

  get totalElapsedMs(): number {
    if (this.startedAtMs <= 0) {
      return 0;
    }
    return Math.max(0, this.nowMs - this.startedAtMs);
  }

  stepElapsedMs(stepNumber: number): number {
    if (stepNumber < 1 || stepNumber > 5) {
      return -1;
    }
    const recorded: number = this.stepDurationsMs[stepNumber - 1];
    if (recorded >= 0) {
      return recorded;
    }
    const activeStep: number = this.step > 0 ? this.step : 1;
    if (this.phase === GenerationPhase.Generating && activeStep === stepNumber) {
      const origin: number = this.currentStepStartedAtMs > 0 ? this.currentStepStartedAtMs : this.startedAtMs;
      return origin > 0 ? Math.max(0, this.nowMs - origin) : 0;
    }
    return -1;
  }

  setRatio(text: string): void {
    if (this.busy) {
      return;
    }
    this.ratioText = text;
    const result = RatioParser.parse(text);
    this.ratioError = result.error;
    this.ratioTenths = result.ratioTenths;
  }

  setSkipNativeLibraries(enabled: boolean): void {
    if (!this.busy) {
      this.skipNativeLibraries = enabled;
    }
  }

  beginImport(): void {
    this.phase = GenerationPhase.Importing;
    this.errorMessage = '';
    this.report = undefined;
  }

  acceptInput(input: ImportedApk): void {
    this.input = input;
    this.phase = GenerationPhase.Prepared;
    this.errorMessage = '';
    this.report = undefined;
  }

  cancelImport(): void {
    this.phase = this.input === undefined ? GenerationPhase.Idle : GenerationPhase.Prepared;
  }

  beginGeneration(now: number = Date.now()): void {
    this.phase = GenerationPhase.Generating;
    this.report = undefined;
    this.errorMessage = '';
    this.step = 0;
    this.percent = 0;
    this.stageMessage = '准备离线生成';
    this.startedAtMs = now;
    this.currentStepStartedAtMs = now;
    this.nowMs = now;
    this.stepDurationsMs = [-1, -1, -1, -1, -1];
  }

  tick(now: number = Date.now()): void {
    if (this.phase !== GenerationPhase.Generating) {
      return;
    }
    if (now > this.nowMs) {
      this.nowMs = now;
    }
  }

  progress(event: ProgressEvent, now: number = Date.now()): void {
    if (this.phase !== GenerationPhase.Generating || event.totalSteps !== 5 ||
      event.step < 1 || event.step > 5 || event.step < this.step ||
      event.percent < this.percent || event.percent > 100) {
      return;
    }
    const ts: number = Math.max(now, this.nowMs);
    const updated: number[] = this.stepDurationsMs.slice();
    if (this.step === 0) {
      for (let i = 0; i < event.step - 1; i++) {
        updated[i] = 0;
      }
      this.currentStepStartedAtMs = this.startedAtMs > 0 ? this.startedAtMs : ts;
      this.stepDurationsMs = updated;
    } else if (event.step > this.step) {
      const origin: number = this.currentStepStartedAtMs > 0 ? this.currentStepStartedAtMs : this.startedAtMs;
      updated[this.step - 1] = origin > 0 ? Math.max(0, ts - origin) : 0;
      for (let i = this.step; i < event.step - 1; i++) {
        updated[i] = 0;
      }
      this.currentStepStartedAtMs = ts;
      this.stepDurationsMs = updated;
    }
    this.nowMs = ts;
    this.step = event.step;
    this.percent = event.percent;
    this.stageMessage = event.message;
  }

  ready(report: GenerateReport, now: number = Date.now()): void {
    if (!report.v2Verified || !/^[0-9a-f]{64}$/.test(report.certificateSha256) || report.patchedActivities + report.patchedApplication < 1) {
      throw new Error('产物未通过签名与运行时注入验证');
    }
    const ts: number = Math.max(now, this.nowMs);
    if (this.step >= 1 && this.step <= 5) {
      const updated: number[] = this.stepDurationsMs.slice();
      const origin: number = this.currentStepStartedAtMs > 0 ? this.currentStepStartedAtMs : this.startedAtMs;
      updated[this.step - 1] = origin > 0 ? Math.max(0, ts - origin) : 0;
      this.stepDurationsMs = updated;
    }
    this.nowMs = ts;
    this.report = report;
    this.certificateFingerprint = report.certificateSha256;
    this.step = 5;
    this.percent = 100;
    this.stageMessage = '生成已验证，等待导出';
    this.phase = GenerationPhase.Ready;
  }

  fail(message: string, now: number = Date.now()): void {
    if (this.phase === GenerationPhase.Generating && this.step >= 1 && this.step <= 5) {
      const ts: number = Math.max(now, this.nowMs);
      const updated: number[] = this.stepDurationsMs.slice();
      const origin: number = this.currentStepStartedAtMs > 0 ? this.currentStepStartedAtMs : this.startedAtMs;
      updated[this.step - 1] = origin > 0 ? Math.max(0, ts - origin) : 0;
      this.stepDurationsMs = updated;
      this.nowMs = ts;
    }
    this.phase = GenerationPhase.Failed;
    this.report = undefined;
    this.errorMessage = message;
  }
}
