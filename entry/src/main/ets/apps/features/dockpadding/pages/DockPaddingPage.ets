import { GenerationState } from '../models/GenerationState';
import { HistoryStore } from '../models/HistoryStore';
import { ApkProcessor } from '../services/ApkProcessor';
import { AppColors, AppRadii, AppSpacing, AppTypography } from '../../../theme/AppTheme';
import { ImmersiveHeader } from '../components/ImmersiveHeader';
import { SourceApkCard } from '../components/SourceApkCard';
import { RatioControlCard } from '../components/RatioControlCard';
import { BottomActionBar } from '../components/BottomActionBar';

@ComponentV2
export struct DockPaddingPage {
  @Param state: GenerationState = new GenerationState();
  @Param history: HistoryStore = new HistoryStore('');
  @Param processor: ApkProcessor | undefined = undefined;
  @Param topAvoidHeight: number = 0;
  @Param bottomAvoidHeight: number = 0;
  @Event onNavigateToExport: () => void = () => {};

  build() {
    Column() {
      // Main Scrollable Content Area with max-width container for widescreen/tablets
      Scroll() {
        Column() {
          Column({ space: AppSpacing.xl }) {
            // Header Section
            ImmersiveHeader({
              certificateFingerprint: this.state.certificateFingerprint
            })

            // Error Message Banner (surfaced immediately below header so errors are never hidden below the fold)
            if (this.state.errorMessage.length > 0) {
              Row({ space: AppSpacing.sm }) {
                Text('⚠ ' + this.state.errorMessage)
                  .id('generation-error')
                  .fontSize(AppTypography.body)
                  .fontColor(AppColors.danger)
                  .fontWeight(FontWeight.Medium)
                  .layoutWeight(1)
              }
              .width('100%')
              .padding(AppSpacing.md)
              .borderRadius(AppRadii.md)
              .backgroundColor(AppColors.dangerSubtle)
              .border({ width: 1, color: AppColors.danger })
            }

            // Source APK Picker Card
            SourceApkCard({
              input: this.state.input,
              busy: this.state.busy,
              onSelectApk: () => {
                this.processor?.selectInput();
              }
            })

            // Ratio Control Card with Live Car Preview
            RatioControlCard({
              ratioText: this.state.ratioText,
              ratioTenths: this.state.ratioTenths,
              ratioError: this.state.ratioError,
              busy: this.state.busy,
              onRatioChange: (text: string) => {
                this.state.setRatio(text);
              }
            })

            Column({ space: AppSpacing.xs }) {
              Row({ space: AppSpacing.md }) {
                Column({ space: 4 }) {
                  Text('跳过本地库改造（SO）')
                    .fontSize(AppTypography.body)
                    .fontWeight(FontWeight.Medium)
                    .fontColor(AppColors.textPrimary)
                  Text('默认开启：不改造 SO 文件；所有本地库仍保留在输出 APK 中。')
                    .fontSize(AppTypography.caption)
                    .lineHeight(18)
                    .fontColor(AppColors.textSecondary)
                }
                .alignItems(HorizontalAlign.Start)
                .layoutWeight(1)

                Toggle({ type: ToggleType.Switch, isOn: this.state.skipNativeLibraries })
                  .id('skip-native-libraries-toggle')
                  .enabled(!this.state.busy)
                  .onChange((enabled: boolean) => {
                    this.state.setSkipNativeLibraries(enabled);
                  })
              }
              .width('100%')
              .alignItems(VerticalAlign.Center)
            }
            .width('100%')
            .padding(AppSpacing.md)
            .borderRadius(AppRadii.md)
            .backgroundColor(AppColors.bgCard)
            .border({ width: 1, color: AppColors.borderSubtle })

            // Verification Report Banner (shown upon successful generation)
            if (this.state.report !== undefined) {
              Column({ space: AppSpacing.sm }) {
                Row({ space: AppSpacing.xs }) {
                  Circle({ width: 8, height: 8 }).fill(AppColors.accent)
                  Text('生成已完成并通过签名与运行时注入验证')
                    .id('verified-result')
                    .fontSize(AppTypography.body)
                    .fontWeight(FontWeight.Bold)
                    .fontColor(AppColors.primaryDark)
                }
                .width('100%')

                Text('包名：' + this.state.report.packageName + ' (v' + this.state.report.versionCode + ')')
                  .fontSize(AppTypography.caption)
                  .fontColor(AppColors.textSecondary)
                  .width('100%')

                Text('已插桩入口: ' + (this.state.report.patchedApplication > 0 ? 'Application.onCreate' : 'Activity.onResume') +
                  ' · DEX 模式: ' + this.state.report.helperDexMode +
                  ' · 耗时: ' + (this.state.report.elapsedMs / 1000).toFixed(2) + ' s')
                  .fontSize(AppTypography.caption)
                  .fontColor(AppColors.textSecondary)
                  .width('100%')

                if (this.state.report.skipNativeLibraries && this.state.report.nativeLibrariesPreserved !== undefined) {
                  Text('跳过本地库改造 · 保留 ' + this.state.report.nativeLibrariesPreserved.toString() + ' 个 SO')
                    .fontSize(AppTypography.caption)
                    .fontWeight(FontWeight.Medium)
                    .fontColor(AppColors.warning)
                    .width('100%')
                }

                Button('前往“导出 APK”查看并保存至系统目录')
                  .fontSize(AppTypography.caption)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(AppColors.primaryDark)
                  .backgroundColor(AppColors.bgCard)
                  .border({ width: 1, color: AppColors.accentLight })
                  .borderRadius(AppRadii.sm)
                  .margin({ top: 4 })
                  .height(36)
                  .width('100%')
                  .onClick(() => {
                    this.onNavigateToExport();
                  })
              }
              .width('100%')
              .padding(AppSpacing.md)
              .borderRadius(AppRadii.md)
              .backgroundColor(AppColors.accentSubtle)
              .border({ width: 1.5, color: AppColors.accentLight })
            }

            // Comfortable bottom breathing room inside scroll container
            Blank().height(AppSpacing.xl)
          }
          .width('100%')
          .constraintSize({ maxWidth: 680 })
          .padding({ left: AppSpacing.lg, right: AppSpacing.lg, top: AppSpacing.lg })
        }
        .width('100%')
        .alignItems(HorizontalAlign.Center)
      }
      .width('100%')
      .layoutWeight(1)
      .scrollBar(BarState.Auto)
      .edgeEffect(EdgeEffect.Spring)

      // Pinned Bottom Action Bar (always visible, strictly avoiding navigation indicator)
      BottomActionBar({
        canGenerate: this.state.canGenerate,
        busy: this.state.busy,
        bottomPadding: this.bottomAvoidHeight,
        onGenerate: () => {
          this.processor?.generate();
        }
      })
    }
    .width('100%')
    .height('100%')
  }
}
