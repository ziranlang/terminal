// Generated from the ZX01 image descriptor table.
export interface TerminalOptions {
  fastScrollModifier?: "none" | "alt" | "ctrl" | "shift";
  windowsMode?: boolean;
  allowProposedApi?: boolean;
  allowTransparency?: boolean;
  altClickMovesCursor?: boolean;
  convertEol?: boolean;
  cursorBlink?: boolean;
  cursorStyle?: "block" | "underline" | "bar";
  cursorWidth?: number;
  cursorInactiveStyle?: "outline" | "block" | "bar" | "underline" | "none";
  customGlyphs?: boolean;
  disableStdin?: boolean;
  documentOverride?: any | null;
  drawBoldTextInBrightColors?: boolean;
  fastScrollSensitivity?: number;
  fontSize?: number;
  fontFamily?: string;
  fontWeight?: FontWeight;
  fontWeightBold?: FontWeight;
  ignoreBracketedPasteMode?: boolean;
  letterSpacing?: number;
  lineHeight?: number;
  linkHandler?: ILinkHandler | null;
  logLevel?: LogLevel;
  logger?: ILogger | null;
  macOptionIsMeta?: boolean;
  macOptionClickForcesSelection?: boolean;
  minimumContrastRatio?: number;
  reflowCursorLine?: boolean;
  rescaleOverlappingGlyphs?: boolean;
  rightClickSelectsWord?: boolean;
  screenReaderMode?: boolean;
  scrollback?: number;
  scrollOnEraseInDisplay?: boolean;
  scrollOnUserInput?: boolean;
  scrollSensitivity?: number;
  smoothScrollDuration?: number;
  tabStopWidth?: number;
  theme?: ITheme;
  windowsPty?: IWindowsPty;
  wordSeparator?: string;
  windowOptions?: IWindowOptions;
  overviewRuler?: IOverviewRulerOptions;
  cols?: number;
  rows?: number;
}

export type FontWeight =
  | "normal"
  | "bold"
  | "100"
  | "200"
  | "300"
  | "400"
  | "500"
  | "600"
  | "700"
  | "800"
  | "900"
  | number;
export type LogLevel = "trace" | "debug" | "info" | "warn" | "error" | "off";

export interface Terminal {
  readonly element: import("ziran").Element | undefined;
  readonly textarea: import("ziran").Element | undefined;
  readonly rows: number;
  readonly cols: number;
  readonly buffer: IBufferNamespace;
  readonly markers: readonly IMarker[];
  readonly parser: IParser;
  readonly unicode: IUnicodeHandling;
  readonly modes: IModes;
  options: ITerminalOptions;
  onBell: IEvent<void>;
  onBinary: IEvent<string>;
  onCursorMove: IEvent<void>;
  onData: IEvent<string>;
  onKey: IEvent<{ key: string; domEvent: import("ziran").KeyEvent }>;
  onLineFeed: IEvent<void>;
  onRender: IEvent<{ start: number; end: number }>;
  onWriteParsed: IEvent<void>;
  onResize: IEvent<{ cols: number; rows: number }>;
  onScroll: IEvent<number>;
  onSelectionChange: IEvent<void>;
  onTitleChange: IEvent<string>;
  blur: () => void;
  focus: () => void;
  input: (arg0: string, arg1?: boolean) => void;
  resize: (arg0: number, arg1: number) => void;
  open: (arg0?: import("ziran").Element) => import("ziran").Element;
  attachCustomKeyEventHandler: (
    arg0: (arg0: import("ziran").KeyEvent) => boolean
  ) => void;
  attachCustomWheelEventHandler: (
    arg0: (arg0: import("ziran").WheelEvent) => boolean
  ) => void;
  registerLinkProvider: (arg0: ILinkProvider) => IDisposable;
  registerCharacterJoiner: (arg0: (arg0: string) => [number, number][]) => number;
  deregisterCharacterJoiner: (arg0: number) => void;
  registerMarker: (arg0?: number) => IMarker;
  registerDecoration: (arg0: IDecorationOptions) => IDecoration | undefined;
  hasSelection: () => boolean;
  getSelection: () => string;
  getSelectionPosition: () => IBufferRange | undefined;
  clearSelection: () => void;
  select: (arg0: number, arg1: number, arg2: number) => void;
  selectAll: () => void;
  selectLines: (arg0: number, arg1: number) => void;
  dispose: () => void;
  scrollLines: (arg0: number) => void;
  scrollPages: (arg0: number) => void;
  scrollToTop: () => void;
  scrollToBottom: () => void;
  scrollToLine: (arg0: number) => void;
  clear: () => void;
  write: (arg0: string | Uint8Array | number[], arg1?: () => void) => void;
  writeln: (arg0: string | Uint8Array | number[], arg1?: () => void) => void;
  paste: (arg0: string) => void;
  refresh: (arg0: number, arg1: number) => void;
  clearTextureAtlas: () => void;
  reset: () => void;
  loadAddon: (arg0: ITerminalAddon) => void;
}

