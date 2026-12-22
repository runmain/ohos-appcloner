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
  @Trace step: number = 0;
  @Trace percent: number = 0;
  @Trace stageMessage: string = '';
  @Trace errorMessage: string = '';
  @Trace report: GenerateReport | undefined = undefined;
  @Trace certificateFingerprint: string = '';
  @Trace exporting: boolean = false;

  get busy(): boolean {
    return this.phase === GenerationPhase.Importing || this.phase === GenerationPhase.Generating || this.exporting;
  }

  get canGenerate(): boolean {
    return this.input !== undefined && this.ratioError.length === 0 && !this.busy;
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

  beginGeneration(): void {
    this.phase = GenerationPhase.Generating;
    this.report = undefined;
    this.errorMessage = '';
    this.step = 0;
    this.percent = 0;
    this.stageMessage = '准备离线生成';
  }

  progress(event: ProgressEvent): void {
    if (this.phase !== GenerationPhase.Generating || event.totalSteps !== 5 ||
      event.step < 1 || event.step > 5 || event.step < this.step ||
      event.percent < this.percent || event.percent > 100) {
      return;
    }
    this.step = event.step;
    this.percent = event.percent;
    this.stageMessage = event.message;
  }

  ready(report: GenerateReport): void {
    if (!report.v2Verified || !/^[0-9a-f]{64}$/.test(report.certificateSha256) || report.patchedActivities < 1) {
      throw new Error('产物未通过签名与 Activity 验证');
    }
    this.report = report;
    this.certificateFingerprint = report.certificateSha256;
    this.step = 5;
    this.percent = 100;
    this.stageMessage = '生成已验证，等待导出';
    this.phase = GenerationPhase.Ready;
  }

  fail(message: string): void {
    this.phase = GenerationPhase.Failed;
    this.report = undefined;
    this.errorMessage = message;
  }
}
