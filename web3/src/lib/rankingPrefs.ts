import type { RankMode } from './ranking';

const KEY = 'choosen3.ranking';
const modes: readonly RankMode[] = ['standard', 'net', 'volume', 'stars', 'likes'];

// The first root's keys are relative. Further roots already have a native path
// prefix (core_library.cpp). Keep the same identity if a root changes position.
export function rankingFolderKey(root: string, path: string): string {
  return /[:\\]/.test(path) ? path : path ? root + '/' + path : root;
}

// Native root paths use backslashes, child paths use forward slashes. Translate
// back to scope tokens only for the currently selected library roots.
export function excludedFolders(hidden: Set<string>, root: string, moreRoots: string[] = []): string {
  if (!root) return '';
  const result: string[] = [];
  const secondary = new Set(moreRoots);
  for (const key of hidden) {
    if (!key || key.includes('|')) continue;
    if (key === root) result.push('/*');
    else if (key.startsWith(root + '/')) result.push(key.slice(root.length + 1));
    else if (secondary.has(key.split('/', 1)[0])) result.push(key);
  }
  return result.join('|');
}

export function readRankingPrefs(): { mode: RankMode; hidden: string[] } {
  try {
    const prefs = JSON.parse(localStorage.getItem(KEY) ?? '{}');
    return {
      mode: modes.includes(prefs?.mode) ? prefs.mode : 'standard',
      hidden: Array.isArray(prefs?.hidden) ? prefs.hidden.filter((p: unknown) => typeof p === 'string') : [],
    };
  } catch {
    return { mode: 'standard', hidden: [] };
  }
}

export function saveRankingPrefs(mode: RankMode, hidden: string[]): void {
  try {
    localStorage.setItem(KEY, JSON.stringify({ mode, hidden }));
  } catch {
    /* Storage unavailable: keep the preferences in the current view. */
  }
}
