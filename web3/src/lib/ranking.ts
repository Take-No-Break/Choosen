export type RankMode = 'standard' | 'net' | 'volume' | 'stars' | 'likes';

// /api/folders aggregates the latest rating per work. "liked" includes stars.
interface RankedFolder {
  artist?: boolean;
  rank: number;
  rank0?: number;
  score: number;
  rated: number;
  liked: number;
  supers?: number;
}

function scoreFor(row: RankedFolder, mode: Exclude<RankMode, 'standard'>): number {
  const stars = row.supers ?? 0;
  switch (mode) {
    case 'net':
      // The API supplies the Wilson score to one decimal. Subtract in tenths so
      // equal scores from different numbers of passes still tie exactly.
      return (Math.round(row.score * 10) - 10 * (row.rated - row.liked)) / 10;
    case 'volume':
      // Match the first-like and first-star weights in src/core_internal.h.
      return 67 * (row.liked - stars) + 86 * stars;
    case 'stars':
      return stars;
    case 'likes':
      return row.liked;
  }
}

// Keep the native ranking intact for switching back and for breaking ties.
// Only the native mode has a session baseline for the movement indicators.
export function rankFolders<T extends RankedFolder>(rows: readonly T[], mode: RankMode): T[] {
  const ranked = rows.filter((row) => row.artist && row.rank > 0);
  if (mode === 'standard') return ranked.sort((a, b) => a.rank - b.rank);
  const result = ranked.map((row) => ({ ...row, score: scoreFor(row, mode), rank0: 0 }));
  result.sort((a, b) => b.score - a.score || a.rank - b.rank);
  result.forEach((row, i) => (row.rank = i + 1));
  return result;
}
