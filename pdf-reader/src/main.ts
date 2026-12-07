// 纸间：在浏览器里阅读 PDF。文件只在本地解析，不会上传。

import { getDocument, GlobalWorkerOptions, type PDFDocumentProxy } from "pdfjs-dist";

GlobalWorkerOptions.workerSrc = new URL(
  "pdfjs-dist/build/pdf.worker.min.mjs",
  import.meta.url,
).href;

const ZOOMS = [0.5, 0.75, 1, 1.5, 2] as const;
type Zoom = (typeof ZOOMS)[number];

const HINT = "↑ ↓ 或 PageUp / PageDown 翻页。滚到页顶或页底后，继续滚动会翻页。";

const filenameEl = must<HTMLElement>("filename");
const prevButton = must<HTMLButtonElement>("prev");
const nextButton = must<HTMLButtonElement>("next");
const pageInput = must<HTMLInputElement>("page");
const totalEl = must<HTMLElement>("total");
const openButton = must<HTMLButtonElement>("open");
const sampleButton = must<HTMLButtonElement>("sample");
const emptyOpen = must<HTMLButtonElement>("empty-open");
const emptySample = must<HTMLButtonElement>("empty-sample");
const fileInput = must<HTMLInputElement>("file");
const statusEl = must<HTMLElement>("status");
const liveEl = must<HTMLElement>("live");
const stage = must<HTMLElement>("stage");
const empty = must<HTMLElement>("empty");
const sheet = must<HTMLElement>("sheet");
const canvas = must<HTMLCanvasElement>("canvas");
const drop = must<HTMLElement>("drop");
const busy = must<HTMLElement>("busy");
const zoomButtons = Array.from(document.querySelectorAll<HTMLButtonElement>(".zoom button"));

let pdf: PDFDocumentProxy | null = null;
let pageNumber = 1;
let zoom: Zoom = 1;
let renderTask: { cancel: () => void; promise: Promise<void> } | null = null;
let pumping: Promise<void> | null = null;
let renderDirty = false;
let scrollReset = false;
let wheelAccum = 0;
let wheelTimer = 0;
let flipLockUntil = 0;
let flipLockDirection = 0;

prevButton.addEventListener("click", () => changePage(pageNumber - 1));
nextButton.addEventListener("click", () => changePage(pageNumber + 1));
openButton.addEventListener("click", pickFile);
emptyOpen.addEventListener("click", pickFile);
sampleButton.addEventListener("click", () => void openSample());
emptySample.addEventListener("click", () => void openSample());
fileInput.addEventListener("change", () => {
  const file = fileInput.files?.[0];
  fileInput.value = "";
  if (file) void openFile(file);
});

pageInput.addEventListener("focus", () => pageInput.select());
pageInput.addEventListener("keydown", (event) => {
  if (event.key === "Enter") {
    event.preventDefault();
    commitPageInput();
    pageInput.blur();
  }
});
pageInput.addEventListener("change", commitPageInput);

for (const button of zoomButtons) {
  button.addEventListener("click", () => {
    const value = Number(button.dataset.zoom);
    if (!isZoom(value) || value === zoom) return;
    zoom = value;
    syncControls();
    void requestRender(false);
  });
}

window.addEventListener("keydown", (event) => {
  if (!pdf) return;
  const target = event.target;
  if (target instanceof HTMLInputElement || target instanceof HTMLTextAreaElement) return;
  if (event.metaKey || event.ctrlKey || event.altKey) return;
  if (event.key === "ArrowDown" || event.key === "PageDown") {
    event.preventDefault();
    changePage(pageNumber + 1);
  } else if (event.key === "ArrowUp" || event.key === "PageUp") {
    event.preventDefault();
    changePage(pageNumber - 1);
  } else if (event.key === "Home") {
    event.preventDefault();
    changePage(1);
  } else if (event.key === "End") {
    event.preventDefault();
    changePage(pdf.numPages);
  }
});

