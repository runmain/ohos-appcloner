import { common } from '@kit.AbilityKit';
import { fileIo, picker, statfs } from '@kit.CoreFileKit';
import { taskpool } from '@kit.ArkTS';
import { BusinessError } from '@kit.BasicServicesKit';
import { ExportResult, ImportedApk } from '../../../../shared/contracts/DockPaddingContracts';
import { FileOps } from '../../../../shared/contracts/FileOps';
import { cryptoFramework } from '@kit.CryptoArchitectureKit';

@Concurrent
function copyInChunks(source: string, target: string, exporting: boolean, expectedSha256: string): ExportResult {
  if (exporting && !/^[0-9a-f]{64}$/.test(expectedSha256)) {
    throw new Error('缺少生成时的文件摘要，请重新生成 APK');
  }
  if (source === target) {
    throw new Error('原始文件与输出路径必须不同');
  }
  let input: fileIo.File | undefined = undefined;
  let output: fileIo.File | undefined = undefined;
  let owned: boolean = false;
  try {
    let sourceDigest: cryptoFramework.Md | undefined = undefined;
    if (exporting) {
      if (canIUse('SystemCapability.Security.CryptoFramework.MessageDigest')) {
        sourceDigest = cryptoFramework.createMd('SHA256');
      } else {
        throw new Error('设备不支持 SHA-256 摘要，无法校验导出文件');
      }
    }
    input = fileIo.openSync(source, fileIo.OpenMode.READ_ONLY);
    if (!exporting && fileIo.accessSync(target)) {
      throw new Error('独占导入路径已存在');
    }
    output = fileIo.openSync(target, fileIo.OpenMode.WRITE_ONLY | fileIo.OpenMode.CREATE |
      fileIo.OpenMode.TRUNC | fileIo.OpenMode.NOFOLLOW);
    owned = !exporting;
    const sourceSize: number = fileIo.statSync(input.fd).size;
    const buffer: ArrayBuffer = new ArrayBuffer(1048576);
    let total: number = 0;
    while (true) {
      const read: number = fileIo.readSync(input.fd, buffer);
      if (read === 0) {
        break;
      }
      if (total + read > sourceSize) {
        throw new Error('文件大小在拷贝期间发生变化');
      }
      if (sourceDigest !== undefined) {
        sourceDigest.updateSync({ data: new Uint8Array(buffer, 0, read) });
      }
      let offset: number = 0;
      while (offset < read) {
        const written: number = fileIo.writeSync(output.fd, buffer.slice(offset, read));
        if (written <= 0) {
          throw new Error('文件拷贝未取得进展');
        }
        offset += written;
      }
      total += read;
    }
    fileIo.fsyncSync(output.fd);
    if (total !== sourceSize || fileIo.statSync(input.fd).size !== sourceSize || fileIo.statSync(output.fd).size !== total) {
      throw new Error('文件大小在拷贝期间发生变化');
    }
    const writer = output;
    output = undefined;
    FileOps.close(writer);
    if (sourceDigest === undefined) {
      return { status: 'verified', bytes: total, sha256: '', elapsedMs: 0 };
    }
    const sourceSha256 = Array.from(sourceDigest.digestSync().data)
      .map((value: number) => value.toString(16).padStart(2, '0')).join('');
    if (sourceSha256 !== expectedSha256) {
      throw new Error('暂存 APK 与生成时 SHA-256 不一致');
    }

    const started: number = Date.now();
    let verifyInput: fileIo.File | undefined = undefined;
    try {
      verifyInput = fileIo.openSync(target, fileIo.OpenMode.READ_ONLY);
    } catch (error) {
      if ((error as BusinessError).code === 13900012) {
        return { status: 'written_unverified', bytes: total, sha256: sourceSha256, elapsedMs: Math.max(0, Date.now() - started) };
      }
      throw new Error('无法打开已写入的 APK 进行回读，请另选位置重试');
    }
    try {
      const verifySize: number = fileIo.statSync(verifyInput.fd).size;
      let verifyDigest: cryptoFramework.Md;
      if (canIUse('SystemCapability.Security.CryptoFramework.MessageDigest')) {
        verifyDigest = cryptoFramework.createMd('SHA256');
      } else {
        throw new Error('设备不支持 SHA-256 回读校验');
      }
      let verifiedBytes: number = 0;
      while (true) {
        const read: number = fileIo.readSync(verifyInput.fd, buffer);
        if (read === 0) {
          break;
        }
        if (verifiedBytes + read > total) {
          throw new Error('导出文件回读长度超出预期');
        }
        verifyDigest.updateSync({ data: new Uint8Array(buffer, 0, read) });
        verifiedBytes += read;
      }
      const readBackSha256: string = Array.from(verifyDigest.digestSync().data)
        .map((value: number) => value.toString(16).padStart(2, '0')).join('');
      if (verifiedBytes !== total || verifySize !== total || fileIo.statSync(verifyInput.fd).size !== total ||
        readBackSha256 !== expectedSha256) {
        throw new Error('导出文件回读 SHA-256 或字节数不一致');
      }
      return { status: 'verified', bytes: total, sha256: readBackSha256, elapsedMs: Math.max(0, Date.now() - started) };
    } finally {
      FileOps.close(verifyInput);
    }
  } catch (error) {
    if (owned && FileOps.exists(target)) {
      FileOps.unlink(target);
    }
    throw new Error((error as BusinessError).message);
  } finally {
    try {
      if (output !== undefined) {
        FileOps.close(output);
      }
    } finally {
      if (input !== undefined) {
        FileOps.close(input);
      }
    }
  }
}

