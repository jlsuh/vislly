import { type JSX, type RefObject, use, useCallback, useEffect } from 'react';
import {
  type BaseBarcodeWasm,
  fetchBarcodeWasm,
  isMatrix2DBarcodeWasm,
} from '../lib/barcode-wasm.ts';
import {
  DEFAULT_FONT,
  type RasterizedFont,
  rasterizeSystemFont,
} from '../lib/font-rasterizer.ts';
import type {
  ErrorCorrectionLevel,
  SymbologyConfig,
} from '../model/barcode-symbologies.ts';
import styles from './barcode-canvas.module.css';

interface BarcodeCanvasProps {
  canvasRef: RefObject<HTMLCanvasElement | null>;
  currentSymbology: SymbologyConfig;
  dpr: number;
  inputText: string;
  selectedErrorCorrectionLevel: ErrorCorrectionLevel;
  onProcessComplete: (remainingBits: number, evaluatedText: string) => void;
}

const TEXT_ENCODER = new TextEncoder();

let cachedSystemFont: RasterizedFont | null = null;

function getSystemFont() {
  if (cachedSystemFont === null) {
    cachedSystemFont = rasterizeSystemFont(DEFAULT_FONT);
  }
  return cachedSystemFont;
}

function evaluateBarcodeText(
  originalText: string,
  barcodeWasm: BaseBarcodeWasm,
  maxInputLength: number,
): { currentBits: number; validText: string } {
  const inputPtr = barcodeWasm.get_data_buffer();
  const wasmMem = new Uint8Array(barcodeWasm.memory.buffer);
  const testTextInWasm = (text: string): number => {
    const encodedText = TEXT_ENCODER.encode(text);
    wasmMem.set(encodedText, inputPtr);
    wasmMem[inputPtr + encodedText.length] = 0;
    barcodeWasm.render();
    if (isMatrix2DBarcodeWasm(barcodeWasm)) {
      return barcodeWasm.get_remaining_bits();
    }
    return (maxInputLength - text.length) * 8;
  };
  const currentBits = testTextInWasm(originalText);
  return { currentBits, validText: originalText };
}

function formatBarcodeText(
  text: string,
  pattern: string,
  maxLength: number,
  paddingChar?: string,
): string {
  let formattedText = text;
  const isValidPattern = new RegExp(`^${pattern}$`).test(formattedText);
  if (!isValidPattern) {
    formattedText = '';
  }
  if (formattedText.length > maxLength) {
    formattedText = formattedText.slice(0, maxLength);
  }
  if (paddingChar) {
    formattedText = formattedText.padEnd(maxLength, paddingChar);
  }
  return formattedText;
}

function BarcodeCanvas({
  canvasRef,
  currentSymbology,
  dpr,
  inputText,
  selectedErrorCorrectionLevel,
  onProcessComplete,
}: Readonly<BarcodeCanvasProps>): JSX.Element {
  const { allowedPattern, maxInputLength, rightPaddingChar, type, wasmFile } =
    currentSymbology;

  const barcodeWasm = use(fetchBarcodeWasm(wasmFile, type));

  const renderBarcode = useCallback(() => {
    const canvas = canvasRef.current;
    if (!canvas) return;
    const ctx = canvas.getContext('2d');
    if (!ctx) return;
    const textToRender = formatBarcodeText(
      inputText,
      allowedPattern,
      maxInputLength,
      rightPaddingChar,
    );
    const fontToUse = getSystemFont();
    const wasmMem = new Uint8Array(barcodeWasm.memory.buffer);
    const widthsPtr = barcodeWasm.get_custom_font_widths_buffer();
    wasmMem.set(fontToUse.widths, widthsPtr);
    const glyphsPtr = barcodeWasm.get_custom_font_glyphs_buffer();
    wasmMem.set(fontToUse.glyphs, glyphsPtr);
    barcodeWasm.set_dpr(dpr);
    if (isMatrix2DBarcodeWasm(barcodeWasm)) {
      barcodeWasm.set_error_correction_level(+selectedErrorCorrectionLevel);
    }
    const { currentBits, validText } = evaluateBarcodeText(
      textToRender,
      barcodeWasm,
      maxInputLength,
    );
    const width = barcodeWasm.get_width();
    const height = barcodeWasm.get_height();
    canvas.width = width;
    canvas.height = height;
    canvas.style.width = `${width / dpr}px`;
    const pixelPtr = barcodeWasm.get_pixel_buffer();
    const pixelData = new Uint8ClampedArray(
      barcodeWasm.memory.buffer,
      pixelPtr,
      width * height * 4,
    );
    ctx.putImageData(new ImageData(pixelData, width, height), 0, 0);
    onProcessComplete(currentBits, validText);
  }, [
    allowedPattern,
    barcodeWasm,
    canvasRef,
    dpr,
    inputText,
    maxInputLength,
    rightPaddingChar,
    selectedErrorCorrectionLevel,
    onProcessComplete,
  ]);

  useEffect(() => renderBarcode(), [renderBarcode]);

  return <canvas ref={canvasRef} className={styles.canvas} />;
}

export default BarcodeCanvas;
