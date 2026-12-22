import { AppColors, AppRadii, AppSpacing, AppTypography } from '../../../theme/AppTheme';
import { CarScreenPreview } from './CarScreenPreview';

@ComponentV2
export struct RatioControlCard {
  @Param ratioText: string = '10';
  @Param ratioTenths: number = 100;
  @Param ratioError: string = '';
  @Param busy: boolean = false;
  @Event onRatioChange: (text: string) => void = (_text: string) => {};

  // Slider operates on integer percentage 0..99
  private get sliderValue(): number {
    const val = Math.floor(this.ratioTenths / 10);
    return Math.max(0, Math.min(99, val));
  }

  build() {
    Column({ space: AppSpacing.md }) {
      Row() {
        Column({ space: 2 }) {
          Text('底部避让比例设置')
            .fontSize(AppTypography.subtitle)
            .fontWeight(FontWeight.Bold)
            .fontColor(AppColors.textPrimary)

          Text('精准调节 (0% - 99.9%)')
            .fontSize(AppTypography.caption)
            .fontColor(AppColors.textMuted)
        }
        .alignItems(HorizontalAlign.Start)

        Blank()

        // Current Value Badge
        Row({ space: 2 }) {
          if (this.ratioError.length > 0) {
            Text('无效')
              .fontSize(AppTypography.caption)
              .fontWeight(FontWeight.Bold)
              .fontColor(AppColors.danger)
          } else {
            Text((this.ratioTenths / 10).toFixed(1))
              .fontSize(AppTypography.subtitle)
              .fontWeight(FontWeight.Bold)
              .fontColor(AppColors.primary)
            Text('%')
              .fontSize(AppTypography.caption)
              .fontWeight(FontWeight.Bold)
              .fontColor(AppColors.primary)
          }
        }
        .id('ratio-badge')
        .padding({ left: 10, right: 10, top: 4, bottom: 4 })
        .borderRadius(AppRadii.sm)
        .backgroundColor(this.ratioError.length > 0 ? AppColors.dangerSubtle : AppColors.primarySubtle)
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)

      // Text Input and Error Feedback
      Row({ space: AppSpacing.sm }) {
        TextInput({ text: this.ratioText, placeholder: '输入比例 (例如 10 或 12.5)' })
          .id('ratio-input')
          .type(InputType.NUMBER_DECIMAL)
          .fontSize(AppTypography.body)
          .fontWeight(FontWeight.Medium)
          .fontColor(AppColors.textPrimary)
          .backgroundColor(this.ratioError.length > 0 ? AppColors.dangerSubtle : AppColors.bgMutedLight)
          .border({
            width: 1.5,
            color: this.ratioError.length > 0 ? AppColors.danger : AppColors.borderSubtle
          })
          .borderRadius(AppRadii.md)
          .height(44)
          .layoutWeight(1)
          .enabled(!this.busy)
          .onChange((text: string) => {
            this.onRatioChange(text);
          })

        Text('%')
          .fontSize(AppTypography.subtitle)
          .fontWeight(FontWeight.Bold)
          .fontColor(AppColors.textSecondary)
          .padding({ right: 6 })
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)

      // Live Error Message
      if (this.ratioError.length > 0) {
        Row({ space: 4 }) {
          Text('⚠ ' + this.ratioError)
            .id('ratio-error')
            .fontSize(AppTypography.caption)
            .fontColor(AppColors.danger)
            .fontWeight(FontWeight.Medium)
        }
        .width('100%')
      }

      // Quick Preset Pills (0%, 5%, 10%, 15%)
      Row({ space: AppSpacing.sm }) {
        ForEach([0, 5, 10, 15], (preset: number) => {
          Button(preset.toString() + '%')
            .id('preset-' + preset.toString())
            .layoutWeight(1)
            .height(34)
            .fontSize(AppTypography.caption)
            .fontWeight(FontWeight.Medium)
            .fontColor(
              this.ratioError.length === 0 && this.ratioTenths === preset * 10
                ? AppColors.textInverse
                : AppColors.primary
            )
            .backgroundColor(
              this.ratioError.length === 0 && this.ratioTenths === preset * 10
                ? AppColors.primary
                : AppColors.primarySubtle
            )
            .borderRadius(AppRadii.sm)
            .enabled(!this.busy)
            .onClick(() => {
              this.onRatioChange(preset.toString());
            })
        }, (preset: number) => preset.toString())
      }
      .width('100%')

      // Smooth Integer Slider
      Column({ space: 4 }) {
        Slider({
          value: this.sliderValue,
          min: 0,
          max: 99,
          step: 1,
          style: SliderStyle.InSet
        })
          .id('ratio-slider')
          .width('100%')
          .blockColor(AppColors.primary)
          .trackColor(AppColors.borderSubtle)
          .selectedColor(AppColors.primary)
          .enabled(!this.busy)
          .onChange((value: number, mode: SliderChangeMode) => {
            if (mode === SliderChangeMode.Moving || mode === SliderChangeMode.End || mode === SliderChangeMode.Click) {
              this.onRatioChange(value.toString());
            }
          })

        Row() {
          Text('0% 原高')
            .fontSize(AppTypography.micro)
            .fontColor(AppColors.textMuted)
          Blank()
          Text('25%')
            .fontSize(AppTypography.micro)
            .fontColor(AppColors.textMuted)
          Blank()
          Text('50% 居中')
            .fontSize(AppTypography.micro)
            .fontColor(AppColors.textMuted)
          Blank()
          Text('99%')
            .fontSize(AppTypography.micro)
            .fontColor(AppColors.textMuted)
        }
        .width('100%')
        .padding({ left: 4, right: 4 })
      }
      .width('100%')

      // Live Car Screen Visual Preview
      CarScreenPreview({
        ratioTenths: this.ratioError.length > 0 ? 0 : this.ratioTenths,
        invalid: this.ratioError.length > 0
      })
    }
    .width('100%')
    .padding(AppSpacing.lg)
    .borderRadius(AppRadii.lg)
    .backgroundColor(AppColors.bgCard)
    .shadow({ radius: 10, color: '#0C103538', offsetY: 3 })
  }
}
