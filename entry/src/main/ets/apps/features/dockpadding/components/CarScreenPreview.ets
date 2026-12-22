import { AppColors, AppRadii, AppSpacing, AppTypography } from '../../../theme/AppTheme';

@ComponentV2
export struct CarScreenPreview {
  @Param ratioTenths: number = 100;
  @Param invalid: boolean = false;

  // Content area between 20vp top status bar and 20vp dock bar is 96vp tall.
  // Avoidance height scales proportionally with ratioTenths (0..999 tenths -> 0..96vp).
  private get avoidanceHeight(): number {
    if (this.invalid || this.ratioTenths <= 0) {
      return 0;
    }
    const calculated = (this.ratioTenths / 1000) * 96;
    return Math.max(2, Math.min(96, Math.round(calculated)));
  }

  build() {
    Column({ space: AppSpacing.sm }) {
      Row() {
        Row({ space: AppSpacing.xs }) {
          Circle({ width: 6, height: 6 }).fill(this.invalid ? AppColors.danger : AppColors.accent)
          Text('车机屏幕避让实时预览')
            .fontSize(AppTypography.caption)
            .fontWeight(FontWeight.Medium)
            .fontColor(AppColors.textSecondary)
        }

        Blank()

        Text(this.invalid ? '比例无效' : '避让占比: ' + (this.ratioTenths / 10).toFixed(1) + '%')
          .fontSize(AppTypography.caption)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.invalid ? AppColors.danger : AppColors.primary)
      }
      .width('100%')

      // Car Head-Unit Frame Simulation
      Column() {
        // Top Car Status Bar (Time, Temp, Signal)
        Row() {
          Text('12:00')
            .fontSize(10)
            .fontWeight(FontWeight.Medium)
            .fontColor('#7C989B')
          Blank()
          Row({ space: 4 }) {
            Circle({ width: 4, height: 4 }).fill('#7C989B')
            Text('22℃')
              .fontSize(10)
              .fontColor('#7C989B')
          }
        }
        .width('100%')
        .height(20)
        .padding({ left: 10, right: 10 })
        .backgroundColor('#0D1F21')

        // Simulated App Content Window + Dynamic Bottom Avoidance Zone
        Column() {
          Stack({ alignContent: Alignment.Center }) {
            Column({ space: 4 }) {
              Row() {
                Rect({ width: 42, height: 4 }).radius(2).fill(AppColors.previewRoadLine1)
                Blank()
                Rect({ width: 24, height: 4 }).radius(2).fill(AppColors.previewRoadLine1)
              }.width('88%')

              Row() {
                Rect({ width: 60, height: 4 }).radius(2).fill(AppColors.previewRoadLine2)
                Blank()
              }.width('88%')

              if (this.avoidanceHeight <= 72) {
                Text('应用渲染安全区域')
                  .fontSize(10)
                  .fontColor('#A0C2BC')
                  .fontWeight(FontWeight.Medium)
              }
            }
            .width('100%')
            .height('100%')
            .justifyContent(FlexAlign.Center)
          }
          .layoutWeight(1)
          .width('100%')
          .backgroundColor(AppColors.previewScreenGlass)

          if (this.avoidanceHeight > 0) {
            Row() {
              if (this.avoidanceHeight >= 14) {
                Text('避让垫高区 ' + (this.ratioTenths / 10).toFixed(1) + '%')
                  .fontSize(9)
                  .fontColor(AppColors.textPrimary)
                  .fontWeight(FontWeight.Bold)
                  .maxLines(1)
              }
            }
            .width('100%')
            .height(this.avoidanceHeight)
            .backgroundColor(AppColors.previewDockAvoidance)
            .justifyContent(FlexAlign.Center)
            .opacity(0.92)
            .animation({ duration: 200, curve: Curve.FastOutSlowIn })
          }
        }
        .width('100%')
        .height(96)

        // Car Head-Unit Physical/System Dock Bar (Fixed)
        Row({ space: 16 }) {
          Rect({ width: 14, height: 4 }).radius(2).fill('#587578')
          Circle({ width: 6, height: 6 }).fill('#587578')
          Circle({ width: 6, height: 6 }).fill('#587578')
          Rect({ width: 14, height: 4 }).radius(2).fill('#587578')
        }
        .width('100%')
        .height(20)
        .backgroundColor(AppColors.previewDockBar)
        .justifyContent(FlexAlign.Center)
      }
      .width('100%')
      .borderRadius(AppRadii.md)
      .clip(true)
      .border({ width: 2, color: AppColors.previewScreenFrame })
    }
    .width('100%')
    .padding(AppSpacing.md)
    .borderRadius(AppRadii.md)
    .backgroundColor(AppColors.bgMutedLight)
  }
}
