// The names of the folders that 「サブフォルダに分ける」 makes, as the core writes them (core_export.cpp,
// exportKindName): 見送り, 好評, 超好評. They follow the app's language unless another one is chosen.
import type { Lang } from './i18n';

export const SORT_FOLDERS: Record<Lang, readonly [string, string, string]> = {
  ja: ['見送り', '好評', '超好評'],
  en: ['Passed', 'Liked', 'Super liked'],
  pt: ['Dispensadas', 'Curtidas', 'Supercurtidas'],
};
