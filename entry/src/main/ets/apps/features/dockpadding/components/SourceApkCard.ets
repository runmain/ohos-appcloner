import { ImportedApk } from '../../../../shared/contracts/DockPaddingContracts';
import { AppColors, AppRadii, AppSpacing, AppTypography } from '../../../theme/AppTheme';

@ComponentV2
export struct SourceApkCard {
  @Param input: ImportedApk | undefined = undefined;
  @Param busy: boolean = false;
  @Event onSelectApk: () => void = () => {};

  private formatFileSize(bytes: number): string {
    if (bytes <= 0) {
      return '0 B';
    }
    if (bytes < 1048576) {
      return (bytes / 1024).toFixed(1) + ' KiB';
    }
    return (bytes / 1048576).toFixed(1) + ' MiB';
  }

  build() {
    Column({ space: AppSpacing.md }) {
      Row() {
        Column({ space: 2 }) {
          Text('原始 Android APK')
            .fontSize(AppTypography.subtitle)
            .fontWeight(FontWeight.Bold)
            .fontColor(AppColors.textPrimary)

          Text('导入本地单体 APK 安装包')
            .fontSize(AppTypography.caption)
            .fontColor(AppColors.textMuted)
        }
        .alignItems(HorizontalAlign.Start)

        Blank()

        Row({ space: 4 }) {
          Circle({ width: 5, height: 5 }).fill(AppColors.primary)
          Text('只读安全沙箱')
            .fontSize(AppTypography.micro)
            .fontColor(AppColors.primaryDark)
            .fontWeight(FontWeight.Medium)
        }
        .padding({ left: 8, right: 8, top: 4, bottom: 4 })
        .borderRadius(AppRadii.xs)
        .backgroundColor(AppColors.primarySubtle)
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)

      if (this.input !== undefined) {
        // Selected APK State
        Row({ space: AppSpacing.md }) {
          Column({ space: 2 }) {
            Text('APK')
              .fontSize(11)
              .fontWeight(FontWeight.Bold)
              .fontColor(AppColors.textInverse)
          }
          .width(42)
          .height(48)
          .borderRadius(AppRadii.sm)
          .backgroundColor(AppColors.primary)
          .justifyContent(FlexAlign.Center)
          .alignItems(HorizontalAlign.Center)

          Column({ space: 4 }) {
            Text(this.input.displayName)
              .id('input-name')
              .fontSize(AppTypography.body)
              .fontWeight(FontWeight.Bold)
              .fontColor(AppColors.textPrimary)
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })

            Row({ space: 6 }) {
              Text(this.formatFileSize(this.input.byteSize))
                .fontSize(AppTypography.caption)
                .fontWeight(FontWeight.Medium)
                .fontColor(AppColors.primary)

              Text('·')
                .fontSize(AppTypography.caption)
                .fontColor(AppColors.textMuted)

              Text('已导入只读沙箱，待生成校验')
                .fontSize(AppTypography.caption)
                .fontColor(AppColors.textSecondary)
            }
          }
          .layoutWeight(1)
          .alignItems(HorizontalAlign.Start)

          Button('更换')
            .id('change-apk')
            .fontSize(AppTypography.caption)
            .fontWeight(FontWeight.Medium)
            .fontColor(AppColors.primary)
            .backgroundColor(AppColors.primarySubtle)
            .borderRadius(AppRadii.sm)
            .height(34)
            .enabled(!this.busy)
            .onClick(() => { this.onSelectApk(); })
        }
        .width('100%')
        .padding(AppSpacing.md)
        .borderRadius(AppRadii.md)
        .backgroundColor(AppColors.bgMutedLight)
        .border({ width: 1, color: AppColors.borderSubtle })
        .alignItems(VerticalAlign.Center)
      } else {
        // Unselected APK State
        Column({ space: AppSpacing.sm }) {
          Text('选择您需要在车机端使用的地图、导航或媒体应用 APK')
            .fontSize(AppTypography.caption)
            .fontColor(AppColors.textSecondary)
            .textAlign(TextAlign.Start)
            .width('100%')

          Button('选择原始 APK')
            .id('select-apk')
            .width('100%')
            .height(44)
            .fontSize(AppTypography.body)
            .fontWeight(FontWeight.Medium)
            .fontColor(AppColors.textInverse)
            .backgroundColor(AppColors.primary)
            .borderRadius(AppRadii.md)
            .enabled(!this.busy)
            .onClick(() => { this.onSelectApk(); })
        }
        .width('100%')
        .padding(AppSpacing.md)
        .borderRadius(AppRadii.md)
        .backgroundColor(AppColors.bgMutedLight)
        .border({ width: 1, color: AppColors.borderSubtle })
      }
    }
    .width('100%')
    .padding(AppSpacing.lg)
    .borderRadius(AppRadii.lg)
    .backgroundColor(AppColors.bgCard)
    .shadow({ radius: 10, color: '#0C103538', offsetY: 3 })
  }
}
