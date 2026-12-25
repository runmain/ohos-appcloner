import { AppColors, AppRadii, AppSpacing, AppTypography } from '../../../theme/AppTheme';
import { HistoryItem } from '../models/HistoryStore';

@ComponentV2
export struct ExportNameDialog {
  @Param item: HistoryItem | undefined = undefined;
  @Param value: string = '';
  @Param errorText: string = '';
  @Event onValueChange: (nextValue: string) => void = (_v: string) => {};
  @Event onResetDefault: () => void = () => {};
  @Event onCancel: () => void = () => {};
  @Event onConfirm: () => void = () => {};

  private versionLabel(): string {
    if (this.item === undefined) {
      return '';
    }
    const vName: string = this.item.report.versionName !== undefined ? this.item.report.versionName.trim() : '';
    return vName.length > 0 ? vName : this.item.report.versionCode;
  }

  build() {
    Stack({ alignContent: Alignment.Center }) {
      Rect()
        .width('100%')
        .height('100%')
        .fill(AppColors.bgOverlay)
        .expandSafeArea([SafeAreaType.SYSTEM, SafeAreaType.CUTOUT],
          [SafeAreaEdge.TOP, SafeAreaEdge.BOTTOM, SafeAreaEdge.START, SafeAreaEdge.END])
        .onClick(() => {
          this.onCancel();
        })

      Column() {
        Column({ space: AppSpacing.md }) {
          Row() {
            Text('修改导出文件名')
              .fontSize(AppTypography.title)
              .fontWeight(FontWeight.Bold)
              .fontColor(AppColors.textPrimary)
            Blank()
            Text('恢复默认')
              .id('export-filename-reset')
              .fontSize(AppTypography.caption)
              .fontWeight(FontWeight.Medium)
              .fontColor(AppColors.primary)
              .padding({ left: 8, right: 4, top: 4, bottom: 4 })
              .onClick(() => {
                this.onResetDefault();
              })
          }
          .width('100%')
          .alignItems(VerticalAlign.Center)

          if (this.item !== undefined) {
            Text('原文件：' + this.item.sourceName + ' · 版本：' + this.versionLabel())
              .fontSize(AppTypography.caption)
              .fontColor(AppColors.textSecondary)
              .maxLines(2)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
              .width('100%')
          }

          TextInput({ text: this.value, placeholder: '请输入导出文件名（默认自动补全 .apk）' })
            .id('export-filename-input')
            .width('100%')
            .height(44)
            .fontSize(AppTypography.body)
            .fontColor(AppColors.textPrimary)
            .backgroundColor(AppColors.bgMuted)
            .borderRadius(AppRadii.md)
            .border({
              width: 1.5,
              color: this.errorText.length > 0 ? AppColors.danger : AppColors.borderSubtle
            })
            .padding({ left: AppSpacing.md, right: AppSpacing.md })
            .cancelButton({ style: CancelButtonStyle.INPUT })
            .onChange((val: string) => {
              this.onValueChange(val);
            })

          if (this.errorText.length > 0) {
            Text(this.errorText)
              .id('export-filename-error')
              .fontSize(AppTypography.caption)
              .fontColor(AppColors.danger)
              .width('100%')
          } else {
            Text('默认格式为“源文件名.版本号.apk”，未填 .apk 后缀时将自动补全')
              .fontSize(AppTypography.micro)
              .fontColor(AppColors.textMuted)
              .width('100%')
          }

          Row({ space: AppSpacing.md }) {
            Button('取消')
              .id('export-dialog-cancel')
              .layoutWeight(1)
              .height(42)
              .fontSize(AppTypography.body)
              .fontWeight(FontWeight.Medium)
              .fontColor(AppColors.textSecondary)
              .backgroundColor(AppColors.bgMuted)
              .borderRadius(AppRadii.md)
              .onClick(() => {
                this.onCancel();
              })

            Button('确认导出')
              .id('export-dialog-confirm')
              .layoutWeight(1)
              .height(42)
              .fontSize(AppTypography.body)
              .fontWeight(FontWeight.Bold)
              .fontColor(AppColors.textInverse)
              .backgroundColor(this.errorText.length === 0 && this.value.trim().length > 0
                ? AppColors.primary : AppColors.textMuted)
              .borderRadius(AppRadii.md)
              .enabled(this.errorText.length === 0 && this.value.trim().length > 0)
              .onClick(() => {
                this.onConfirm();
              })
          }
          .width('100%')
          .margin({ top: AppSpacing.xs })
        }
        .width('100%')
        .constraintSize({ maxWidth: 480 })
        .padding(AppSpacing.xl)
        .borderRadius(AppRadii.xl)
        .backgroundColor(AppColors.bgCard)
        .shadow({ radius: 24, color: '#40000000', offsetY: 6 })
        .onClick(() => {})
      }
      .width('100%')
      .padding({ left: AppSpacing.lg, right: AppSpacing.lg })
      .alignItems(HorizontalAlign.Center)
    }
    .id('export-name-dialog')
    .width('100%')
    .height('100%')
    .expandSafeArea([SafeAreaType.SYSTEM, SafeAreaType.CUTOUT],
      [SafeAreaEdge.TOP, SafeAreaEdge.BOTTOM, SafeAreaEdge.START, SafeAreaEdge.END])
  }
}
