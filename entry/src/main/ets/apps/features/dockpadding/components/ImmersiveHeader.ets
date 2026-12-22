import { AppColors, AppRadii, AppSpacing, AppTypography } from '../../../theme/AppTheme';

@ComponentV2
export struct ImmersiveHeader {
  @Param certificateFingerprint: string = '';

  private getDisplayFingerprint(): string {
    if (!this.certificateFingerprint || this.certificateFingerprint.length === 0) {
      return '首次生成时创建设备专属 HUKS 密钥身份';
    }
    if (this.certificateFingerprint.length > 28) {
      return this.certificateFingerprint.substring(0, 12) + '...' +
        this.certificateFingerprint.substring(this.certificateFingerprint.length - 12);
    }
    return this.certificateFingerprint;
  }

  build() {
    Column({ space: AppSpacing.sm }) {
      Row() {
        Column({ space: 2 }) {
          Row({ space: AppSpacing.xs }) {
            Text('APK Dock 避让工具')
              .fontSize(AppTypography.title)
              .fontWeight(FontWeight.Bold)
              .fontColor(AppColors.textPrimary)
          }
          Text('专为车载中控屏底部导航栏 / Dock 栏遮挡设计的免 Root 避让加工器')
            .fontSize(AppTypography.caption)
            .fontColor(AppColors.textSecondary)
        }
        .alignItems(HorizontalAlign.Start)
        .layoutWeight(1)

        // Offline Security Status Pill
        Row({ space: AppSpacing.xs }) {
          Circle({ width: 6, height: 6 })
            .fill(AppColors.accent)
          Text('离线隔离')
            .fontSize(AppTypography.caption)
            .fontWeight(FontWeight.Bold)
            .fontColor(AppColors.primaryDark)
        }
        .padding({ left: 10, right: 10, top: 5, bottom: 5 })
        .borderRadius(AppRadii.pill)
        .backgroundColor(AppColors.accentSubtle)
        .border({ width: 1, color: AppColors.accentLight })
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)

      // Certificate Fingerprint Card
      Row({ space: AppSpacing.sm }) {
        Text('HUKS 签名证书')
          .fontSize(AppTypography.micro)
          .fontWeight(FontWeight.Bold)
          .fontColor(AppColors.primaryDark)

        Text(this.getDisplayFingerprint())
          .id('certificate-fingerprint')
          .fontSize(AppTypography.micro)
          .fontColor(AppColors.textSecondary)
          .fontWeight(FontWeight.Regular)
          .maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
          .layoutWeight(1)
      }
      .width('100%')
      .padding({ left: AppSpacing.md, right: AppSpacing.md, top: 8, bottom: 8 })
      .borderRadius(AppRadii.sm)
      .backgroundColor(AppColors.bgMutedLight)
      .border({ width: 1, color: AppColors.borderSubtle })
    }
    .width('100%')
  }
}