export interface IMarker {
  dispose: () => void;
  onDispose: IEvent<void>;
  readonly isDisposed: boolean;
  readonly id: number;
  readonly line: number;
}

export interface ITerminalOptions {
  fastScrollModifier?: "none" | "alt" | "ctrl" | "shift";
  windowsMode?: boolean;
  allowProposedApi?: boolean;
  allowTransparency?: boolean;
  altClickMovesCursor?: boolean;
  convertEol?: boolean;
  cursorBlink?: boolean;
  cursorStyle?: "block" | "underline" | "bar";
  cursorWidth?: number;
  cursorInactiveStyle?: "outline" | "block" | "bar" | "underline" | "none";
  customGlyphs?: boolean;
  disableStdin?: boolean;
  documentOverride?: any | null;
  drawBoldTextInBrightColors?: boolean;
  fastScrollSensitivity?: number;
  fontSize?: number;
  fontFamily?: string;
  fontWeight?: FontWeight;
  fontWeightBold?: FontWeight;
  ignoreBracketedPasteMode?: boolean;
  letterSpacing?: number;
  lineHeight?: number;
  linkHandler?: ILinkHandler | null;
  logLevel?: LogLevel;
  logger?: ILogger | null;
  macOptionIsMeta?: boolean;
  macOptionClickForcesSelection?: boolean;
  minimumContrastRatio?: number;
  reflowCursorLine?: boolean;
  rescaleOverlappingGlyphs?: boolean;
  rightClickSelectsWord?: boolean;
  screenReaderMode?: boolean;
  scrollback?: number;
  scrollOnEraseInDisplay?: boolean;
  scrollOnUserInput?: boolean;
  scrollSensitivity?: number;
  smoothScrollDuration?: number;
  tabStopWidth?: number;
  theme?: ITheme;
  windowsPty?: IWindowsPty;
  wordSeparator?: string;
  windowOptions?: IWindowOptions;
  overviewRuler?: IOverviewRulerOptions;
}

export interface IDisposable {
  dispose: () => void;
}

export interface IDecorationOptions {
  readonly marker: IMarker;
  readonly anchor?: "right" | "left";
  readonly x?: number;
  readonly width?: number;
  readonly height?: number;
  readonly backgroundColor?: string;
  readonly foregroundColor?: string;
  readonly layer?: "bottom" | "top";
  overviewRulerOptions?: IDecorationOverviewRulerOptions;
}

export interface IDecorationOverviewRulerOptions {
  color: string;
  position?: "left" | "center" | "right" | "full";
}

export interface IDecoration {
  dispose: () => void;
  onDispose: IEvent<void>;
  readonly isDisposed: boolean;
  readonly marker: IMarker;
  readonly onRender: IEvent<import("ziran").Element>;
  element: import("ziran").Element | undefined;
  options: IDecorationOptions;
}

