// Public types adapted from @xterm/xterm and @xterm/headless 6.0.0 (MIT).
// See xterm/LICENSE. The host elements and events use Ziran's portable UI types.
import type { Element, KeyEvent, PointerEvent, WheelEvent } from "ziran";
import "./engine";
import { xterm_create, xterm_strings } from "./xterm/entry.c";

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

export interface ITerminalInitOnlyOptions {
  cols?: number;
  rows?: number;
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

export interface IWindowsPty {
  backend?: "conpty" | "winpty";
  buildNumber?: number;
}

export interface ILogger {
  trace(message: string, ...args: any[]): void;
  debug(message: string, ...args: any[]): void;
  info(message: string, ...args: any[]): void;
  warn(message: string, ...args: any[]): void;
  error(message: string, ...args: any[]): void;
}

export interface IDisposable {
  dispose(): void;
}

export interface IEvent<T, U = void> {
  (listener: (arg1: T) => any): IDisposable;
}

export interface IMarker extends IDisposableWithEvent {
  readonly id: number;
  readonly line: number;
}

export interface IDisposableWithEvent extends IDisposable {
  onDispose: IEvent<void>;
  readonly isDisposed: boolean;
}

export interface IDecoration extends IDisposableWithEvent {
  readonly marker: IMarker;
  readonly onRender: IEvent<Element>;
  element: Element | undefined;
  options: IDecorationOptions;
}

export interface IDecorationOverviewRulerOptions {
  color: string;
  position?: "left" | "center" | "right" | "full";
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

export interface ILocalizableStrings {
  promptLabel: string;
  tooMuchOutput: string;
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

export interface Terminal extends IDisposable {
  readonly element: Element | undefined;
  readonly textarea: Element | undefined;
  readonly rows: number;
  readonly cols: number;
  readonly buffer: IBufferNamespace;
  readonly markers: ReadonlyArray<IMarker>;
  readonly parser: IParser;
  readonly unicode: IUnicodeHandling;
  readonly modes: IModes;
  options: ITerminalOptions;

