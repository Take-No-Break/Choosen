// The page's one outbox (lib/outbox.ts): the swipe screen and the gallery's full view rate through
// it, so their ratings leave in one order and share one stored queue.
import { postJ } from './api';
import { Outbox, type Rating, type Saved } from './outbox';

/** Told of every rating the core refused for good, also of one a closed page had left (boxes.svelte.ts). */
export const refused: { tell?: (r: Rating, why: string) => void } = {};

export const outbox = new Outbox(async (r: Rating) => {
  if (r.a === 'X') return postJ<Saved>('/api/revoke', { cid: r.replace, fp: r.fp }); // `replace` is taken back
  const saved = await postJ<Saved>('/api/rate', {
    id: r.id,
    fp: r.fp,
    a: r.a,
    cid: r.cid,
    ...(r.replace ? { replace: r.replace } : {}),
    ...(r.exact ? { exact: 1 } : {}),
    ...(r.box !== undefined ? { box: r.box } : {}),
  });
  if (saved.saved === false) refused.tell?.(r, saved.error ?? '');
  return saved;
});
