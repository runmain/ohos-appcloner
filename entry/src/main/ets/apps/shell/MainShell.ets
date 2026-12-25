import { AppDependencies } from './AppDependencies';
import { GenerationState } from '../features/dockpadding/models/GenerationState';
import { HistoryItem, HistoryStore } from '../features/dockpadding/models/HistoryStore';
import { ApkProcessor } from '../features/dockpadding/services/ApkProcessor';
import { DockPaddingPage } from '../features/dockpadding/pages/DockPaddingPage';
import { ExportPage } from '../features/dockpadding/pages/ExportPage';
import { ProgressOverlay } from '../features/dockpadding/components/ProgressOverlay';
import { ExportNameDialog } from '../features/dockpadding/components/ExportNameDialog';
import { GenerationPhase } from '../../shared/contracts/DockPaddingContracts';
import { AppColors, AppRadii, AppTypography } from '../theme/AppTheme';

@Entry
@ComponentV2
struct MainShell {
  @Local state: GenerationState = new GenerationState();
  @Local history: HistoryStore = new HistoryStore(AppDependencies.context().filesDir);
  @Local currentTabIndex: number = 0;
  @Local pendingExportItem: HistoryItem | undefined = undefined;
  @Local exportFileNameInput: string = '';
  @Local exportFileNameError: string = '';
  private processor: ApkProcessor = new ApkProcessor(AppDependencies.context(), this.state, this.history);

  private openExportDialog(item: HistoryItem): void {
    if (this.state.busy) {
      return;
    }
    this.pendingExportItem = item;
    this.exportFileNameInput = HistoryStore.defaultExportNameForItem(item);
    this.exportFileNameError = '';
  }

  private updateExportFileName(nextValue: string): void {
    this.exportFileNameInput = nextValue;
    try {
      HistoryStore.normalizeExportName(nextValue);
      this.exportFileNameError = '';
    } catch (error) {
      this.exportFileNameError = (error as Error).message;
    }
  }

  private confirmExportDialog(): void {
    const item = this.pendingExportItem;
    if (item === undefined) {
      return;
    }
    try {
      const normalized: string = HistoryStore.normalizeExportName(this.exportFileNameInput);
      this.pendingExportItem = undefined;
      this.exportFileNameError = '';
      this.processor.exportItem(item, normalized);
    } catch (error) {
      this.exportFileNameError = (error as Error).message;
    }
  }

  aboutToAppear(): void {
    this.state.setRatio((AppDependencies.launch.ratioTenths / 10).toString());
    this.processor.initialize().then(() => {
      if (AppDependencies.launch.inputName.length > 0) {
        this.processor.selectInput(AppDependencies.launch.inputName);
      }
    });
  }

  aboutToDisappear(): void {
    this.processor.dispose();
  }

  @Builder
  TabBuilder(index: number, title: string, showHistoryBadge: boolean = false) {
    Column({ space: 4 }) {
      Row({ space: 4 }) {
        Text(title)
          .fontSize(AppTypography.body)
          .fontWeight(this.currentTabIndex === index ? FontWeight.Bold : FontWeight.Medium)
          .fontColor(this.currentTabIndex === index ? AppColors.primary : AppColors.textMuted)

        if (showHistoryBadge && this.history.items.length > 0) {
          Text(this.history.items.length.toString())
            .id('export-tab-badge')
            .fontSize(10)
            .fontWeight(FontWeight.Bold)
            .fontColor(AppColors.textInverse)
            .backgroundColor(AppColors.accent)
            .borderRadius(AppRadii.pill)
            .padding({ left: 6, right: 6, top: 1, bottom: 1 })
        }
      }

      Row()
        .width(36)
        .height(3)
        .borderRadius(1.5)
        .backgroundColor(this.currentTabIndex === index ? AppColors.primary : Color.Transparent)
    }
    .width('100%')
    .height(48)
    .justifyContent(FlexAlign.Center)
  }

