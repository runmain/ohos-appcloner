import { common } from '@kit.AbilityKit';
import { LaunchInput } from '../../shared/contracts/DockPaddingContracts';
import { WindowSafeAreaState } from './WindowSafeAreaState';

export class AppDependencies {
  private static host: common.UIAbilityContext | undefined = undefined;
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
}
