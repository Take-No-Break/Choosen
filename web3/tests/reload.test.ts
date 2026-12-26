import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';

const api = vi.hoisted(() => ({ postJ: vi.fn(), getJ: vi.fn() }));
vi.mock('../src/lib/api', async (original) => ({ ...(await original<object>()), ...api }));
import { reload, reloadFolders, reloadSeen, reloadText } from '../src/lib/reload.svelte';
import type { State } from '../src/lib/api';

const result = (scan: number, added = 0, fresh = 0, error = '') => ({ scan, added, fresh, error });
const state = (...scans: ReturnType<typeof result>[]) => ({ instance: 'a', scans }) as State;

describe('フォルダを再読み込み', () => {
  beforeEach(() => {
    api.postJ.mockReset();
    api.getJ.mockReset();
    vi.useFakeTimers();
  });
  afterEach(() => void vi.useRealTimers());

  it('waits for its own scan, not for an earlier one', async () => {
    const before = reload.done;
    api.postJ.mockResolvedValue({ scan: 4 });
    api.getJ.mockResolvedValue(state(result(3, 9)));
    const asked = reloadFolders();
    await vi.advanceTimersByTimeAsync(2500);
    expect([reload.busy, reload.done]).toEqual([true, before]);
    reloadSeen(state(result(3, 9), result(4, 2, 5)));
    await vi.advanceTimersByTimeAsync(1000);
    await asked;
    expect([reload.busy, reload.done, reload.fresh]).toEqual([false, before + 1, 5]);
    expect(reload.text).toBe(reloadText(result(4, 2, 5)));
    reloadSeen(state(result(5, 1, 6))); // a scan nobody asked for here
    expect(reload.done).toBe(before + 1);
  });

  it('keeps to its own result when later scans have finished or failed too', async () => {
    api.postJ.mockResolvedValue({ scan: 6 });
    api.getJ.mockResolvedValue(state(result(5, 7), result(6, 2, 2), result(7, 3, 5), result(8, 0, 5, 'x')));
    await reloadFolders();
    expect([reload.text, reload.fresh]).toEqual([reloadText(result(6, 2, 2)), 2]);
  });

  it('takes the result of the scan that took over', async () => {
    api.postJ.mockResolvedValue({ scan: 9 });
    api.getJ.mockResolvedValue(state(result(8), result(11, 4, 4)));
    await reloadFolders();
    expect(reload.text).toBe(reloadText(result(11, 4, 4)));
  });

  it('a failed look at the state does not hide a result', async () => {
    api.postJ.mockResolvedValue({ scan: 12 });
    api.getJ.mockImplementation(async () => {
      reloadSeen(state(result(12, 1, 1))); // the live push comes first
      throw new Error('HTTP 500');
    });
    await reloadFolders();
    expect([reload.busy, reload.text]).toEqual([false, reloadText(result(12, 1, 1))]);
  });

  it('a result pushed before the request was answered is not lost', async () => {
    api.postJ.mockImplementation(async () => {
      reloadSeen(state(result(13, 2, 2)));
      return { scan: 13 };
    });
    api.getJ.mockRejectedValue(new Error('HTTP 500'));
    await reloadFolders();
    expect([reload.busy, reload.text]).toEqual([false, reloadText(result(13, 2, 2))]);
  });

  it('keeps asking when the push is lost and a look fails', async () => {
    api.postJ.mockResolvedValue({ scan: 14 });
    api.getJ.mockRejectedValueOnce(new Error('HTTP 500')).mockResolvedValue(state(result(14, 1, 3)));
    const asked = reloadFolders();
    await vi.advanceTimersByTimeAsync(1000);
    await asked;
    expect([reload.busy, reload.text]).toEqual([false, reloadText(result(14, 1, 3))]);
  });

  it('gives up when Choosen was started again meanwhile', async () => {
    const before = reload.done;
    api.postJ.mockResolvedValue({ scan: 15 });
    api.getJ.mockResolvedValue({ ...state(result(1)), instance: 'b' });
    await reloadFolders();
    expect([reload.busy, reload.done]).toEqual([false, before]);
    reloadSeen(state()); // back to the first instance for the tests below
  });

  it('a refused request says so and can be tried again', async () => {
    const before = reload.done;
    api.postJ.mockRejectedValue(new Error('HTTP 500'));
    await reloadFolders();
    expect([reload.busy, reload.done]).toEqual([false, before]);
    expect(reload.text).not.toBe('');
  });

  it('tells new pictures from unrated ones', () => {
    const texts = [result(1, 2, 5), result(1, 0, 5), result(1)].map(reloadText);
    expect(new Set(texts).size).toBe(3);
  });
});