  build() {
    Stack() {
      Column() {
        // Top status bar avoidance surface (matches top tab bar background)
        Column() {
          if (AppDependencies.safeArea.topAvoidHeight > 0) {
            Blank().height(AppDependencies.safeArea.topAvoidHeight)
          }

          // Top Tab Bar
          Row() {
            Row() {
              this.TabBuilder(0, '避让设置')
            }
            .id('tab-dock-padding')
            .layoutWeight(1)
            .enabled(!this.state.busy)
            .opacity(this.state.busy && this.currentTabIndex !== 0 ? 0.5 : 1)
            .onClick(() => {
              if (!this.state.busy) {
                this.currentTabIndex = 0;
              }
            })

            Row() {
              this.TabBuilder(1, '导出 APK', true)
            }
            .id('tab-export')
            .layoutWeight(1)
            .enabled(!this.state.busy)
            .opacity(this.state.busy && this.currentTabIndex !== 1 ? 0.5 : 1)
            .onClick(() => {
              if (!this.state.busy) {
                this.currentTabIndex = 1;
              }
            })
          }
          .width('100%')
          .height(48)
        }
        .width('100%')
        .backgroundColor(AppColors.bgCard)
        .border({ width: { bottom: 1 }, color: AppColors.borderSubtle })

        // Tab Content Views
        Stack() {
          if (this.currentTabIndex === 0) {
            DockPaddingPage({
              state: this.state,
              history: this.history,
              processor: this.processor,
              topAvoidHeight: 0,
              bottomAvoidHeight: AppDependencies.safeArea.bottomAvoidHeight,
              onNavigateToExport: () => {
                if (!this.state.busy) {
                  this.currentTabIndex = 1;
                }
              }
            })
          } else {
            ExportPage({
              state: this.state,
              history: this.history,
              processor: this.processor,
              topAvoidHeight: 0,
              bottomAvoidHeight: AppDependencies.safeArea.bottomAvoidHeight,
              onRequestExport: (item: HistoryItem) => {
                this.openExportDialog(item);
              }
            })
          }
        }
        .layoutWeight(1)
        .width('100%')
      }
      .width('100%')
      .height('100%')
      .backgroundColor(AppColors.bgBase)
      .expandSafeArea([SafeAreaType.SYSTEM], [SafeAreaEdge.TOP, SafeAreaEdge.BOTTOM])

      // Full-screen non-dismissible 5-Stage Progress Overlay blocking top tabs & all touches
      if (this.state.phase === GenerationPhase.Generating) {
        ProgressOverlay({
          step: this.state.step > 0 ? this.state.step : 1,
          percent: this.state.percent,
          stageMessage: this.state.stageMessage.length > 0 ? this.state.stageMessage : '准备离线生成...',
          totalElapsedMs: this.state.totalElapsedMs,
          stepElapsedList: [
            this.state.stepElapsedMs(1),
            this.state.stepElapsedMs(2),
            this.state.stepElapsedMs(3),
            this.state.stepElapsedMs(4),
            this.state.stepElapsedMs(5)
          ]
        })
      }

      // Full-screen Export Filename Edit Dialog
      if (this.pendingExportItem !== undefined) {
        ExportNameDialog({
          item: this.pendingExportItem,
          value: this.exportFileNameInput,
          errorText: this.exportFileNameError,
          onValueChange: (val: string) => {
            this.updateExportFileName(val);
          },
          onResetDefault: () => {
            if (this.pendingExportItem !== undefined) {
              this.updateExportFileName(HistoryStore.defaultExportNameForItem(this.pendingExportItem));
            }
          },
          onCancel: () => {
            this.pendingExportItem = undefined;
            this.exportFileNameError = '';
          },
          onConfirm: () => {
            this.confirmExportDialog();
          }
        })
      }
    }
    .width('100%')
    .height('100%')
    .backgroundColor(AppColors.bgBase)
    .expandSafeArea([SafeAreaType.SYSTEM, SafeAreaType.CUTOUT],
      [SafeAreaEdge.TOP, SafeAreaEdge.BOTTOM, SafeAreaEdge.START, SafeAreaEdge.END])
  }
}
