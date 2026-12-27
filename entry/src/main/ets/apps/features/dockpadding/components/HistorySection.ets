import { HistoryItem, HistoryStore } from '../models/HistoryStore';
import { GenerationState } from '../models/GenerationState';
import { RatioParser } from '../models/RatioParser';
import { FileOps } from '../../../../shared/contracts/FileOps';
import { AppColors, AppRadii, AppSpacing, AppTypography } from '../../../theme/AppTheme';

@ComponentV2
export struct HistorySection {
  @Param items: HistoryItem[] = [];
  @Param history: HistoryStore | undefined = undefined;
  @Param busy: boolean = false;
  @Event onExport: (item: HistoryItem) => void = (_item: HistoryItem) => {};
  @Event onDelete: (item: HistoryItem) => void = (_item: HistoryItem) => {};

  private getItemSize(item: HistoryItem): string {
    try {
      const path = item.report?.outputApkPath;
      if (path && FileOps.exists(path)) {
        const bytes = FileOps.size(path);
        if (bytes < 1048576) {
          return (bytes / 1024).toFixed(1) + ' KiB';
        }
        return (bytes / 1048576).toFixed(1) + ' MiB';
      }
    } catch {
      // Ignore fallback
    }
    return '';
  }

  private formatTime(timestamp: number): string {
    if (!timestamp || timestamp <= 0) {
      return '';
    }
    try {
      const d = new Date(timestamp);
      const m = (d.getMonth() + 1).toString().padStart(2, '0');
      const day = d.getDate().toString().padStart(2, '0');
      const h = d.getHours().toString().padStart(2, '0');
      const min = d.getMinutes().toString().padStart(2, '0');
      return m + '-' + day + ' ' + h + ':' + min;
    } catch {
      return '';
    }
  }