export class FileBridge {
  private static sequence: number = 0;
  private context: common.UIAbilityContext;

  constructor(context: common.UIAbilityContext) {
    this.context = context;
    for (const path of [context.cacheDir + '/inputs', context.cacheDir + '/jobs',
      context.cacheDir + '/incoming', context.filesDir + '/staging']) {
      if (!FileOps.exists(path)) {
        FileOps.mkdir(path, true);
      }
    }
  }

  static newId(): string {
    FileBridge.sequence += 1;
    return Date.now().toString() + '-' + FileBridge.sequence.toString();
  }

  private async importUri(uri: string, name: string): Promise<ImportedApk> {
    if (!name.toLowerCase().endsWith('.apk')) {
      throw new Error('请选择单体 Android APK 文件');
    }
    let size: number = 0;
    try {
      const input = fileIo.openSync(uri, fileIo.OpenMode.READ_ONLY);
      try {
        size = fileIo.statSync(input.fd).size;
      } finally {
        FileOps.close(input);
      }
    } catch (error) {
      throw new Error((error as BusinessError).message);
    }
    await this.ensureSpace(size);
    const id: string = FileBridge.newId();
    const dir: string = this.context.cacheDir + '/inputs/' + id;
    FileOps.mkdir(dir);
    const path: string = dir + '/source.apk';
    try {
      const task = new taskpool.Task(copyInChunks, uri, path, false, '');
      const copied: ExportResult = await taskpool.execute(task) as ExportResult;
      return { displayName: name, sandboxPath: path, byteSize: copied.bytes, importId: id };
    } catch (error) {
      throw new Error((error as BusinessError).message);
    }
  }

  async selectApk(): Promise<ImportedApk | undefined> {
    const documentPicker = new picker.DocumentViewPicker(this.context);
    const uris: string[] = await documentPicker.select({ maxSelectNumber: 1, fileSuffixFilters: ['APK|.apk'] });
    if (uris.length === 0) {
      return undefined;
    }
    const name: string = decodeURIComponent(uris[0].substring(uris[0].lastIndexOf('/') + 1));
    return this.importUri(uris[0], name);
  }

  async importSandboxSample(name: string): Promise<ImportedApk> {
    // Automation accepts a basename only; it can never select an external path.
    if (!/^[A-Za-z0-9_.-]+\.apk$/.test(name)) {
      throw new Error('沙箱样例名称无效');
    }
    return this.importUri(this.context.cacheDir + '/incoming/' + name, name);
  }

  async ensureSpace(inputSize: number): Promise<void> {
    if (!Number.isSafeInteger(inputSize) || inputSize <= 0 || inputSize > 2147483647) {
      throw new Error('APK 大小必须在 1 B–2 GiB 范围内');
    }
    try {
      const free: number = await statfs.getFreeSize(this.context.filesDir);
      const required: number = Math.ceil(inputSize * 3.5) + 104857600;
      if (free < required) {
        throw new Error('存储空间不足，需要约 ' + Math.ceil(required / 1048576).toString() + ' MiB');
      }
    } catch (error) {
      throw new Error((error as BusinessError).message);
    }
  }

  async exportApk(path: string, fileName: string, expectedSha256: string): Promise<ExportResult | undefined> {
    const documentPicker = new picker.DocumentViewPicker(this.context);
    if (!/^[0-9a-f]{64}$/.test(expectedSha256)) {
      throw new Error('暂存包缺少摘要，请重新生成');
    }
    if (!canIUse('SystemCapability.Security.CryptoFramework.MessageDigest')) {
      throw new Error('设备不支持 SHA-256 摘要，无法校验导出文件');
    }
    const targets: string[] = await documentPicker.save({ newFileNames: [fileName], fileSuffixChoices: ['APK|.apk'] });
    if (targets.length === 0) {
      return undefined;
    }
    try {
      const task = new taskpool.Task(copyInChunks, path, targets[0], true, expectedSha256);
      return await taskpool.execute(task) as ExportResult;
    } catch (error) {
      throw new Error((error as BusinessError).message);
    }
  }

  cleanupOrphanedCaches(): void {
    for (const root of [this.context.cacheDir + '/inputs', this.context.cacheDir + '/jobs']) {
      if (!FileOps.exists(root)) {
        continue;
      }
      try {
        for (const name of FileOps.list(root)) {
          const target: string = root + '/' + name;
          try {
            FileOps.rmdir(target);
          } catch {
            try {
              FileOps.unlink(target);
            } catch {
              // Ignore individual cleanup failure on startup.
            }
          }
        }
      } catch {
        // Ignore directory listing failure on startup.
      }
    }
  }

  releaseInput(input: ImportedApk): void {
    const dir: string = this.context.cacheDir + '/inputs/' + input.importId;
    const expected: string = dir + '/source.apk';
    if (input.sandboxPath === expected) {
      if (FileOps.exists(expected)) {
        FileOps.unlink(expected);
      }
      if (FileOps.exists(dir)) {
        try {
          FileOps.rmdir(dir);
        } catch {
          // Ignore directory removal failure.
        }
      }
    }
  }
}
