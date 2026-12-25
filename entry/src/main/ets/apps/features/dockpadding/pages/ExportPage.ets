import { HistoryItem, HistoryStore } from '../models/HistoryStore';
import { ApkProcessor } from '../services/ApkProcessor';
import { GenerationState } from '../models/GenerationState';
import { AppColors, AppRadii, AppSpacing, AppTypography } from '../../../theme/AppTheme';
import { HistorySection } from '../components/HistorySection';

@ComponentV2
export struct ExportPage {
  @Param state: GenerationState = new GenerationState();
  @Param history: HistoryStore = new HistoryStore('');
  @Param processor: ApkProcessor | undefined = undefined;
  @Param topAvoidHeight: number = 0;
  @Param bottomAvoidHeight: number = 0;
  @Event onRequestExport: (item: HistoryItem) => void = (_item: HistoryItem) => {};

  private confirmDelete(item: HistoryItem): void {
    try {
      this.getUIContext().getPromptAction().showDialog({
        title: '删除已生成 APK？',
        message: item.fileName,
        buttons: [
          { text: '取消', color: AppColors.textSecondary },
          { text: '删除', color: AppColors.danger }
        ]
      }).then((result) => {
        if (result.index === 1 && !this.state.busy) {
          this.history.deleteConfirmed(item);
        }
      }).catch((error: Error) => {
        this.state.errorMessage = error.message;
      });
    } catch (error) {
      this.state.errorMessage = (error as Error).message;
    }
  }

  build() {
    Scroll() {
      Column() {
        Column({ space: AppSpacing.lg }) {
          // Export Page Header
          Row() {
            Column({ space: 2 }) {
              Text('导出已加工 APK')
                .fontSize(AppTypography.title)
                .fontWeight(FontWeight.Bold)
                .fontColor(AppColors.textPrimary)
              Text('管理与保存垫高后的 APK 安装包至系统目录')
                .fontSize(AppTypography.caption)
                .fontColor(AppColors.textSecondary)
            }
            .alignItems(HorizontalAlign.Start)

            Blank()

            Row({ space: AppSpacing.xs }) {
              Circle({ width: 6, height: 6 }).fill(AppColors.accent)
              Text('可安装')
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

          // Tips Banner
          Row({ space: AppSpacing.sm }) {
            Column({ space: 4 }) {
              Text('离线签名与车机安装说明')
                .fontSize(AppTypography.caption)
                .fontWeight(FontWeight.Bold)
                .fontColor(AppColors.primaryDark)
              Text('所有加工后的 APK 均通过本设备独立的 HUKS 硬件密钥完成 V2 签名、16 KiB / 4 B 规范对齐与完整性校验（兼容 Android 9+ 车机与手机）。点击“导出 APK”存入系统 Downloads 目录后即可安装。')
                .fontSize(AppTypography.caption)
                .fontColor(AppColors.textSecondary)
                .lineHeight(18)
            }
            .alignItems(HorizontalAlign.Start)
            .layoutWeight(1)
          }
          .width('100%')
          .padding(AppSpacing.md)
          .borderRadius(AppRadii.md)
          .backgroundColor(AppColors.primarySubtle)

          // Error Message Banner (e.g. export / delete error feedback)
          if (this.state.errorMessage.length > 0) {
            Row({ space: AppSpacing.sm }) {
              Text('⚠ ' + this.state.errorMessage)
                .id('export-error')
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

          // History / Staged Artifacts List
          HistorySection({
            items: this.history.items,
            history: this.history,
            busy: this.state.busy,
            onExport: (item: HistoryItem) => {
              this.onRequestExport(item);
            },
            onDelete: (item: HistoryItem) => {
              this.confirmDelete(item);
            }
          })

          // Extra spacing at bottom so content avoids navigation indicator
          Blank().height(24 + this.bottomAvoidHeight)
        }
        .width('100%')
        .constraintSize({ maxWidth: 680 })
        .padding({ left: AppSpacing.lg, right: AppSpacing.lg, top: AppSpacing.lg })
      }
      .width('100%')
      .alignItems(HorizontalAlign.Center)
    }
    .width('100%')
    .height('100%')
    .scrollBar(BarState.Auto)
    .edgeEffect(EdgeEffect.Spring)
  }
}
