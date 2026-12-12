'use client';

import {
  type ChangeEvent,
  type JSX,
  Suspense,
  useDeferredValue,
  useRef,
  useState,
} from 'react';
import type { ReadonlyDeep } from 'type-fest';
import type { Option } from '@/shared/model';
import { ButtonWithOptions } from '@/shared/ui/ButtonWithOptions';
import { DownloadIcon } from '@/shared/ui/DownloadIcon';
import { DEFAULT_FONT } from '../lib/font-rasterizer.ts';
import {
  assertIsBarcodeSymbology,
  assertIsBarcodeType,
  assertIsErrorCorrectionLevel,
  BARCODE_SYMBOLOGIES,
  type BarcodeSymbology,
  DEFAULT_SYMBOLOGY_BY_TYPE,
  INITIAL_BARCODE_TYPE,
  INITIAL_ERROR_CORRECTION_LEVEL,
  INITIAL_SYMBOLOGY,
  SYMBOLOGY_OPTIONS_BY_TYPE,
} from '../model/barcode-symbologies';
import BarcodeCanvas from './BarcodeCanvas.tsx';
import BarcodeControls from './BarcodeControls.tsx';
import styles from './barcode-symbologies.module.css';
import { SKELETON_BY_BARCODE_SYMBOLOGY } from './skeleton-by-barcode-symbology.ts';

const DOWNLOAD_FORMAT_OPTIONS: ReadonlyDeep<Option[]> = [
  { label: 'PNG', value: 'png' },
  { label: 'JPEG', value: 'jpeg' },
  { label: 'WebP', value: 'webp' },
];

