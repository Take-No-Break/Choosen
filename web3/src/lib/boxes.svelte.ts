// 保存フォルダ: the owner's own folders inside the app ("猫"). A picture saved to one leaves the swipe
// order, the gallery and the rankings (its rating stays) and is found in its folder; its file is not
// moved. Saving takes the folder used last, and a note on the screen offers another (BoxSheet.svelte).
import { getJ, postJ } from './api';
import { t } from './i18n';
import { newCid } from './outbox';
import { outbox, refused } from './ratings';

export interface Box {
  id: number;
  name: string; // '' = the first one, not renamed
  n: number;
}
interface Pic {
  id: number;
  fp: string;
  box?: number; // where it is
}
type Sheet = { kind: 'put'; pic: Pic } | { kind: 'open'; now: number; back: string; pick: (id: number) => void };

export const boxes = $state({
  list: [] as Box[],
  last: 0,
  sheet: null as Sheet | null,
  note: null as { text: string; pic: Pic | null; key: number } | null,
});

export const boxName = (id: number) => boxes.list.find((b) => b.id === id)?.name || (id > 0 ? '' : t('アーカイブ'));

export async function loadBoxes() {
  const r = await getJ<{ last: number; boxes: Box[] }>('/api/boxes').catch(() => null);
  if (!r) return;
  boxes.list = r.boxes;
  boxes.last = r.last;
}

let noteTimer = 0;
let noteKey = 0;
function note(text: string, pic: Pic | null) {
  boxes.note = { text, pic, key: ++noteKey };
  clearTimeout(noteTimer);
  noteTimer = window.setTimeout(() => (boxes.note = null), 6000);
}

/** Saves a picture to the folder used last. Which one that is, the core decides when its turn comes
 * (a choice made before may still be on its way); the note then says where it went. */
export async function saveToBox(id: number, fp: string, cid: string, replace = '') {
  const done = outbox.push({ id, fp, a: 'A', cid, replace });
  note(t('「{0}」に保存しました', boxName(boxes.last)), { id, fp, box: boxes.last });
  const key = noteKey;
  const into = (await done)?.item?.box;
  if (into === undefined) return;
  if (!boxes.list.some((b) => b.id === into)) await loadBoxes();
  boxes.last = into;
  if (boxes.note?.key === key && boxes.note.pic?.box !== into)
    boxes.note = { key, text: t('「{0}」に保存しました', boxName(into)), pic: { id, fp, box: into } };
}

export function openPutSheet(pic: Pic) {
  boxes.sheet = { kind: 'put', pic };
  boxes.note = null;
  void loadBoxes();
}
/** The list, to look into one; back: what leaving the open one (now >= 0) leads to (pick(-1)). */
export function openBoxes(now: number, back: string, pick: (id: number) => void) {
  boxes.sheet = { kind: 'open', now, back, pick };
  void loadBoxes();
}

// the chosen folder was deleted meanwhile (another window, the phone, or before this page was opened
// again): the picture stays where it was, and the note offers the choice again
refused.tell = (r, why) => {
  if (why !== 'box') return;
  note(t('そのフォルダはもうありません。もう一度選んでください'), { id: r.id, fp: r.fp });
  void loadBoxes();
};

/** Into another folder: saved again, behind its first saving in the outbox. */
export function putInBox(pic: Pic, id: number) {
  boxes.sheet = null;
  boxes.last = id;
  const done = outbox.push({ id: pic.id, fp: pic.fp, a: 'A', cid: newCid(), replace: '', box: id });
  note(t('「{0}」に保存しました', boxName(id)), { ...pic, box: id });
  void done.then(loadBoxes);
}

/** Back to the gallery and the swipe order, with the rating it had. */
export function takeOut(pic: Pic) {
  boxes.sheet = null;
  void outbox.push({ id: pic.id, fp: pic.fp, a: 'R', cid: newCid(), replace: '' });
  note(t('フォルダから出しました'), null);
}

/** add, rename or delete; the list follows. Answers the folder's id, or null when refused. */
export async function boxOp(q: Record<string, string | number>): Promise<{ id: number } | null> {
  const r = await postJ<{ ok: boolean; id: number }>('/api/boxes', q).catch(() => null);
  await loadBoxes();
  return r?.ok ? { id: r.id } : null;
}
