import { UIAbility, Want, AbilityConstant } from '@kit.AbilityKit';
import { KeyboardAvoidMode, window } from '@kit.ArkUI';
import { hilog } from '@kit.PerformanceAnalysisKit';
import { AppDependencies } from '../shell/AppDependencies';
import { LaunchInput } from '../../shared/contracts/DockPaddingContracts';

export default class EntryAbility extends UIAbility {
  private mainWindow: window.Window | undefined = undefined;
  private onAvoidAreaChangeCallback: ((data: window.AvoidAreaOptions) => void) | undefined = undefined;

  private pxToVp(win: window.Window, px: number): number {
    if (px <= 0) {
      return 0;
    }
    try {
      return Math.round(win.getUIContext().px2vp(px));
    } catch {
      const density = this.context.resourceManager.getDeviceCapabilitySync().screenDensity / 160;
      const scale = density > 0 ? density : 1;
      return Math.round(px / scale);
    }
  }

  private syncAvoidAreas(win: window.Window): void {
    try {
      const systemAvoid = win.getWindowAvoidArea(window.AvoidAreaType.TYPE_SYSTEM);
      const navAvoid = win.getWindowAvoidArea(window.AvoidAreaType.TYPE_NAVIGATION_INDICATOR);
      AppDependencies.safeArea.setTopAvoid(this.pxToVp(win, systemAvoid.topRect.height));
      AppDependencies.safeArea.setBottomAvoid(this.pxToVp(win, navAvoid.bottomRect.height));
    } catch (err) {
      hilog.warn(0xD004201, 'DockPadding', '获取安全区高度失败: %{public}s', (err as Error).message);
    }
  }

  onCreate(want: Want, _launchParam: AbilityConstant.LaunchParam): void {
    const launch: LaunchInput = { inputName: '', ratioTenths: 100 };
    if (want.parameters !== undefined) {
      const inputName = want.parameters['dockInputName'];
      const ratio = want.parameters['dockRatioTenths'];
      if (typeof inputName === 'string' && /^[A-Za-z0-9_.-]+\.apk$/.test(inputName)) {
        launch.inputName = inputName;
      }
      if (typeof ratio === 'number' && Number.isInteger(ratio) && ratio >= 0 && ratio <= 999) {
        launch.ratioTenths = ratio;
      }
    }
    AppDependencies.configure(this.context, launch);
  }

  onWindowStageCreate(windowStage: window.WindowStage): void {
    windowStage.getMainWindow().then((win: window.Window) => {
      this.mainWindow = win;
      AppDependencies.bindWindow(win);

      // Enable full screen immersive layout
      win.setWindowLayoutFullScreen(true).catch((err: Error) => {
        hilog.error(0xD004201, 'DockPadding', 'setWindowLayoutFullScreen 失败: %{public}s', err.message);
      });
      if (canIUse('SystemCapability.Window.SessionManager')) {
        win.setWindowSystemBarProperties({
          statusBarContentColor: '#0D1E20',
          navigationBarContentColor: '#0D1E20'
        }).catch((err: Error) => {
          hilog.warn(0xD004201, 'DockPadding', 'setWindowSystemBarProperties 失败: %{public}s', err.message);
        });
      }

      this.syncAvoidAreas(win);

      this.onAvoidAreaChangeCallback = (data: window.AvoidAreaOptions) => {
        try {
          if (data.type === window.AvoidAreaType.TYPE_SYSTEM) {
            AppDependencies.safeArea.setTopAvoid(this.pxToVp(win, data.area.topRect.height));
          } else if (data.type === window.AvoidAreaType.TYPE_NAVIGATION_INDICATOR) {
            AppDependencies.safeArea.setBottomAvoid(this.pxToVp(win, data.area.bottomRect.height));
          }
        } catch (err) {
          hilog.warn(0xD004201, 'DockPadding', '处理安全区变化失败: %{public}s', (err as Error).message);
        }
      };

      win.on('avoidAreaChange', this.onAvoidAreaChangeCallback);

      return windowStage.loadContent('apps/shell/MainShell').then(() => {
        try {
          win.getUIContext().setKeyboardAvoidMode(KeyboardAvoidMode.RESIZE);
          this.syncAvoidAreas(win);
        } catch (err) {
          hilog.warn(0xD004201, 'DockPadding', '设置 KeyboardAvoidMode.RESIZE 失败: %{public}s', (err as Error).message);
        }
      });
    }).catch((err: Error) => {
      hilog.error(0xD004201, 'DockPadding', '主窗口初始化或页面加载失败: %{public}s', err.message);
    });
  }

  onWindowStageDestroy(): void {
    AppDependencies.resetKeepScreenOn();
    AppDependencies.bindWindow(undefined);
    if (this.mainWindow !== undefined && this.onAvoidAreaChangeCallback !== undefined) {
      try {
        this.mainWindow.off('avoidAreaChange', this.onAvoidAreaChangeCallback);
      } catch (err) {
        hilog.warn(0xD004201, 'DockPadding', '注销 avoidAreaChange 监听失败: %{public}s', (err as Error).message);
      }
      this.onAvoidAreaChangeCallback = undefined;
      this.mainWindow = undefined;
    }
  }
}
