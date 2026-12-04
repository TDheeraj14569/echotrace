export interface Utf16Range {
  start: number;
  end: number;
}

/**
 * Builds a lookup table mapping UTF-8 byte offsets [0..utf8ByteLength] to
 * JavaScript UTF-16 code unit indices [0..text.length].
 * Correctly handles UTF-8 BOM (\uFEFF), multi-byte accents/CJK, and 4-byte surrogate pairs.
 */
export function buildByteToUtf16Table(text: string): Int32Array {
  let totalBytes = 0;
  for (let i = 0; i < text.length; ) {
    const code = text.charCodeAt(i);
    if (
      code >= 0xd800 &&
      code <= 0xdbff &&
      i + 1 < text.length &&
      text.charCodeAt(i + 1) >= 0xdc00 &&
      text.charCodeAt(i + 1) <= 0xdfff
    ) {
      totalBytes += 4;
      i += 2;
    } else if (code <= 0x7f) {
      totalBytes += 1;
      i += 1;
    } else if (code <= 0x7ff) {
      totalBytes += 2;
      i += 1;
    } else {
      totalBytes += 3;
      i += 1;
    }
  }

  const table = new Int32Array(totalBytes + 1);
  let bytePos = 0;
  for (let i = 0; i < text.length; ) {
    const code = text.charCodeAt(i);
    let charBytes = 3;
    let utf16Step = 1;

    if (
      code >= 0xd800 &&
      code <= 0xdbff &&
      i + 1 < text.length &&
      text.charCodeAt(i + 1) >= 0xdc00 &&
      text.charCodeAt(i + 1) <= 0xdfff
    ) {
      charBytes = 4;
      utf16Step = 2;
    } else if (code <= 0x7f) {
      charBytes = 1;
    } else if (code <= 0x7ff) {
      charBytes = 2;
    }

    for (let b = 0; b < charBytes; b += 1) {
      table[bytePos + b] = i;
    }
    bytePos += charBytes;
    i += utf16Step;
  }
  table[totalBytes] = text.length;
  return table;
}

export function mapByteRangeToUtf16(
  table: Int32Array,
  byteOffset: number,
  byteLength: number
): Utf16Range {
  const maxByte = Math.max(0, table.length - 1);
  const startByte = Math.max(0, Math.min(maxByte, Math.trunc(byteOffset)));
  const endByte = Math.max(startByte, Math.min(maxByte, Math.trunc(byteOffset + byteLength)));
  return {
    start: table[startByte] ?? 0,
    end: table[endByte] ?? 0,
  };
}

export function sliceUtf8ByteRange(text: string, byteOffset: number, byteLength: number): string {
  const table = buildByteToUtf16Table(text);
  const { start, end } = mapByteRangeToUtf16(table, byteOffset, byteLength);
  return text.slice(start, end);
}

export interface RenderedSegment {
  text: string;
  highlighted: boolean;
  active: boolean;
  regionIndex: number | null;
}

export interface RenderedLine {
  lineNumber: number;
  segments: RenderedSegment[];
  hasHighlight: boolean;
  hasActiveHighlight: boolean;
}

/**
 * Splits source text into 1-indexed lines and marks highlighted UTF-8 byte regions cleanly,
 * avoiding line drift on CR+LF, BOM, accents, or 4-byte emoji characters.
 */
export function buildHighlightedLines(
  text: string,
  spans: Array<{ offset: number; length: number; regionIndex: number }>,
  activeRegionIndex: number | null
): RenderedLine[] {
  const table = buildByteToUtf16Table(text);
  const ranges = spans
    .filter((s) => s.length > 0)
    .map((s) => ({
      ...mapByteRangeToUtf16(table, s.offset, s.length),
      regionIndex: s.regionIndex,
    }))
    .filter((r) => r.end > r.start)
    .sort((a, b) => a.start - b.start);

  const lines: RenderedLine[] = [];
  let lineStart = 0;
  let lineNumber = 1;

  const pushLine = (rawStart: number, rawEnd: number) => {
    const cleanEnd =
      rawEnd > rawStart && text.charCodeAt(rawEnd - 1) === 13 ? rawEnd - 1 : rawEnd;

    const segments: RenderedSegment[] = [];
    let cursor = rawStart;
    let hasHighlight = false;
    let hasActiveHighlight = false;

    for (const r of ranges) {
      if (r.end <= rawStart || r.start >= cleanEnd) continue;
      const segStart = Math.max(cursor, r.start);
      const segEnd = Math.min(cleanEnd, r.end);
      if (segEnd <= segStart) continue;

      if (segStart > cursor) {
        segments.push({
          text: text.slice(cursor, segStart),
          highlighted: false,
          active: false,
          regionIndex: null,
        });
      }
      const isActive = activeRegionIndex !== null && r.regionIndex === activeRegionIndex;
      hasHighlight = true;
      if (isActive) hasActiveHighlight = true;

      segments.push({
        text: text.slice(segStart, segEnd),
        highlighted: true,
        active: isActive,
        regionIndex: r.regionIndex,
      });
      cursor = segEnd;
    }

    if (cursor < cleanEnd) {
      segments.push({
        text: text.slice(cursor, cleanEnd),
        highlighted: false,
        active: false,
        regionIndex: null,
      });
    }

    if (segments.length === 0) {
      segments.push({ text: '', highlighted: false, active: false, regionIndex: null });
    }

    lines.push({
      lineNumber,
      segments,
      hasHighlight,
      hasActiveHighlight,
    });
  };

  for (let i = 0; i < text.length; i += 1) {
    if (text.charCodeAt(i) === 10) {
      pushLine(lineStart, i);
      lineStart = i + 1;
      lineNumber += 1;
    }
  }
  pushLine(lineStart, text.length);
  return lines;
}