function BarcodeSymbologies(): JSX.Element {
  const [dpr, setDpr] = useState(
    Math.min(Math.ceil(window.devicePixelRatio || 1), 4),
  );
  const [barcodeInput, setBarcodeInput] = useState('');
  const [resetCount, setResetCount] = useState(0);
  const deferredBarcodeInput = useDeferredValue(barcodeInput);
  const deferredResetCount = useDeferredValue(resetCount);
  const [totalCapacity, setTotalCapacity] = useState(Number.POSITIVE_INFINITY);
  const [selectedBarcodeType, setSelectedBarcodeType] =
    useState(INITIAL_BARCODE_TYPE);
  const [selectedSymbology, setSelectedSymbology] = useState(INITIAL_SYMBOLOGY);
  const [selectedErrorCorrectionLevel, setSelectedErrorCorrectionLevel] =
    useState(INITIAL_ERROR_CORRECTION_LEVEL);
  const [selectedFormat, setSelectedFormat] = useState<Option>(
    DOWNLOAD_FORMAT_OPTIONS[0],
  );
  const [loadedSymbologies, setLoadedSymbologies] = useState<
    ReadonlySet<BarcodeSymbology>
  >(new Set());

  const canvasRef = useRef<HTMLCanvasElement>(null);

  const currentSymbology = BARCODE_SYMBOLOGIES[selectedSymbology];
  const { allowedPattern, value } = currentSymbology;
  const isSymbologyLoading =
    totalCapacity === Number.POSITIVE_INFINITY &&
    !loadedSymbologies.has(selectedSymbology);
  const { canvasClassName, Component: LoadingSkeleton } =
    SKELETON_BY_BARCODE_SYMBOLOGY[value];
  const symbologyOptions = SYMBOLOGY_OPTIONS_BY_TYPE[selectedBarcodeType];
  const canvasInputText =
    deferredResetCount === resetCount ? deferredBarcodeInput : '';

  const resetBarcodeData = () => {
    setBarcodeInput('');
    setResetCount((count) => count + 1);
    setTotalCapacity(Number.POSITIVE_INFINITY);
  };

  const handleProcessComplete = (newCapacity: number) => {
    setLoadedSymbologies((previous) =>
      previous.has(currentSymbology.value)
        ? previous
        : new Set(previous).add(currentSymbology.value),
    );
    setTotalCapacity(newCapacity);
  };

  const handleOnChangeBarcodeType = (e: ChangeEvent<HTMLSelectElement>) => {
    const newType = e.target.value;
    assertIsBarcodeType(newType);
    setSelectedBarcodeType(newType);
    setSelectedSymbology(DEFAULT_SYMBOLOGY_BY_TYPE[newType]);
    resetBarcodeData();
  };

  const handleOnChangeBarcodeSymbology = (
    e: ChangeEvent<HTMLSelectElement>,
  ) => {
    const newSymbology = e.target.value;
    assertIsBarcodeSymbology(newSymbology);
    setSelectedSymbology(newSymbology);
    resetBarcodeData();
  };

  const handleOnChangeDpr = (e: ChangeEvent<HTMLSelectElement>) => {
    setDpr(+e.target.value);
  };

  const handleOnChangeBarcodeInput = (e: ChangeEvent<HTMLInputElement>) => {
    const rawInput = e.target.value;
    const regex = new RegExp(`^${allowedPattern}$`);
    if (rawInput !== '' && !regex.test(rawInput)) {
      return;
    }
    setBarcodeInput(rawInput);
  };

  const handleOnChangeErrorCorrectionLevel = (
    e: ChangeEvent<HTMLSelectElement>,
  ) => {
    const newLevel = e.target.value;
    assertIsErrorCorrectionLevel(newLevel);
    setSelectedErrorCorrectionLevel(newLevel);
  };

  const handleDownload = () => {
    const canvas = canvasRef.current;
    if (!canvas) return;
    canvas.toBlob(
      (blob) => {
        if (!blob) return;
        const url = URL.createObjectURL(blob);
        const link = document.createElement('a');
        link.href = url;
        link.download = `${currentSymbology.value}.${selectedFormat.value}`;
        document.body.appendChild(link);
        link.click();
        link.remove();
        URL.revokeObjectURL(url);
      },
      `image/${selectedFormat.value}`,
      1.0,
    );
  };

  return (
    <div className={styles.container}>
      <div className={styles.controls}>
        <BarcodeControls
          barcodeInput={barcodeInput}
          currentSymbology={currentSymbology}
          dpr={dpr}
          selectedBarcodeType={selectedBarcodeType}
          selectedErrorCorrectionLevel={selectedErrorCorrectionLevel}
          symbologyOptions={symbologyOptions}
          totalCapacity={totalCapacity}
          handleOnChangeBarcodeInput={handleOnChangeBarcodeInput}
          handleOnChangeBarcodeSymbology={handleOnChangeBarcodeSymbology}
          handleOnChangeBarcodeType={handleOnChangeBarcodeType}
          handleOnChangeDpr={handleOnChangeDpr}
          handleOnChangeErrorCorrectionLevel={
            handleOnChangeErrorCorrectionLevel
          }
        />
      </div>
      <div className={styles.canvasAndDownloadWrapper}>
        <div className={styles.canvasWrapper}>
          <Suspense
            fallback={
              <LoadingSkeleton
                canvasClassName={canvasClassName}
                currentSymbology={currentSymbology}
                fontName={DEFAULT_FONT}
              />
            }
          >
            <BarcodeCanvas
              canvasRef={canvasRef}
              currentSymbology={currentSymbology}
              dpr={dpr}
              inputText={canvasInputText}
              selectedErrorCorrectionLevel={selectedErrorCorrectionLevel}
              onProcessComplete={handleProcessComplete}
            />
          </Suspense>
        </div>
        <div className={styles.downloadButtonWrapper}>
          <ButtonWithOptions
            disabled={isSymbologyLoading}
            icon={<DownloadIcon />}
            label="Download"
            options={DOWNLOAD_FORMAT_OPTIONS}
            selectedOption={selectedFormat}
            theme="light"
            handleOnChangeOption={setSelectedFormat}
            handleOnClickButton={handleDownload}
          />
        </div>
      </div>
      <p className={styles.description}>
        ⚡️ This barcode is generated on the fly by raw{' '}
        <span className={styles.codeBadge}>C code</span> running in your browser
        via WebAssembly.{' '}
        <a
          className={styles.link}
          href="https://github.com/jlsuh/vislly/tree/dev/native/barcode"
          rel="noopener noreferrer"
          target="_blank"
        >
          See the source code
        </a>
      </p>
    </div>
  );
}

export default BarcodeSymbologies;