export interface ITerminalAddon {
  dispose: () => void;
  activate: (arg0: Terminal) => void;
}

export interface IBufferRange {
  start: IBufferCellPosition;
  end: IBufferCellPosition;
}

export interface IBufferCellPosition {
  x: number;
  y: number;
}

export type IEvent<T, U = void> = (arg0: (arg0: T) => any) => IDisposable;

export interface ILinkProvider {
  provideLinks: (arg0: number, arg1: (arg0: ILink[] | undefined) => void) => void;
}

export interface ILink {
  range: IBufferRange;
  text: string;
  decorations?: ILinkDecorations;
  activate: (arg0: import("ziran").PointerEvent, arg1: string) => void;
  hover?: (arg0: import("ziran").PointerEvent, arg1: string) => void;
  leave?: (arg0: import("ziran").PointerEvent, arg1: string) => void;
  dispose?: () => void;
}

export interface ILinkDecorations {
  pointerCursor: boolean;
  underline: boolean;
}

export interface IModes {
  readonly applicationCursorKeysMode: boolean;
  readonly applicationKeypadMode: boolean;
  readonly bracketedPasteMode: boolean;
  readonly insertMode: boolean;
  readonly mouseTrackingMode: "none" | "x10" | "vt200" | "drag" | "any";
  readonly originMode: boolean;
  readonly reverseWraparoundMode: boolean;
  readonly sendFocusMode: boolean;
  readonly synchronizedOutputMode: boolean;
  readonly wraparoundMode: boolean;
}

export interface IUnicodeHandling {
  register: (arg0: IUnicodeVersionProvider) => void;
  readonly versions: readonly string[];
  activeVersion: string;
}

export interface IUnicodeVersionProvider {
  readonly version: string;
  wcwidth: (arg0: number) => 0 | 1 | 2;
  charProperties: (arg0: number, arg1: number) => number;
}

export interface IParser {
  registerCsiHandler: (
    arg0: IFunctionIdentifier,
    arg1: (arg0: (number | number[])[]) => boolean | Promise<boolean>
  ) => IDisposable;
  registerDcsHandler: (
    arg0: IFunctionIdentifier,
    arg1: (arg0: string, arg1: (number | number[])[]) => boolean | Promise<boolean>
  ) => IDisposable;
  registerEscHandler: (
    arg0: IFunctionIdentifier,
    arg1: () => boolean | Promise<boolean>
  ) => IDisposable;
  registerOscHandler: (
    arg0: number,
    arg1: (arg0: string) => boolean | Promise<boolean>
  ) => IDisposable;
}

export interface IFunctionIdentifier {
  prefix?: string;
  intermediates?: string;
  final: string;
}

export interface IBufferNamespace {
  readonly active: IBuffer;
  readonly normal: IBuffer;
  readonly alternate: IBuffer;
  onBufferChange: IEvent<IBuffer>;
}

export interface IBuffer {
  readonly type: "normal" | "alternate";
  readonly cursorY: number;
  readonly cursorX: number;
  readonly viewportY: number;
  readonly baseY: number;
  readonly length: number;
  getLine: (arg0: number) => IBufferLine | undefined;
  getNullCell: () => IBufferCell;
}

export interface IBufferCell {
  getWidth: () => number;
  getChars: () => string;
  getCode: () => number;
  getFgColorMode: () => number;
  getBgColorMode: () => number;
  getFgColor: () => number;
  getBgColor: () => number;
  isBold: () => number;
  isItalic: () => number;
  isDim: () => number;
  isUnderline: () => number;
  isBlink: () => number;
  isInverse: () => number;
  isInvisible: () => number;
  isStrikethrough: () => number;
  isOverline: () => number;
  isFgRGB: () => boolean;
  isBgRGB: () => boolean;
  isFgPalette: () => boolean;
  isBgPalette: () => boolean;
  isFgDefault: () => boolean;
  isBgDefault: () => boolean;
  isAttributeDefault: () => boolean;
}