  onBell: IEvent<void>;
  onBinary: IEvent<string>;
  onCursorMove: IEvent<void>;
  onData: IEvent<string>;
  onKey: IEvent<{ key: string; domEvent: KeyEvent }>;
  onLineFeed: IEvent<void>;
  onRender: IEvent<{ start: number; end: number }>;
  onWriteParsed: IEvent<void>;
  onResize: IEvent<{ cols: number; rows: number }>;
  onScroll: IEvent<number>;
  onSelectionChange: IEvent<void>;
  onTitleChange: IEvent<string>;
  blur(): void;
  focus(): void;
  input(data: string, wasUserInput?: boolean): void;
  resize(columns: number, rows: number): void;
  open(parent?: Element): Element;
  attachCustomKeyEventHandler(
    customKeyEventHandler: (event: KeyEvent) => boolean
  ): void;
  attachCustomWheelEventHandler(
    customWheelEventHandler: (event: WheelEvent) => boolean
  ): void;
  registerLinkProvider(linkProvider: ILinkProvider): IDisposable;
  registerCharacterJoiner(handler: (text: string) => [number, number][]): number;
  deregisterCharacterJoiner(joinerId: number): void;
  registerMarker(cursorYOffset?: number): IMarker;
  registerDecoration(decorationOptions: IDecorationOptions): IDecoration | undefined;
  hasSelection(): boolean;
  getSelection(): string;
  getSelectionPosition(): IBufferRange | undefined;
  clearSelection(): void;
  select(column: number, row: number, length: number): void;
  selectAll(): void;
  selectLines(start: number, end: number): void;
  dispose(): void;
  scrollLines(amount: number): void;
  scrollPages(pageCount: number): void;
  scrollToTop(): void;
  scrollToBottom(): void;
  scrollToLine(line: number): void;
  clear(): void;
  write(data: string | Uint8Array | number[], callback?: () => void): void;
  writeln(data: string | Uint8Array | number[], callback?: () => void): void;
  paste(data: string): void;
  refresh(start: number, end: number): void;
  clearTextureAtlas(): void;
  reset(): void;
  loadAddon(addon: ITerminalAddon): void;
}

export interface ITerminalAddon extends IDisposable {
  activate(terminal: Terminal): void;
}

export interface IViewportRange {
  start: IViewportRangePosition;
  end: IViewportRangePosition;
}

export interface IViewportRangePosition {
  x: number;
  y: number;
}

export interface ILinkHandler {
  activate(event: PointerEvent, text: string, range: IBufferRange): void;
  hover?(event: PointerEvent, text: string, range: IBufferRange): void;
  leave?(event: PointerEvent, text: string, range: IBufferRange): void;
  allowNonHttpProtocols?: boolean;
}

export interface ILinkProvider {
  provideLinks(
    bufferLineNumber: number,
    callback: (links: ILink[] | undefined) => void
  ): void;
}

export interface ILink {
  range: IBufferRange;
  text: string;
  decorations?: ILinkDecorations;
  activate(event: PointerEvent, text: string): void;
  hover?(event: PointerEvent, text: string): void;
  leave?(event: PointerEvent, text: string): void;
  dispose?(): void;
}

export interface ILinkDecorations {
  pointerCursor: boolean;
  underline: boolean;
}

export interface IBufferRange {
  start: IBufferCellPosition;
  end: IBufferCellPosition;
}

export interface IBufferCellPosition {
  x: number;
  y: number;
}

export interface IBuffer {
  readonly type: "normal" | "alternate";
  readonly cursorY: number;
  readonly cursorX: number;
  readonly viewportY: number;
  readonly baseY: number;
  readonly length: number;
  getLine(y: number): IBufferLine | undefined;
  getNullCell(): IBufferCell;
}

export interface IBufferElementProvider {
  provideBufferElements(): Element;
}

export interface IBufferNamespace {
  readonly active: IBuffer;
  readonly normal: IBuffer;
  readonly alternate: IBuffer;
  onBufferChange: IEvent<IBuffer>;
}

export interface IBufferLine {
  readonly isWrapped: boolean;
  readonly length: number;
  getCell(x: number, cell?: IBufferCell): IBufferCell | undefined;
  translateToString(
    trimRight?: boolean,
    startColumn?: number,
    endColumn?: number
  ): string;
}

export interface IBufferCell {
  getWidth(): number;
  getChars(): string;
  getCode(): number;
  getFgColorMode(): number;
  getBgColorMode(): number;
  getFgColor(): number;
  getBgColor(): number;
  isBold(): number;
  isItalic(): number;
  isDim(): number;
  isUnderline(): number;
  isBlink(): number;
  isInverse(): number;
  isInvisible(): number;
  isStrikethrough(): number;
  isOverline(): number;
  isFgRGB(): boolean;
  isBgRGB(): boolean;
  isFgPalette(): boolean;
  isBgPalette(): boolean;
  isFgDefault(): boolean;
  isBgDefault(): boolean;
  isAttributeDefault(): boolean;
}

export interface IFunctionIdentifier {
  prefix?: string;
  intermediates?: string;
  final: string;
}

export interface IParser {
  registerCsiHandler(
    id: IFunctionIdentifier,
    callback: (params: (number | number[])[]) => boolean | Promise<boolean>
  ): IDisposable;
  registerDcsHandler(
    id: IFunctionIdentifier,
    callback: (data: string, param: (number | number[])[]) => boolean | Promise<boolean>
  ): IDisposable;
  registerEscHandler(
    id: IFunctionIdentifier,
    handler: () => boolean | Promise<boolean>
  ): IDisposable;
  registerOscHandler(
    ident: number,
    callback: (data: string) => boolean | Promise<boolean>
  ): IDisposable;
}

export interface IUnicodeVersionProvider {
  readonly version: string;
  wcwidth(codepoint: number): 0 | 1 | 2;
  charProperties(codepoint: number, preceding: number): number;
}

export interface IUnicodeHandling {
  register(provider: IUnicodeVersionProvider): void;
  readonly versions: ReadonlyArray<string>;
  activeVersion: string;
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

export interface TerminalOptions extends ITerminalOptions {
  cols?: number;
  rows?: number;
}

export const Terminal = function (...args: any[]) {
  return xterm_create(args[0]);
} as unknown as {
  new (options?: TerminalOptions): Terminal;
  strings: ILocalizableStrings;
};
export const strings = xterm_strings() as unknown as ILocalizableStrings;
Terminal.strings = strings;
export const create = xterm_create as (options?: TerminalOptions) => Terminal;