stage.addEventListener(
  "wheel",
  (event) => {
    if (!pdf || event.ctrlKey || event.metaKey) return;
    const delta = wheelPixels(event);
    if (delta === 0) return;
    const goingDown = delta > 0;
    const canScrollDown = stage.scrollTop + stage.clientHeight < stage.scrollHeight - 2;
    const canScrollUp = stage.scrollTop > 2;
    if ((goingDown && canScrollDown) || (!goingDown && canScrollUp)) {
      wheelAccum = 0;
      return;
    }
    event.preventDefault();
    const now = Date.now();
    const direction = Math.sign(delta);
    if (now < flipLockUntil && direction === flipLockDirection) return;
    if (wheelAccum !== 0 && Math.sign(wheelAccum) !== direction) wheelAccum = 0;
    wheelAccum += delta;
    window.clearTimeout(wheelTimer);
    wheelTimer = window.setTimeout(() => {
      wheelAccum = 0;
    }, 220);
    if (Math.abs(wheelAccum) < 80) return;
    wheelAccum = 0;
    flipLockUntil = now + 420;
    flipLockDirection = direction;
    changePage(pageNumber + (goingDown ? 1 : -1));
  },
  { passive: false },
);

let touchStartY = 0;
let touchStartX = 0;
let touchStartScroll = 0;
stage.addEventListener(
  "touchstart",
  (event) => {
    if (event.touches.length !== 1) return;
    touchStartY = event.touches[0].clientY;
    touchStartX = event.touches[0].clientX;
    touchStartScroll = stage.scrollTop;
  },
  { passive: true },
);
stage.addEventListener(
  "touchend",
  (event) => {
    if (!pdf || event.changedTouches.length !== 1) return;
    const touch = event.changedTouches[0];
    const dy = touchStartY - touch.clientY;
    const dx = touchStartX - touch.clientX;
    if (Math.abs(dy) < 56 || Math.abs(dy) < Math.abs(dx)) return;
    if (Math.abs(stage.scrollTop - touchStartScroll) > 10) return;
    const atTop = stage.scrollTop <= 2;
    const atBottom = stage.scrollTop + stage.clientHeight >= stage.scrollHeight - 2;
    if (dy > 0 && atBottom) changePage(pageNumber + 1);
    if (dy < 0 && atTop) changePage(pageNumber - 1);
  },
  { passive: true },
);

let dragDepth = 0;
window.addEventListener("dragenter", (event) => {
  if (!isFileDrag(event)) return;
  event.preventDefault();
  dragDepth += 1;
  drop.hidden = false;
});
window.addEventListener("dragover", (event) => {
  if (!isFileDrag(event)) return;
  event.preventDefault();
});
window.addEventListener("dragleave", (event) => {
  if (!isFileDrag(event)) return;
  dragDepth = Math.max(0, dragDepth - 1);
  if (dragDepth === 0) drop.hidden = true;
});
window.addEventListener("drop", (event) => {
  if (!isFileDrag(event)) return;
  event.preventDefault();
  dragDepth = 0;
  drop.hidden = true;
  const file = event.dataTransfer?.files?.[0];
  if (file) void openFile(file);
});

setStatus("打开一个 PDF，或先看四页示例。");
syncControls();

function pickFile(): void {
  fileInput.click();
}

async function openSample(): Promise<void> {
  setStatus("正在打开示例…");
  try {
    const response = await fetch("/sample.pdf");
    if (!response.ok) throw new Error("sample");
    const data = new Uint8Array(await response.arrayBuffer());
    await openBytes(data, "示例文档.pdf");
  } catch (error) {
    if (error instanceof OpenError) return;
    setStatus("示例文件没有加载成功。", true);
  }
}

async function openFile(file: File): Promise<void> {
  if (!isPdf(file)) {
    setStatus("请选择一个 PDF 文件。", true);
    return;
  }
  try {
    const data = new Uint8Array(await file.arrayBuffer());
    await openBytes(data, file.name);
  } catch (error) {
    if (error instanceof OpenError) return;
    setStatus("读取文件时出错，请再试一次。", true);
  }
}

