import { expect, it, vi } from 'vitest';
import { excludedFolders, rankingFolderKey, readRankingPrefs, saveRankingPrefs } from '../src/lib/rankingPrefs';

const a = 'D:\\Photos';
const b = 'E:\\More';

it('keeps equal names separate, even if the root order changes', () => {
  const hidden = new Set([rankingFolderKey(a, 'Artist'), rankingFolderKey(a, b + '/Artist')]);
  expect(hidden.size).toBe(2);
  expect(excludedFolders(hidden, a, [b])).toBe('Artist|' + b + '/Artist');
  expect(excludedFolders(hidden, b, [a])).toBe(a + '/Artist|Artist');
  expect(excludedFolders(hidden, 'D:\\Photos2')).toBe('');
  expect(excludedFolders(hidden, '')).toBe('');
});

it('uses the first root token, preserves secondary roots and ignores malformed delimiters', () => {
  const hidden = new Set([rankingFolderKey(a, ''), rankingFolderKey(a, b), rankingFolderKey(a, 'x|y')]);
  expect(excludedFolders(hidden, a, [b])).toBe('/*|' + b);
  expect(excludedFolders(hidden, a, [])).toBe('/*');
});

it('persists mode and folders and discards invalid entries', () => {
  let value = '';
  vi.stubGlobal('localStorage', { getItem: () => value, setItem: (_key: string, s: string) => (value = s) });
  try {
    saveRankingPrefs('volume', [a]);
    expect(readRankingPrefs()).toEqual({ mode: 'volume', hidden: [a] });
    value = JSON.stringify({ mode: 'invalid', hidden: [null, a, 1] });
    expect(readRankingPrefs()).toEqual({ mode: 'standard', hidden: [a] });
    value = '{';
    expect(readRankingPrefs()).toEqual({ mode: 'standard', hidden: [] });
  } finally {
    vi.unstubAllGlobals();
  }
});

it('shares the active mode and restores a hidden folder on the second toggle', async ({ onTestFinished }) => {
  vi.stubGlobal('localStorage', { getItem: () => null, setItem: () => {} });
  onTestFinished(() => { vi.unstubAllGlobals(); });
  const { visibility } = await import('../src/lib/visibility.svelte');
  visibility.setMode('net');
  visibility.toggle(a, 'Artist');
  expect(visibility.mode).toBe('net');
  expect(visibility.excluded(a)).toBe('Artist');
  visibility.toggle(a, 'Artist');
  expect(visibility.excluded(a)).toBe('');
});
