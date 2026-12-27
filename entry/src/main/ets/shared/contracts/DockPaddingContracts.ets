import { GenerateReport } from 'libapk_dock_engine.so';
export { GenerateOptions, GenerateReport, ProgressEvent, ErrorStage, NativeEngineError } from 'libapk_dock_engine.so';

export enum GenerationPhase {
  Idle = 'idle',
  Importing = 'importing',
  Prepared = 'prepared',
  Generating = 'generating',
  Ready = 'ready',
  Exported = 'exported',
  Failed = 'failed'
}

export interface RatioResult {
  valid: boolean;
  ratioTenths: number;
  normalized: string;
  error: string;
}

export interface ImportedApk {
  displayName: string;
  sandboxPath: string;
  byteSize: number;
  importId: string;
}

export interface HistoryMetadata {
  schemaVersion: number;
  id: string;
  fileName: string;
  sourceName: string;
  ratioTenths: number;
  createdAt: number;
  exported?: boolean;
  exportStatus?: ExportStatus;
  integrityStatus?: IntegrityStatus;
  hasVerifiedExport?: boolean;
  readbackMs?: number;
  report: GenerateReport;
}

export type ExportStatus = 'not_exported' | 'verified' | 'written_unverified' | 'failed';
export type IntegrityStatus = 'verified' | 'legacy_unverified';

export interface ExportResult {
  status: 'verified' | 'written_unverified';
  bytes: number;
  sha256: string;
  elapsedMs: number;
}

export interface LaunchInput {
  inputName: string;
  ratioTenths: number;
}