export interface IBufferLine {
  readonly isWrapped: boolean;
  readonly length: number;
  getCell: (arg0: number, arg1?: IBufferCell) => IBufferCell | undefined;
  translateToString: (arg0?: boolean, arg1?: number, arg2?: number) => string;
}

export interface IOverviewRulerOptions {
  width?: number;
  showTopBorder?: boolean;
  showBottomBorder?: boolean;
}

export interface IWindowOptions {
  restoreWin?: boolean;
  minimizeWin?: boolean;
  setWinPosition?: boolean;
  setWinSizePixels?: boolean;
  raiseWin?: boolean;
  lowerWin?: boolean;
  refreshWin?: boolean;
  setWinSizeChars?: boolean;
  maximizeWin?: boolean;
  fullscreenWin?: boolean;
  getWinState?: boolean;
  getWinPosition?: boolean;
  getWinSizePixels?: boolean;
  getScreenSizePixels?: boolean;
  getCellSizePixels?: boolean;
  getWinSizeChars?: boolean;
  getScreenSizeChars?: boolean;
  getIconTitle?: boolean;
  getWinTitle?: boolean;
  pushTitle?: boolean;
  popTitle?: boolean;
  setWinLines?: boolean;
}

export interface IWindowsPty {
  backend?: "conpty" | "winpty";
  buildNumber?: number;
}

export interface ITheme {
  foreground?: string;
  background?: string;
  cursor?: string;
  cursorAccent?: string;
  selection?: string;
  selectionBackground?: string;
  selectionForeground?: string;
  selectionInactiveBackground?: string;
  scrollbarSliderBackground?: string;
  scrollbarSliderHoverBackground?: string;
  scrollbarSliderActiveBackground?: string;
  overviewRulerBorder?: string;
  black?: string;
  red?: string;
  green?: string;
  yellow?: string;
  blue?: string;
  magenta?: string;
  cyan?: string;
  white?: string;
  brightBlack?: string;
  brightRed?: string;
  brightGreen?: string;
  brightYellow?: string;
  brightBlue?: string;
  brightMagenta?: string;
  brightCyan?: string;
  brightWhite?: string;
  extendedAnsi?: string[];
}

export interface ILogger {
  trace: (arg0: string, ...arg1: any[]) => void;
  debug: (arg0: string, ...arg1: any[]) => void;
  info: (arg0: string, ...arg1: any[]) => void;
  warn: (arg0: string, ...arg1: any[]) => void;
  error: (arg0: string, ...arg1: any[]) => void;
}

export interface ILinkHandler {
  activate: (
    arg0: import("ziran").PointerEvent,
    arg1: string,
    arg2: IBufferRange
  ) => void;
  hover?: (
    arg0: import("ziran").PointerEvent,
    arg1: string,
    arg2: IBufferRange
  ) => void;
  leave?: (
    arg0: import("ziran").PointerEvent,
    arg1: string,
    arg2: IBufferRange
  ) => void;
  allowNonHttpProtocols?: boolean;
}

export interface ILocalizableStrings {
  promptLabel: string;
  tooMuchOutput: string;
}

export interface ITerminalInitOnlyOptions {
  cols?: number;
  rows?: number;
}

export interface IDisposableWithEvent {
  dispose: () => void;
  onDispose: IEvent<void>;
  readonly isDisposed: boolean;
}

export interface IViewportRange {
  start: IViewportRangePosition;
  end: IViewportRangePosition;
}

export interface IViewportRangePosition {
  x: number;
  y: number;
}

export interface IBufferElementProvider {
  provideBufferElements: () => import("ziran").Element;
}

export declare function create(arg0?: TerminalOptions): Terminal;

export declare const strings: ILocalizableStrings;
export declare const unicode15: IUnicodeVersionProvider;
export declare const Terminal: {
  new (arg0?: TerminalOptions): Terminal;
  strings: ILocalizableStrings;
};
