/**
 * AppTheme - Design tokens and visual style constants for HarmonyOS APK Dock Padding Tool.
 * Refined for modern HarmonyOS aesthetics, high legibility, and tablet/phone responsiveness.
 */

export class AppColors {
  // Brand & Accent Palette (Harmonious Jade Slate & Emerald)
  static readonly primaryDark = '#103538';
  static readonly primary = '#16484C';
  static readonly primaryLight = '#23656A';
  static readonly primarySubtle = '#E6F0EE';

  // Luminous Emerald Accent (Dock avoid zone, progress bar, badges)
  static readonly accent = '#1EA87A';
  static readonly accentLight = '#32C995';
  static readonly accentSubtle = '#E2F7F0';

  // Surfaces & Backgrounds
  static readonly bgBase = '#F2F6F4';
  static readonly bgCard = '#FFFFFF';
  static readonly bgCardElevated = '#FFFFFF';
  static readonly bgMuted = '#EBF1EE';
  static readonly bgMutedLight = '#F4F8F6';
  static readonly bgOverlay = '#80000000';

  // Car Head-Unit Preview Elements
  static readonly previewScreenFrame = '#183437';
  static readonly previewScreenGlass = '#0C1C1E';
  static readonly previewRoadLine1 = '#204347';
  static readonly previewRoadLine2 = '#1B373A';
  static readonly previewDockAvoidance = '#2FC895';
  static readonly previewDockBar = '#0E1F21';

  // Typography & Text Hierarchy
  static readonly textPrimary = '#0D1E20';
  static readonly textSecondary = '#485E5C';
  static readonly textMuted = '#7B918E';
  static readonly textInverse = '#FFFFFF';

  // Feedback & Status
  static readonly success = '#1EA87A';
  static readonly successSubtle = '#E4F8F1';
  static readonly warning = '#D97706';
  static readonly warningSubtle = '#FEF3C7';
  static readonly danger = '#B8382E';
  static readonly dangerSubtle = '#FDF0EE';

  // Borders & Dividers
  static readonly borderSubtle = '#DEE8E5';
  static readonly borderMedium = '#C4D6D2';
}

export class AppRadii {
  static readonly xs = 6;
  static readonly sm = 10;
  static readonly md = 14;
  static readonly lg = 18;
  static readonly xl = 22;
  static readonly xxl = 28;
  static readonly pill = 999;
}

export class AppSpacing {
  static readonly xs = 4;
  static readonly sm = 8;
  static readonly md = 12;
  static readonly lg = 16;
  static readonly xl = 20;
  static readonly xxl = 24;
  static readonly xxxl = 32;
}

export class AppTypography {
  static readonly display = 24;
  static readonly title = 20;
  static readonly subtitle = 16;
  static readonly body = 14;
  static readonly caption = 12;
  static readonly micro = 11;
}
