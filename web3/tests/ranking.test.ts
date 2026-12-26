import { describe, expect, it } from 'vitest';
import { rankFolders } from '../src/lib/ranking';

const small = { path: 'A', artist: true, rank: 1, rank0: 3, score: 72.1, rated: 7, liked: 7 };
const large = { path: 'B', artist: true, rank: 2, rank0: 1, score: 26.7, rated: 30, liked: 12 };
const starred = { ...small, path: 'C', rank: 3, supers: 2 };

describe('folder ranking modes', () => {
  it('uses native ranks and movement even if displayed scores round to the same value', () => {
    const rows = [starred, { ...small, artist: false }, large, { ...small, rank: 0 }, small];
    expect(rankFolders(rows, 'standard')).toEqual([small, large, starred]);
    expect(rankFolders(rows, 'likes').map((r) => r.path)).toEqual(['B', 'A', 'C']);
  });

  it('deducts one point per pass, ignoring unrated works and counting stars as positive', () => {
    const rows = [{ ...small, total: 300 }, { ...large, total: 30 }, { ...starred, total: 7 }];
    expect(rankFolders(rows, 'net').map((r) => r.score)).toEqual([72.1, 72.1, 8.7]);
    expect(rankFolders([{ ...large, score: 0, liked: 0 }], 'net')[0].score).toBe(-30);
  });

  it('ranks 12 likes out of 30 above 7 out of 7 by total points and counts each star once', () => {
    const rows = [small, large, starred];
    const before = rows.map((r) => ({ ...r }));
    const result = rankFolders(rows, 'volume');
    expect(result.map((r) => [r.path, r.rank, r.score, r.rank0])).toEqual([
      ['B', 1, 804, 0],
      ['C', 2, 507, 0],
      ['A', 3, 469, 0],
    ]);
    expect(rows).toEqual(before);
  });

  it('distinguishes stars from all positive ratings and uses native order for ties', () => {
    const rows = [large, starred, small];
    expect(rankFolders(rows, 'stars').map((r) => [r.path, r.score])).toEqual([['C', 2], ['A', 0], ['B', 0]]);
    expect(rankFolders(rows, 'likes').map((r) => [r.path, r.score])).toEqual([['B', 12], ['A', 7], ['C', 7]]);
  });
});