async function openBytes(data: Uint8Array, label: string): Promise<void> {
  setBusy(true);
  setStatus("正在打开…");
  try {
    const next = await getDocument({ data }).promise;
    const previous = pdf;
    pdf = next;
    pageNumber = 1;
    filenameEl.textContent = label;
    document.title = `纸间 — ${label}`;
    empty.hidden = true;
    sheet.hidden = false;
    sheet.classList.remove("back");
    void previous?.destroy().catch(() => undefined);
    setStatus(HINT);
    syncControls();
    await requestRender(true);
  } catch (error) {
    setBusy(false);
    setStatus(messageFor(error), true);
    throw new OpenError();
  }
}

function changePage(next: number): void {
  if (!pdf) return;
  const clamped = Math.min(pdf.numPages, Math.max(1, next));
  if (clamped === pageNumber) return;
  sheet.classList.toggle("back", clamped < pageNumber);
  pageNumber = clamped;
  syncControls();
  void requestRender(true);
}

function commitPageInput(): void {
  if (!pdf) return;
  const parsed = Number.parseInt(pageInput.value, 10);
  if (!Number.isFinite(parsed)) {
    pageInput.value = String(pageNumber);
    return;
  }
  changePage(parsed);
  pageInput.value = String(pageNumber);
}

function requestRender(resetScroll: boolean): Promise<void> {
  if (!pdf) return Promise.resolve();
  if (resetScroll) scrollReset = true;
  renderDirty = true;
  try {
    renderTask?.cancel();
  } catch {
    // The previous draw already finished.
  }
  if (!pumping) {
    pumping = pump().finally(() => {
      pumping = null;
      if (renderDirty) void requestRender(false);
    });
  }
  return pumping;
}

async function pump(): Promise<void> {
  setBusy(true);
  try {
    for (;;) {
      if (!pdf) return;
      const snapshot = takeSnapshot();
      if (!snapshot) return;
      renderDirty = false;
      const painted = await paintSnapshot(snapshot);
      if (painted && !renderDirty) return;
    }
  } finally {
    setBusy(false);
  }
}

function takeSnapshot(): {
  doc: PDFDocumentProxy;
  page: number;
  zoom: Zoom;
  reset: boolean;
  scroll: { x: number; y: number } | null;
} | null {
  if (!pdf) return null;
  const reset = scrollReset;
  scrollReset = false;
  return {
    doc: pdf,
    page: pageNumber,
    zoom,
    reset,
    scroll: reset ? null : captureScroll(),
  };
}

async function paintSnapshot(snapshot: {
  doc: PDFDocumentProxy;
  page: number;
  zoom: Zoom;
  reset: boolean;
  scroll: { x: number; y: number } | null;
}): Promise<boolean> {
  try {
    const page = await snapshot.doc.getPage(snapshot.page);
    if (stale(snapshot)) return false;
    const viewport = page.getViewport({ scale: snapshot.zoom });
    const outputScale = bitmapScale(viewport.width, viewport.height);
    const bitmap = document.createElement("canvas");
    bitmap.width = Math.max(1, Math.floor(viewport.width * outputScale));
    bitmap.height = Math.max(1, Math.floor(viewport.height * outputScale));
    const context = bitmap.getContext("2d", { alpha: false });
    if (!context) throw new Error("canvas");
    context.fillStyle = "#ffffff";
    context.fillRect(0, 0, bitmap.width, bitmap.height);
    const task = page.render({
      canvasContext: context,
      viewport,
      transform: outputScale === 1 ? undefined : [outputScale, 0, 0, outputScale, 0, 0],
    });
    renderTask = task;
    await task.promise;
    if (stale(snapshot)) return false;
    canvas.width = bitmap.width;
    canvas.height = bitmap.height;
    canvas.style.width = `${viewport.width}px`;
    canvas.style.height = `${viewport.height}px`;
    canvas.setAttribute(
      "aria-label",
      `第 ${snapshot.page} 页，缩放 ${Math.round(snapshot.zoom * 100)}%`,
    );
    const visible = canvas.getContext("2d");
    if (!visible) throw new Error("canvas");
    visible.drawImage(bitmap, 0, 0);
    if (snapshot.reset) replaySettle();
    applyScroll(snapshot.scroll);
    if (statusEl.classList.contains("error")) setStatus(HINT);
    return true;
  } catch (error) {
    if (stale(snapshot) || isCancel(error)) return false;
    setStatus("这一页没有画出来，请再试一次。", true);
    return true;
  }
}

