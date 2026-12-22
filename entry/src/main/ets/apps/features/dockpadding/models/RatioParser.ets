import { RatioResult } from '../../../../shared/contracts/DockPaddingContracts';

export class RatioParser {
  static parse(input: string): RatioResult {
    const text: string = input.trim();
    if (!/^\d+(?:\.\d)?%?$/.test(text)) {
      return { valid: false, ratioTenths: 0, normalized: '', error: '请输入 0–99.9 的数字，最多一位小数' };
    }
    const value: string = text.endsWith('%') ? text.substring(0, text.length - 1) : text;
    const parts: string[] = value.split('.');
    const whole: number = Number(parts[0]);
    const tenths: number = whole * 10 + (parts.length === 2 ? Number(parts[1]) : 0);
    if (!Number.isSafeInteger(tenths) || tenths < 0 || tenths > 999) {
      return { valid: false, ratioTenths: 0, normalized: '', error: '比例范围为 0%–99.9%' };
    }
    return { valid: true, ratioTenths: tenths, normalized: RatioParser.format(tenths), error: '' };
  }

  static format(ratioTenths: number): string {
    return (ratioTenths / 10).toFixed(ratioTenths % 10 === 0 ? 0 : 1) + '%';
  }
}
