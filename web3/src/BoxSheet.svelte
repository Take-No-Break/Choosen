<script lang="ts">
  import { onMount } from 'svelte';
  import { t } from './lib/i18n';
  // 保存フォルダ: the note after a picture was saved (with 変更) and the list of folders. The list puts
  // that picture in another folder, or opens one in the gallery or the ranking; folders are made, renamed and
  // deleted here too (a deleted folder's pictures go to the first one).
  import { boxes, boxName, boxOp, loadBoxes, openPutSheet, putInBox, takeOut, type Box } from './lib/boxes.svelte';
  import { svg } from './ui/icons';

  const sheet = $derived(boxes.sheet);
  let fresh = $state('');
  let editing = $state(-1);
  let name = $state('');
  let sure = $state(-1); // the folder whose 削除 was pressed once
  let msg = $state('');
  let busy = $state(false);
  $effect(() => {
    if (sheet) return;
    fresh = msg = '';
    editing = sure = -1;
  });
  onMount(loadBoxes); // the folder used last is known before the first picture is saved
  const close = () => (boxes.sheet = null);
  function choose(id: number) {
    if (!sheet) return;
    if (sheet.kind === 'put') putInBox(sheet.pic, id);
    else (sheet.pick(id), close());
  }
  async function add() {
    if (!fresh.trim() || busy) return;
    busy = true;
    const r = await boxOp({ op: 'add', name: fresh });
    busy = false;
    if (!r) return void (msg = t('保存できませんでした'));
    fresh = '';
    if (sheet?.kind === 'put') choose(r.id); // made for this picture: it goes there
  }
  async function rename(b: Box) {
    if (name.trim() && name.trim() !== b.name) {
      msg = (await boxOp({ op: 'rename', id: b.id, name })) ? '' : t('その名前は使えません');
      if (msg) return;
    }
    editing = -1;
  }
  async function remove(b: Box) {
    if (sure !== b.id) return void (sure = b.id);
    sure = -1;
    await boxOp({ op: 'delete', id: b.id });
    if (sheet?.kind === 'open' && sheet.now === b.id) sheet.pick(0);
  }
  function keys(e: KeyboardEvent) {
    if (!sheet) return;
    if (e.key === 'Escape') close();
    e.stopImmediatePropagation(); // typing a name never rates a picture or turns a page
  }
</script>

<svelte:window onkeydowncapture={keys} />