function stale(snapshot: { doc: PDFDocumentProxy; page: number; zoom: Zoom }): boolean {
  return renderDirty || pdf !== snapshot.doc || pageNumber !== snapshot.page || zoom !== snapshot.zoom;
}

function bitmapScale(cssWidth: number, cssHeight: number): number {
  let scale = Math.min(window.devicePixelRatio || 1, 2);
  const longSide = Math.max(cssWidth, cssHeight) * scale;
  if (longSide > 8192) scale *= 8192 / longSide;
  return scale;
}

function captureScroll(): { x: number; y: number } {
  const maxX = stage.scrollWidth - stage.clientWidth;
  const maxY = stage.scrollHeight - stage.clientHeight;
  return {
    x: maxX > 0 ? stage.scrollLeft / maxX : 0,
    y: maxY > 0 ? stage.scrollTop / maxY : 0,
  };
}

function applyScroll(saved: { x: number; y: number } | null): void {
  if (!saved) {
    stage.scrollTop = 0;
    stage.scrollLeft = 0;
    return;
  }
  const maxX = Math.max(0, stage.scrollWidth - stage.clientWidth);
  const maxY = Math.max(0, stage.scrollHeight - stage.clientHeight);
  stage.scrollLeft = saved.x * maxX;
  stage.scrollTop = saved.y * maxY;
}

function replaySettle(): void {
  sheet.style.animation = "none";
  void sheet.offsetWidth;
  sheet.style.animation = "";
}

function syncControls(): void {
  const ready = pdf !== null;
  const pages = pdf?.numPages ?? 0;
  prevButton.disabled = !ready || pageNumber <= 1;
  nextButton.disabled = !ready || pageNumber >= pages;
  pageInput.disabled = !ready;
  pageInput.value = ready ? String(pageNumber) : "";
  totalEl.textContent = String(pages);
  for (const button of zoomButtons) {
    const value = Number(button.dataset.zoom);
    button.disabled = !ready;
    button.setAttribute("aria-pressed", ready && value === zoom ? "true" : "false");
  }
  document.body.dataset.page = ready ? String(pageNumber) : "";
  document.body.dataset.pages = String(pages);
  document.body.dataset.zoom = String(zoom);
  liveEl.textContent = ready
    ? `第 ${pageNumber} 页，共 ${pages} 页，缩放 ${Math.round(zoom * 100)}%`
    : "";
}

function setStatus(text: string, isError = false): void {
  statusEl.textContent = text;
  statusEl.classList.toggle("error", isError);
}

function setBusy(on: boolean): void {
  busy.hidden = !on;
  stage.setAttribute("aria-busy", on ? "true" : "false");
}

function isPdf(file: File): boolean {
  return file.type === "application/pdf" || file.name.toLowerCase().endsWith(".pdf");
}

function isZoom(value: number): value is Zoom {
  return (ZOOMS as readonly number[]).includes(value);
}

function isFileDrag(event: DragEvent): boolean {
  return Array.from(event.dataTransfer?.types ?? []).includes("Files");
}

function wheelPixels(event: WheelEvent): number {
  if (event.deltaMode === WheelEvent.DOM_DELTA_LINE) return event.deltaY * 16;
  if (event.deltaMode === WheelEvent.DOM_DELTA_PAGE) return event.deltaY * stage.clientHeight;
  return event.deltaY;
}

function isCancel(error: unknown): boolean {
  return error instanceof Error && error.name === "RenderingCancelledException";
}

function messageFor(error: unknown): string {
  const name = error instanceof Error ? error.name : "";
  if (name === "PasswordException") return "这个 PDF 有打开密码，目前打不开加密文件。";
  if (name === "InvalidPDFException") return "无法读取这个文件。请确认它是有效的 PDF。";
  return "打开文件时出错，请换一个 PDF 再试。";
}

class OpenError extends Error {
  constructor() {
    super("open failed");
    this.name = "OpenError";
  }
}

function must<T extends HTMLElement>(id: string): T {
  const element = document.getElementById(id);
  if (!element) throw new Error(`缺少 #${id}`);
  return element as T;
}
