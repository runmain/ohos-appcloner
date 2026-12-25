import { common } from '@kit.AbilityKit';
import { window } from '@kit.ArkUI';
import { hilog } from '@kit.PerformanceAnalysisKit';
import { LaunchInput } from '../../shared/contracts/DockPaddingContracts';
import { WindowSafeAreaState } from './WindowSafeAreaState';

export class AppDependencies {
  private static host: common.UIAbilityContext | undefined = undefined;
  private static mainWindow: window.Window | undefined = undefined;
  private static keepScreenOnCount: number = 0;
  static launch: LaunchInput = { inputName: '', ratioTenths: 100 };
  static readonly safeArea: WindowSafeAreaState = new WindowSafeAreaState();

  static configure(context: common.UIAbilityContext, launch: LaunchInput): void {
    AppDependencies.host = context;
    AppDependencies.launch = launch;
  }

  static context(): common.UIAbilityContext {
    const context = AppDependencies.host;
    if (context === undefined) {
      throw new Error('Ability 上下文尚未初始化');
    }
    return context;
  }

  private static applyKeepScreenOn(keepOn: boolean): void {
    const win = AppDependencies.mainWindow;
    if (win === undefined) {
      return;
    }
    try {
      win.setWindowKeepScreenOn(keepOn).catch((err: Error) => {
        hilog.warn(0xD004201, 'DockPadding', 'setWindowKeepScreenOn(%{public}s) 失败: %{public}s',
          keepOn ? 'true' : 'false', err.message);
      });
    } catch (err) {
      hilog.warn(0xD004201, 'DockPadding', 'setWindowKeepScreenOn 异常: %{public}s', (err as Error).message);
    }
  }

  static bindWindow(win: window.Window | undefined): void {
    AppDependencies.mainWindow = win;
    if (win !== undefined && AppDependencies.keepScreenOnCount > 0) {
      AppDependencies.applyKeepScreenOn(true);
    }
  }

  static acquireKeepScreenOn(): void {
    AppDependencies.keepScreenOnCount += 1;
    if (AppDependencies.keepScreenOnCount === 1) {
      AppDependencies.applyKeepScreenOn(true);
    }
  }

  static releaseKeepScreenOn(): void {
    if (AppDependencies.keepScreenOnCount <= 0) {
      return;
    }
    AppDependencies.keepScreenOnCount -= 1;
    if (AppDependencies.keepScreenOnCount === 0) {
      AppDependencies.applyKeepScreenOn(false);
    }
  }

  static resetKeepScreenOn(): void {
    const hadLock: boolean = AppDependencies.keepScreenOnCount > 0;
    AppDependencies.keepScreenOnCount = 0;
    if (hadLock) {
      AppDependencies.applyKeepScreenOn(false);
    }
  }
}