{#if boxes.note}
  {#key boxes.note.key}
    <div class="note" role="status">
      {@html svg('archive', 18)}<span>{boxes.note.text}</span>
      {#if boxes.note.pic}<button onclick={() => boxes.note?.pic && openPutSheet(boxes.note.pic)}>{t('変更§box')}</button>{/if}
    </div>
  {/key}
{/if}

{#if sheet}
  <!-- svelte-ignore a11y_click_events_have_key_events, a11y_no_static_element_interactions -->
  <div class="modal" onclick={close}>
    <!-- svelte-ignore a11y_click_events_have_key_events, a11y_no_static_element_interactions -->
    <div class="dialog" onclick={(e) => e.stopPropagation()}>
      <div class="head">
        <b>{sheet.kind === 'put' ? t('どのフォルダに保存しますか') : t('保存フォルダ')}</b>
        <span class="sub">{t('アプリの中だけのフォルダです。写真のファイルは動かしません。')}</span>
      </div>
      <div class="list">
        {#if sheet.kind === 'open' && sheet.now >= 0}
          <button class="frow back" onclick={() => choose(-1)}>{@html svg('undo', 17)}<span class="name">{sheet.back}</span></button>
        {/if}
        {#each boxes.list as b (b.id)}
          <div class="line">
            {#if editing === b.id}
              <form class="new edit" onsubmit={(e) => (e.preventDefault(), rename(b))}>
                <!-- svelte-ignore a11y_autofocus -->
                <input bind:value={name} maxlength="40" autofocus />
                <button class="mini" title={t('保存')}>{@html svg('check', 17)}</button>
              </form>
            {:else}
              <button class="frow" class:on={sheet.kind === 'put' ? b.id === (sheet.pic.box ?? boxes.last) : b.id === sheet.now} onclick={() => choose(b.id)}>
                {@html svg('folder', 18)}<span class="name">{boxName(b.id)}</span><span class="n num">{b.n}</span>
              </button>
              <button class="mini" title={t('名前を変える')} onclick={() => ((editing = b.id), (sure = -1), (name = boxName(b.id)))}>{@html svg('pencil', 16)}</button>
              {#if b.id}
                <button class="mini" class:sure={sure === b.id} title={t('フォルダを削除（写真は「{0}」に移ります）', boxName(0))} onclick={() => remove(b)}>
                  {#if sure === b.id}{t('削除する')}{:else}{@html svg('trash', 16)}{/if}
                </button>
              {/if}
            {/if}
          </div>
        {/each}
      </div>
      <form class="new" onsubmit={(e) => (e.preventDefault(), add())}>
        <input bind:value={fresh} maxlength="40" placeholder={t('新しいフォルダの名前')} />
        <button class="btn primary" disabled={!fresh.trim() || busy}>{t('作る')}</button>
      </form>
      {#if msg}<p class="sub msg">{msg}</p>{/if}
      <div class="row">
        {#if sheet.kind === 'put'}<button class="btn" onclick={() => sheet?.kind === 'put' && takeOut(sheet.pic)}>{t('フォルダから出す')}</button>{/if}
        <span class="grow"></span>
        <button class="btn" onclick={close}>{t('閉じる')}</button>
      </div>
    </div>
  </div>
{/if}

<style>
  .note {
    position: fixed;
    left: 16px;
    right: 16px;
    bottom: calc(env(safe-area-inset-bottom, 0px) + 92px);
    width: fit-content;
    margin: 0 auto;
    z-index: 45;
    display: flex;
    align-items: center;
    gap: 10px;
    padding: 8px 8px 8px 16px;
    min-height: 44px;
    border-radius: 999px;
    background: rgba(20, 22, 28, 0.92);
    color: #fff;
    font-size: 13.5px;
    box-shadow: 0 10px 34px rgba(0, 0, 0, 0.45);
    animation: rise 180ms var(--ease-out);
  }
  @keyframes rise {
    from {
      opacity: 0;
      transform: translateY(10px);
    }
  }
  .note span {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
    padding-right: 6px;
  }
  .note button {
    flex: none;
    min-height: 34px;
    padding: 0 16px;
    border: none;
    border-radius: 999px;
    background: var(--accent);
    color: var(--on-accent);
    font: inherit;
    font-weight: 700;
    cursor: pointer;
  }
  .modal {
    position: fixed;
    inset: 0;
    z-index: 50;
    display: grid;
    place-items: center;
    padding: 16px;
    background: rgba(0, 0, 0, 0.6);
    backdrop-filter: blur(6px);
  }
  .dialog {
    width: min(440px, 100%);
    max-height: min(640px, 88vh);
    display: flex;
    flex-direction: column;
    gap: 12px;
    padding: 18px;
    border-radius: 20px;
    background: var(--surface);
    color: var(--text);
    border: 1px solid var(--line);
    overflow: hidden;
  }
  .head {
    display: flex;
    flex-direction: column;
    gap: 4px;
  }
  .head b {
    font-size: 16px;
  }
  .sub {
    margin: 0;
    color: var(--muted);
    font-size: 12.5px;
  }
  .list {
    overflow-y: auto;
    display: flex;
    flex-direction: column;
    gap: 4px;
  }
  .line {
    display: flex;
    align-items: center;
    gap: 4px;
  }
  .frow {
    flex: 1;
    min-width: 0;
    display: flex;
    align-items: center;
    gap: 10px;
    min-height: 46px;
    padding: 0 14px;
    border: 1px solid transparent;
    border-radius: 12px;
    background: var(--surface-2);
    color: var(--text);
    font: inherit;
    font-size: 14px;
    text-align: left;
    cursor: pointer;
  }
  .frow.back {
    flex: none;
    background: transparent;
    color: var(--accent-ink);
  }
  .frow.on {
    border-color: var(--accent);
  }
  .name {
    flex: 1;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  .n {
    color: var(--muted);
  }
  .mini {
    flex: none;
    display: grid;
    place-items: center;
    min-width: 40px;
    height: 40px;
    border: none;
    border-radius: 12px;
    background: transparent;
    color: var(--muted);
    font-size: 12px;
    cursor: pointer;
  }
  .mini:hover {
    background: var(--surface-2);
  }
  .mini.sure {
    padding: 0 10px;
    background: #e0566a;
    color: #fff;
    font-weight: 700;
  }
  input {
    flex: 1;
    min-width: 0;
    height: 44px;
    padding: 0 14px;
    border: 1px solid var(--line);
    border-radius: 12px;
    background: transparent;
    color: var(--text);
    font: inherit;
    font-size: 16px; /* smaller makes a phone zoom in */
  }
  .new,
  .row {
    display: flex;
    align-items: center;
    gap: 8px;
  }
  .grow,
  .new.edit {
    flex: 1;
  }
  .btn {
    min-height: 40px;
    padding: 0 16px;
    border: 1px solid var(--line);
    border-radius: 999px;
    background: transparent;
    color: var(--text);
    font: inherit;
    font-size: 13.5px;
    cursor: pointer;
  }
  .btn.primary {
    border-color: transparent;
    background: var(--accent);
    color: var(--on-accent);
    font-weight: 700;
  }
  .btn:disabled {
    opacity: 0.4;
  }
</style>
