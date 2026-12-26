// フォルダを再読み込み: reads the photo folders again (pictures added or deleted since), then the
// swipe screen starts with the unrated pictures. Ratings are not touched. Shared by the buttons in
// 設定, in the folder sheet and on the empty swipe screen.
import { getJ, postJ, type ScanResult, type State } from './api';
import { server, t } from './i18n';

export const reload = $state({
  busy: false,
  text: '', // what the last one found
  done: 0, // +1 each time one has finished
  fresh: 0, // the unrated cards it left (the live state may still be an older one)
});

let waiting = 0; // the number of the scan that was asked for
let latest: State | null = null; // the newest state: a quick scan can be reported before its number is known

/** What to say when a scan has finished. */
export function reloadText(r: Omit<ScanResult, 'scan'>): string {
  if (r.error) return server(r.error);
  if (r.added) return t('新しい写真を {0} 枚見つけました（未評価のカード {1} 枚）', r.added, r.fresh);
  if (r.fresh) return t('新しく追加された写真はありません（未評価のカード {0} 枚）', r.fresh);
  return t('新しい写真はありません');
}

/** Every state from the server passes here. The wait ends with the result of the awaited scan, or of
 * the one that took over from it; results of later scans do not matter. */
export function reloadSeen(s: State) {
  const restarted = !!waiting && !!latest && latest.instance !== s.instance; // its scans count from 1 again
  latest = s;
  if (restarted) return failed();
  const r = waiting ? s.scans?.find((x) => x.scan >= waiting) : undefined;
  if (!r) return;
  waiting = 0;
  reload.busy = false;
  reload.text = reloadText(r);
  reload.fresh = r.fresh;
  reload.done++;
}

function failed() {
  waiting = 0;
  reload.busy = false;
  reload.text = t('フォルダを読み直せませんでした');
}

export async function reloadFolders() {
  if (reload.busy) return;
  reload.busy = true;
  reload.text = '';
  try {
    const r = await postJ<{ scan: number }>('/api/rescan');
    if (!r.scan) throw new Error('no photo folder');
    waiting = r.scan;
  } catch {
    return failed();
  }
  if (latest) reloadSeen(latest);
  // the live pushes normally end the wait; asking too means a lost one never leaves the button off
  while (waiting) {
    await getJ<State>('/api/state').then(reloadSeen, () => {});
    if (waiting) await new Promise((r) => setTimeout(r, 1000));
  }
}
