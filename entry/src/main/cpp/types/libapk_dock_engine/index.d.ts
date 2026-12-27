export type ErrorStage = 'INPUT' | 'ZIP' | 'ZIP_ALIGN' | 'AXML' | 'DEX' | 'REPACK' | 'HUKS' | 'HUKS_KEY' | 'SIGN_V2' | 'VERIFY' | 'IO' | 'NAPI';

export interface ProgressEvent {
  step: number;
  totalSteps: number;
  percent: number;
  message: string;
}

export interface GenerateOptions {
  inputApkPath: string;
  outputApkPath: string;
  workDirPath: string;
  certStoragePath: string;
  runtimeHelperDex: ArrayBuffer;
  ratioTenths: number;
  skipNativeLibraries?: boolean;
}

export interface GenerateReport {
  outputApkPath: string;
  packageName: string;
  versionCode: string;
  versionName?: string;
  patchedActivities: number;
  patchedApplication: number;
  helperDexMode: 'merged_primary' | 'appended_dex';
  trackedEntryCount: number;
  v2Verified: boolean;
  skipNativeLibraries: boolean;
  nativeLibrariesPreserved?: number;
  certificateSha256: string;
  inputSha256: string;
  outputSha256: string;
  manifestSha256: string;
  manifestBytes: number;
  manifestVerified: boolean;
  protectedContentSha256: string;
  protectedEntryCount: number;
  elapsedMs: number;
}

export interface NativeEngineError extends Error {
  stage: ErrorStage;
  code: number;
}

export function generatePatchedApk(options: GenerateOptions, onProgress?: (event: ProgressEvent) => void): Promise<GenerateReport>;
export function getSignerCertificateFingerprint(certStoragePath: string): Promise<string | null>;
