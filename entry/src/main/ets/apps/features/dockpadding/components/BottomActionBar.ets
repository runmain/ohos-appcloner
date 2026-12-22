import { AppColors, AppRadii, AppSpacing, AppTypography } from '../../../theme/AppTheme';

@ComponentV2
export struct BottomActionBar {
  @Param canGenerate: boolean = false;
  @Param busy: boolean = false;
  @Param bottomPadding: number = 0;
  @Event onGenerate: () => void = () => {};

  build() {
    Column() {
      // Top subtle divider
      Divider()
        .color(AppColors.borderSubtle)
        .strokeWidth(1)

      // Main Action Content Container (aligned with 680vp card column on widescreen)
      Column() {
        Column({ space: AppSpacing.sm }) {
          Button('开始离线生成')
            .id('generate-apk')
            .width('100%')
            .height(48)
            .fontSize(AppTypography.subtitle)
            .fontWeight(FontWeight.Bold)
            .fontColor(AppColors.textInverse)
            .backgroundColor(this.canGenerate ? AppColors.primaryDark : '#A8B7B5')
            .borderRadius(AppRadii.md)
            .enabled(this.canGenerate)
            .onClick(() => {
              this.onGenerate();
            })

          Row({ space: 4 }) {
            Circle({ width: 4, height: 4 }).fill(AppColors.accent)
            Text('全程沙箱安全运算 · 不产生网络请求 · 硬件级私钥签名')
              .fontSize(AppTypography.micro)
              .fontColor(AppColors.textMuted)
          }
          .justifyContent(FlexAlign.Center)
        }
        .width('100%')
        .constraintSize({ maxWidth: 680 })
        .padding({
          left: AppSpacing.lg,
          right: AppSpacing.lg,
          top: AppSpacing.md,
          bottom: AppSpacing.sm
        })
      }
      .width('100%')
      .alignItems(HorizontalAlign.Center)

      // Strict Bottom Navigation Indicator Avoidance Padding
      if (this.bottomPadding > 0) {
        Blank().height(this.bottomPadding)
      }
    }
    .width('100%')
    .backgroundColor(AppColors.bgCard)
    .shadow({ radius: 16, color: '#18103538', offsetY: -4 })
  }
}
