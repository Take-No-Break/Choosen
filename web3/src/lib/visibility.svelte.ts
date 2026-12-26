import type { RankMode } from './ranking';
import { excludedFolders, rankingFolderKey, readRankingPrefs, saveRankingPrefs } from './rankingPrefs';

const prefs = readRankingPrefs();

// Replace the set on each edit so every screen reacts to the same change.
export const visibility = $state({
  mode: prefs.mode,
  hidden: new Set(prefs.hidden),
  toggle(root: string, path: string) {
    const key = rankingFolderKey(root, path);
    const next = new Set(visibility.hidden);
    if (!next.delete(key)) next.add(key);
    visibility.hidden = next;
    saveRankingPrefs(visibility.mode, [...next]);
  },
  setMode(mode: RankMode) {
    visibility.mode = mode;
    saveRankingPrefs(mode, [...visibility.hidden]);
  },
  excluded(root: string, moreRoots?: string[]): string {
    return excludedFolders(visibility.hidden, root, moreRoots);
  },
});