  build() {
    Column({ space: AppSpacing.md }) {
      // Header with count badge
      Row() {
        Row({ space: AppSpacing.xs }) {
          Text('已生成 APK 列表')
            .fontSize(AppTypography.subtitle)
            .fontWeight(FontWeight.Bold)
            .fontColor(AppColors.textPrimary)

          Text('（' + this.items.length.toString() + '）')
            .fontSize(AppTypography.subtitle)
            .fontWeight(FontWeight.Bold)
            .fontColor(AppColors.primary)
        }

        Blank()

        Text('独立沙箱存储')
          .fontSize(AppTypography.caption)
          .fontColor(AppColors.textMuted)
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)

      if (this.items.length === 0) {
        // Empty State
        Column({ space: AppSpacing.xs }) {
          Text('暂无生成的 APK 产物')
            .fontSize(AppTypography.caption)
            .fontColor(AppColors.textMuted)
          Text('在“避让设置”Tab 生成的 APK 将保存在此，可再次导出到系统目录')
            .fontSize(AppTypography.micro)
            .fontColor(AppColors.textMuted)
        }
        .width('100%')
        .padding({ top: AppSpacing.xxl, bottom: AppSpacing.xxl })
        .alignItems(HorizontalAlign.Center)
      } else {
        // List of Staged APK Items
        ForEach(this.items, (item: HistoryItem) => {
          Column({ space: AppSpacing.sm }) {
            // Top info: file name and ratio badge
            Row() {
              Text(item.fileName)
                .fontSize(AppTypography.body)
                .fontWeight(FontWeight.Medium)
                .fontColor(AppColors.textPrimary)
                .maxLines(1)
                .textOverflow({ overflow: TextOverflow.Ellipsis })
                .layoutWeight(1)

              // Ratio Pill
              Row() {
                Text(RatioParser.format(item.ratioTenths))
                  .fontSize(AppTypography.caption)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(AppColors.primaryDark)
              }
              .padding({ left: 8, right: 8, top: 3, bottom: 3 })
              .borderRadius(AppRadii.xs)
              .backgroundColor(AppColors.primarySubtle)
            }
            .width('100%')
            .alignItems(VerticalAlign.Center)

            if (item.report.skipNativeLibraries === true && item.report.nativeLibrariesPreserved !== undefined) {
              Text('跳过本地库改造 · 保留 ' + item.report.nativeLibrariesPreserved.toString() + ' 个 SO')
                .fontSize(AppTypography.caption)
                .fontWeight(FontWeight.Medium)
                .fontColor(AppColors.warning)
                .width('100%')
            } else if (item.report.skipNativeLibraries === true) {
              Text('旧记录 · SO 保留状态未验证')
                .fontSize(AppTypography.caption)
                .fontColor(AppColors.textSecondary)
                .width('100%')
            }

            // Details: Size, export status, and creation time
            Row({ space: AppSpacing.sm }) {
              if (this.getItemSize(item).length > 0) {
                Text(this.getItemSize(item))
                  .fontSize(AppTypography.caption)
                  .fontColor(AppColors.textSecondary)

                Text('·')
                  .fontSize(AppTypography.caption)
                  .fontColor(AppColors.textMuted)
              }

              Text(this.exportStatusText(item))
                .layoutWeight(1)
                .fontSize(AppTypography.caption)
                .fontColor(item.exportStatus === 'verified' ? AppColors.accent : AppColors.warning)

              if (this.formatTime(item.createdAt).length > 0) {
                Text('·')
                  .fontSize(AppTypography.caption)
                  .fontColor(AppColors.textMuted)

                Text(this.formatTime(item.createdAt))
                  .fontSize(AppTypography.caption)
                  .fontColor(AppColors.textMuted)
              }
            }
            .width('100%')

            if (item.exportStatus === 'verified' && item.readbackMs >= 0) {
              Text('生成 ' + GenerationState.formatDuration(item.report.elapsedMs) +
                ' · 导出回读 ' + GenerationState.formatDuration(item.readbackMs))
                .fontSize(AppTypography.caption)
                .fontColor(AppColors.textSecondary)
                .width('100%')
            }

            // Action Buttons: Re-export and Delete
            Row({ space: AppSpacing.md }) {
              Button(item.exportStatus === 'written_unverified' ? '另选位置重试' : '导出 APK')
                .id('export-' + item.id)
                .height(34)
                .fontSize(AppTypography.caption)
                .fontWeight(FontWeight.Medium)
                .fontColor(AppColors.textInverse)
                .backgroundColor(AppColors.primary)
                .borderRadius(AppRadii.sm)
                .enabled(!this.busy)
                .onClick(() => {
                  this.onExport(item);
                })

              Button('删除')
                .id('delete-' + item.id)
                .height(34)
                .fontSize(AppTypography.caption)
                .fontWeight(FontWeight.Medium)
                .fontColor(AppColors.danger)
                .backgroundColor(AppColors.dangerSubtle)
                .borderRadius(AppRadii.sm)
                .enabled(!this.busy)
                .onClick(() => {
                  this.onDelete(item);
                })
            }
            .width('100%')
            .justifyContent(FlexAlign.End)
          }
          .width('100%')
          .padding(AppSpacing.md)
          .borderRadius(AppRadii.md)
          .backgroundColor(AppColors.bgMuted)
        }, (item: HistoryItem) => item.id)
      }
    }
    .width('100%')
    .padding(AppSpacing.lg)
    .borderRadius(AppRadii.lg)
    .backgroundColor(AppColors.bgCard)
    .shadow({ radius: 8, color: '#0A153F42', offsetY: 2 })
  }

  private exportStatusText(item: HistoryItem): string {
    let status = '暂存待导出';
    if (item.exportStatus === 'verified') {
      status = '导出文件回读校验通过';
    } else if (item.exportStatus === 'written_unverified') {
      status = '已写入，无法回读验证';
    } else if (item.exportStatus === 'failed') {
      status = '上次导出失败';
    }
    return item.integrityStatus === 'legacy_unverified'
      ? status + ' · 历史包完整性未核验' : status;
  }
}
