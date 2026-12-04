import { describe, expect, it } from 'vitest';
import {
  buildByteToUtf16Table,
  buildHighlightedLines,
  mapByteRangeToUtf16,
  sliceUtf8ByteRange,
} from '../utils/utf8';

describe('UTF-8 byte offset -> UTF-16 code unit mapping', () => {
  it('maps ASCII, UTF-8 BOM, accented characters, CJK, and 4-byte surrogate pairs accurately', () => {
    const encoder = new TextEncoder();
    const prefix = '\uFEFF// café α 中文 🚀\n';
    const target = 'int match_value = 42;';
    const suffix = '\n// trailing 🧪 end';
    const full = prefix + target + suffix;

    const prefixBytes = encoder.encode(prefix).length;
    const targetBytes = encoder.encode(target).length;

    const sliced = sliceUtf8ByteRange(full, prefixBytes, targetBytes);
    expect(sliced).toBe(target);

    // Highlight exact substring across line 2
    const lines = buildHighlightedLines(
      full,
      [{ offset: prefixBytes, length: targetBytes, regionIndex: 0 }],
      0
    );
    expect(lines).toHaveLength(3);
    expect(lines[1].hasHighlight).toBe(true);
    expect(lines[1].hasActiveHighlight).toBe(true);
    const activeSeg = lines[1].segments.find((s) => s.highlighted);
    expect(activeSeg?.text).toBe(target);
  });

  it('clamps out-of-range offsets safely without throwing', () => {
    const text = 'int x = 1;';
    const table = buildByteToUtf16Table(text);
    const range = mapByteRangeToUtf16(table, 5, 500);
    expect(range).toEqual({ start: 5, end: text.length });
  });
});
