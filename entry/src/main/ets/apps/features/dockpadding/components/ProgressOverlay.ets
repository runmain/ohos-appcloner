import { AppColors, AppRadii, AppSpacing, AppTypography } from '../../../theme/AppTheme';
import { GenerationState } from '../models/GenerationState';

@ComponentV2
export struct ProgressOverlay {
  @Param step: number = 1;
  @Param percent: number = 0;
  @Param stageMessage: string = '准备中...';
  @Param totalElapsedMs: number = 0;
  @Param stepElapsedList: number[] = [-1, -1, -1, -1, -1];

  private getStepTitle(s: number): string {
    switch (s) {
      case 1:
        return '预检 AXML 结构与解压';
      case 2:
        return '分析继承树并插桩 Activity';
      case 3:
        return '流式重打包与对齐资源';
      case 4:
        return 'HUKS 签名与 V2 块写入';
      case 5:
        return '独立回读校验与发布';
      default:
        return '处理中...';
    }
  }

  private stepDurationText(s: number): string {
    const idx: number = s - 1;
    if (idx < 0 || idx >= this.stepElapsedList.length) {
      return '--';
    }
    return GenerationState.formatDuration(this.stepElapsedList[idx]);
  }

  build() {
    Stack({ alignContent: Alignment.Center }) {
      // Full-bleed dark semi-transparent backdrop covering every edge and safe area
      Rect()
        .width('100%')
        .height('100%')
        .fill(AppColors.bgOverlay)
        .expandSafeArea([SafeAreaType.SYSTEM, SafeAreaType.CUTOUT],
          [SafeAreaEdge.TOP, SafeAreaEdge.BOTTOM, SafeAreaEdge.START, SafeAreaEdge.END])

      // Inner card container with horizontal margin (keeps backdrop edge-to-edge)
      Column() {
        // Center Modal Card
        Column({ space: AppSpacing.lg }) {
          // Modal Header with Spinner, Stage & Total Elapsed
          Row({ space: AppSpacing.md }) {
            LoadingProgress()
              .width(28)
              .height(28)
              .color(AppColors.primary)

            Column({ space: 2 }) {
              Text('正在离线生成 APK')
                .fontSize(AppTypography.title)
                .fontWeight(FontWeight.Bold)
                .fontColor(AppColors.textPrimary)

              Text('第 ' + this.step.toString() + ' / 5 阶段：' + this.getStepTitle(this.step))
                .fontSize(AppTypography.caption)
                .fontColor(AppColors.primaryLight)
                .fontWeight(FontWeight.Medium)
            }
            .alignItems(HorizontalAlign.Start)
            .layoutWeight(1)

            Column({ space: 2 }) {
              Text(this.percent.toString() + '%')
                .fontSize(26)
                .fontWeight(FontWeight.Bold)
                .fontColor(AppColors.primary)

              Text('总耗时 ' + GenerationState.formatDuration(this.totalElapsedMs))
                .id('generation-elapsed')
                .fontSize(11)
                .fontWeight(FontWeight.Medium)
                .fontColor(AppColors.textSecondary)
            }
            .alignItems(HorizontalAlign.End)
          }
          .width('100%')
          .alignItems(VerticalAlign.Center)

          // Linear Progress Bar
          Column({ space: 6 }) {
            Progress({ value: this.percent, total: 100, type: ProgressType.Linear })
              .width('100%')
              .height(8)
              .color(AppColors.accent)
              .backgroundColor(AppColors.bgMuted)

            Text(this.stageMessage)
              .id('generation-status')
              .fontSize(AppTypography.body)
              .fontWeight(FontWeight.Medium)
              .fontColor(AppColors.textSecondary)
              .width('100%')
          }
          .width('100%')

          // 5-Stage Step Visualizer with Per-Step Elapsed Time
          Row({ space: 6 }) {
            ForEach([1, 2, 3, 4, 5], (s: number) => {
              Column({ space: 3 }) {
                Row()
                  .width('100%')
                  .height(4)
                  .borderRadius(2)
                  .backgroundColor(
                    s < this.step
                      ? AppColors.success
                      : (s === this.step ? AppColors.accent : AppColors.borderSubtle)
                  )
                Text('阶段 ' + s.toString())
                  .fontSize(10)
                  .fontColor(s === this.step ? AppColors.primary : AppColors.textMuted)
                  .fontWeight(s === this.step ? FontWeight.Bold : FontWeight.Normal)
                Text(this.stepDurationText(s))
                  .id('stage-duration-' + s.toString())
                  .fontSize(10)
                  .fontWeight(s === this.step ? FontWeight.Bold : FontWeight.Medium)
                  .fontColor(
                    s === this.step
                      ? AppColors.primary
                      : (s < this.step ? AppColors.textSecondary : AppColors.textMuted)
                  )
              }
              .layoutWeight(1)
              .alignItems(HorizontalAlign.Center)
            }, (s: number) => s.toString())
          }
          .width('100%')

          // Security & Wake-Lock Notice Banner
          Row({ space: AppSpacing.xs }) {
            Text('离线沙箱运算中，已保持屏幕常亮，请勿退出应用')
              .fontSize(AppTypography.caption)
              .fontColor(AppColors.textSecondary)
          }
          .width('100%')
          .padding({ top: 8, bottom: 8, left: AppSpacing.sm, right: AppSpacing.sm })
          .borderRadius(AppRadii.sm)
          .backgroundColor(AppColors.bgMutedLight)
          .justifyContent(FlexAlign.Center)
        }
        .width('100%')
        .constraintSize({ maxWidth: 480 })
        .padding(AppSpacing.xl)
        .borderRadius(AppRadii.xl)
        .backgroundColor(AppColors.bgCard)
        .shadow({ radius: 24, color: '#40000000', offsetY: 6 })
      }
      .width('100%')
      .padding({ left: AppSpacing.lg, right: AppSpacing.lg })
      .alignItems(HorizontalAlign.Center)
    }
    .id('progress-overlay')
    .width('100%')
    .height('100%')
    .backgroundColor(AppColors.bgOverlay)
    .expandSafeArea([SafeAreaType.SYSTEM, SafeAreaType.CUTOUT],
      [SafeAreaEdge.TOP, SafeAreaEdge.BOTTOM, SafeAreaEdge.START, SafeAreaEdge.END])
    .hitTestBehavior(HitTestMode.Block)
    .onClick(() => {})
  }
}
