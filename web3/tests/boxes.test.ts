import { describe, expect, it, vi } from 'vitest';

vi.stubGlobal('window', globalThis);
const api = vi.hoisted(() => ({ postJ: vi.fn(), getJ: vi.fn() }));
vi.mock('../src/lib/api', async (original) => ({ ...(await original<object>()), ...api }));
import { boxes, putInBox, saveToBox } from '../src/lib/boxes.svelte';
import { outbox } from '../src/lib/ratings';

const LIST = { last: 7, boxes: [{ id: 0, name: '', n: 0 }, { id: 7, name: 'cats', n: 1 }] };
const rates = () => api.postJ.mock.calls.filter(([p]) => p === '/api/rate').map(([, q]) => q);

describe('保存フォルダ', () => {
  it('a plain save names no folder; the note says where the core put it', async () => {
    api.getJ.mockResolvedValue(LIST);
    api.postJ.mockResolvedValue({ saved: true, item: { p: 0, box: 7 } });
    await saveToBox(1, 'aa', 'c1');
    expect(rates().at(-1)).not.toHaveProperty('box');
    expect(boxes.last).toBe(7);
    expect(boxes.note?.text).toContain('cats');
  });

  it('a chosen folder goes along with the request', async () => {
    putInBox({ id: 1, fp: 'aa' }, 7);
    await vi.waitFor(() => expect(rates().at(-1)).toMatchObject({ a: 'A', box: 7 }));
  });

  it('a refused move left by a closed page says so, and the next rating still goes out', async () => {
    api.postJ.mockResolvedValueOnce({ saved: false, error: 'box' }).mockResolvedValue({ saved: true });
    boxes.note = null;
    void outbox.push({ id: 2, fp: 'bb', a: 'A', cid: 'old', replace: '', box: 99 }); // not from putInBox
    await outbox.push({ id: 3, fp: 'cc', a: 'L', cid: 'next', replace: '' });
    expect(rates().at(-1)).toMatchObject({ cid: 'next' });
    // set by the outbox's answer, which the compiler cannot see after the "= null" above
    expect((boxes.note as { pic?: unknown } | null)?.pic).toMatchObject({ id: 2, fp: 'bb' });
  });
});
