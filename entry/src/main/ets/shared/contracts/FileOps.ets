import { fileIo } from '@kit.CoreFileKit';
import { util } from '@kit.ArkTS';
import { BusinessError } from '@kit.BasicServicesKit';

// Convert SDK BusinessErrors at the IO boundary; callers receive ordinary Errors.
export class FileOps {
  static exists(path: string): boolean {
    try {
      return fileIo.accessSync(path);
    } catch (error) {
      throw new Error((error as BusinessError).message);
    }
  }

  static mkdir(path: string, recursive: boolean = false): void {
    try {
      fileIo.mkdirSync(path, recursive);
    } catch (error) {
      throw new Error((error as BusinessError).message);
    }
  }

  static size(path: string): number {
    try {
      return fileIo.statSync(path).size;
    } catch (error) {
      throw new Error((error as BusinessError).message);
    }
  }

  static list(path: string): string[] {
    try {
      return fileIo.listFileSync(path);
    } catch (error) {
      throw new Error((error as BusinessError).message);
    }
  }

  static readText(path: string): string {
    try {
      return fileIo.readTextSync(path);
    } catch (error) {
      throw new Error((error as BusinessError).message);
    }
  }

  static unlink(path: string): void {
    try {
      fileIo.unlinkSync(path);
    } catch (error) {
      throw new Error((error as BusinessError).message);
    }
  }

  static rmdir(path: string): void {
    try {
      fileIo.rmdirSync(path);
    } catch (error) {
      throw new Error((error as BusinessError).message);
    }
  }

  static close(file: fileIo.File): void {
    try {
      fileIo.closeSync(file);
    } catch (error) {
      throw new Error((error as BusinessError).message);
    }
  }

  static writeJsonAtomic(path: string, text: string): void {
    const temporary: string = path + '.new';
    let file: fileIo.File | undefined = undefined;
    try {
      const encoder = new util.TextEncoder();
      const bytes: Uint8Array = encoder.encodeInto(text);
      if (bytes.byteLength > 16384 || FileOps.exists(temporary)) {
        throw new Error('历史元数据过大或存在未完成写入');
      }
      file = fileIo.openSync(temporary, fileIo.OpenMode.WRITE_ONLY | fileIo.OpenMode.CREATE | fileIo.OpenMode.NOFOLLOW);
      const buffer: ArrayBuffer = bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength);
      let offset: number = 0;
      while (offset < bytes.byteLength) {
        const written: number = fileIo.writeSync(file.fd, buffer.slice(offset));
        if (written <= 0) {
          throw new Error('历史写入未取得进展');
        }
        offset += written;
      }
      fileIo.fsyncSync(file.fd);
      FileOps.close(file);
      file = undefined;
      fileIo.renameSync(temporary, path);
    } catch (error) {
      if (FileOps.exists(temporary)) {
        FileOps.unlink(temporary);
      }
      throw new Error((error as BusinessError).message);
    } finally {
      if (file !== undefined) {
        FileOps.close(file);
      }
    }
  }
}
