/**
 * WindowSafeAreaState - Holds dynamic safe area metrics for immersive full-screen layout.
 * Observed via @ObservedV2 for reactive padding in UI components.
 */
@ObservedV2
export class WindowSafeAreaState {
  @Trace topAvoidHeight: number = 0;
  @Trace bottomAvoidHeight: number = 0;

  setTopAvoid(height: number): void {
    if (height >= 0 && height !== this.topAvoidHeight) {
      this.topAvoidHeight = height;
    }
  }

  setBottomAvoid(height: number): void {
    if (height >= 0 && height !== this.bottomAvoidHeight) {
      this.bottomAvoidHeight = height;
    }
  }
}
