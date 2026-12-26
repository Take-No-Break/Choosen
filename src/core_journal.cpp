// The rating journal (append-only log of every rating) and its backups.
#include "core_internal.h"
#include <charconv>

namespace core {

std::string localDay(int64_t ms) {
  int y, m, d;
  platLocalDate(ms, y, m, d);
  char b[16];
  snprintf(b, sizeof b, "%04d-%02d-%02d", y, m, d);
  return b;
}

// Journal line: tick \t unix_ms \t fingerprint \t action \t absolute path [\t key=value ...]
// Keys: cid=<client rating id> on ratings; target=<tick> on X (revoke that exact rating), with
// at=<ms> when the tick alone may not name it;
// of=<n> on every line of a request that wrote n lines (see dropTornTail);
// box=<id> and into=<its name then> on A (the 保存フォルダ; none = the first one).
// Lines written by v0.1 have no keys; their X revokes the item's latest event.
std::string journalField(const std::vector<std::string>& f, const char* key) {
  size_t kl = strlen(key);
  for (size_t i = 5; i < f.size(); ++i)
    if (f[i].size() > kl && f[i].compare(0, kl, key) == 0 && f[i][kl] == '=') return f[i].substr(kl + 1);
  return "";
}

void loadJournal() {
  std::string s;
  if (!readFileBytes(journalPath(), s)) return;
  // a correction's lines: its X lines, then its new ratings, with one tick and one time; the
  // replaced rating of each picture leads to the new one there (replacedBy)
  uint64_t xTick = UINT64_MAX;
  int64_t xMs = 0;
  std::vector<std::pair<uint64_t, uint64_t>> xTargets;  // (fp, target tick) of the latest X lines
  size_t a = 0;
  while (a < s.size()) {
    size_t b = s.find('\n', a);
    if (b == std::string::npos) b = s.size();
    std::string line = s.substr(a, b - a);
    a = b + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    auto f = split(line, '\t');
    if (f.size() < 4 || f[3].size() != 1) continue;
    uint64_t t = std::strtoull(f[0].c_str(), nullptr, 10);
    int64_t ms = std::strtoll(f[1].c_str(), nullptr, 10);
    uint64_t fp = parseHex64(f[2]);
    char act = f[3][0];
    if (!fp || f[2].size() != 16) continue;
    int idx;
    auto it = byFp.find(fp);
    if (it != byFp.end()) {
      idx = it->second;
    } else {
      Item ph;  // rated file not currently indexed (moved, renamed or deleted)
      ph.fp = fp;
      if (f.size() > 4) ph.rel = relFromAbs(f[4], ph.root);
      ph.size = -1;
      idx = (int)items.size();
      byFp[fp] = idx;
      items.push_back(std::move(ph));
    }
    Item& item = items[idx];
    if (t != xTick || ms != xMs) xTargets.clear();  // not the same request as the X lines before
    if (act == 'X') {
      // a cancel's tick is used up too: a rating after a restart must never share it
      tick = std::max(tick, t + 1);
      if (t != xTick || ms != xMs) xTick = t, xMs = ms;
      std::string target = journalField(f, "target");
      if (target.empty()) {
        if (!item.ev.empty()) item.ev.pop_back();
      } else {
        uint64_t tt = std::strtoull(target.c_str(), nullptr, 10);
        if (t > tt) xTargets.push_back({fp, tt});
        const int64_t at = std::strtoll(journalField(f, "at").c_str(), nullptr, 10);
        for (size_t k = item.ev.size(); k-- > 0;)
          if (item.ev[k].tick == tt && (!at || item.ev[k].ms == at)) {
            item.ev.erase(item.ev.begin() + (ptrdiff_t)k);
            break;
          }
      }
      continue;
    }
    // L like, S super, D pass, K hold, A archive (never show again), R restore from the archive
    if (act != 'L' && act != 'S' && act != 'D' && act != 'K' && act != 'A' && act != 'R') continue;
    for (const auto& [xfp, xt] : xTargets)
      if (xfp == fp) replacedBy[{fp, xt}] = t;  // this rating is the correction of that one
    std::string cid = journalField(f, "cid");
    if (!cid.empty()) {
      auto& refs = cidMap[cid];
      bool dup = false;  // the same rating written twice (a retry after a failed flush): keep one
      for (auto& r : refs) dup |= r.fp == fp;
      if (dup) continue;
      refs.push_back({fp, t});
    }
    const int box = act == 'A' ? atoi(journalField(f, "box").c_str()) : 0;
    if (act == 'A') boxSeen(box, journalField(f, "into"));
    item.ev.push_back({t, ms, act, box});
    tick = std::max(tick, t + 1);
  }
}

// A crash in the middle of a write can leave a torn last line. That rating was never
// acknowledged (the page still has it and will send it again), so the fragment is cut off
// instead of being replayed. The same goes for a request of several lines (a work's pages, a
// correction) of which only the first ones arrived: all of it or nothing.
void dropTornRequest() {
  std::string s;
  if (!readFileBytes(journalPath(), s) || s.empty() || s.back() != '\n') return;
  size_t start = s.size(), lines = 0;
  std::string tick;
  size_t of = 0;
  while (start > 0) {
    const size_t nl = start < 2 ? std::string::npos : s.rfind('\n', start - 2);
    const size_t at = nl == std::string::npos ? 0 : nl + 1;
    std::string line = s.substr(at, start - 1 - at);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const auto f = split(line, '\t');
    if (!lines) {
      tick = f[0];
      of = (size_t)atoi(journalField(f, "of").c_str());
      if (of < 2) return;
    } else if (f[0] != tick || atoi(journalField(f, "of").c_str()) != (int)of) {
      break;
    }
    ++lines;
    start = at;
  }
  if (lines >= of) return;
  if (PlatFile* h = platOpen(journalPath(), PlatOpen::ReadWrite)) {
    platTruncate(h, (int64_t)start);
    platFlush(h);
    platClose(h);
    logLine("journal: dropped the first " + std::to_string(lines) + " of " + std::to_string(of) + " lines of a request");
  }
}

void dropTornTail() {
  PlatFile* h = platOpen(journalPath(), PlatOpen::ReadWrite);
  if (!h) return;
  const int64_t size = platSize(h);
  int64_t end = size;
  char buf[4096];
  while (end > 0) {  // scan back to the last newline
    const size_t want = (size_t)std::min<int64_t>(sizeof buf, end);
    const int64_t off = end - (int64_t)want;
    if (platReadAt(h, off, buf, want) != want) break;
    int k = (int)want - 1;
    while (k >= 0 && buf[k] != '\n') k--;
    if (k >= 0) {
      end = off + k + 1;
      break;
    }
    end = off;
  }
  if (end < size) {
    platTruncate(h, end);
    platFlush(h);
    logLine("journal: dropped a torn last line (" + std::to_string(size - end) + " bytes)");
  }
  platClose(h);
  dropTornRequest();
}

// Appends and forces the bytes to disk before the rating is acknowledged. On any failure the
// file is cut back to where it was, so an unacknowledged rating never survives in the journal.
bool appendJournal(const std::string& lines) {
  PlatFile* h = platOpen(journalPath(), PlatOpen::Append);
  if (!h) return false;
  const int64_t start = platSize(h);
  bool ok = start >= 0 && platWriteAt(h, start, lines);
  if (ok && g_journalFlush) ok = platFlush(h);
  if (!ok && start >= 0) platTruncate(h, start);
  platClose(h);
  return ok;
}

int64_t fileSize(const std::wstring& p) { return platFileSize(p); }

std::vector<std::wstring> listBackups(const std::wstring& dir) {
  std::vector<std::wstring> all;
  std::vector<DirEntry> entries;
  platListDir(dir, entries);
  for (auto& e : entries)
    if (!e.dir && e.name.size() > 12 && e.name.compare(0, 8, L"ratings-") == 0 &&
        e.name.compare(e.name.size() - 4, 4, L".log") == 0)
      all.push_back(e.name);
  std::sort(all.begin(), all.end());  // names are ratings-YYYYMMDD.log
  return all;
}

int todayNumber() {
  int y, m, d;
  platLocalDate(nowMs(), y, m, d);
  return y * 10000 + m * 100 + d;
}

// Copy of the journal, one file per day, plus the settings. The journal only ever grows, so a
// journal smaller than the newest backup means something went wrong: then keep every backup and
// warn instead of rotating good copies out. Returns a warning for the page ("" = fine).
std::string backupTo(const std::wstring& dir, size_t keep) {
  int64_t cur = fileSize(journalPath());
  if (cur <= 0) return "";
  if (!platMakeDir(dir)) {
    logLine("backup: cannot create " + narrow(dir));
    return "バックアップ先に書き込めません（ドライブが外れていませんか）: " + narrow(dir);
  }
  auto all = listBackups(dir);
  if (!all.empty() && fileSize(dir + L"\\" + all.back()) > cur) {
    logLine("WARNING: ratings.log is smaller than the newest backup in " + narrow(dir) + "; backups kept");
    return "評価ファイル (ratings.log) が最新のバックアップより小さくなっています。バックアップは削除せずに残しています: " + narrow(dir);
  }
  wchar_t name[64];
  swprintf(name, 64, L"\\ratings-%08d.log", todayNumber());
  if (!platCopyFile(journalPath(), dir + name)) {
    logLine("backup: copy failed to " + narrow(dir));
    return "バックアップをコピーできませんでした: " + narrow(dir);
  }
  platCopyFile(g_dataDir + L"\\config.txt", dir + L"\\config.txt");
  all = listBackups(dir);
  for (size_t i = 0; i + keep < all.size(); ++i) platDeleteFile(dir + L"\\" + all[i]);
  return "";
}

// Holds the journal lock while copying, so a rating written at that moment cannot leave a
// half-copied last line. Never called with `mu` held (the rating path takes mu, then jmu).
void backupJournal() {
  std::string warn, extra;
  {
    std::lock_guard<std::mutex> lk(mu);
    extra = g_cfg.backupDir;
  }
  {
    std::lock_guard<std::mutex> lk(jmu);
    warn = backupTo(g_dataDir + L"\\backup", 14);
    if (!extra.empty()) {
      std::string w = backupTo(widen(extra), 60);
      if (!w.empty()) warn = warn.empty() ? w : warn + " / " + w;
    }
  }
  lastBackupDay = todayNumber();
  std::lock_guard<std::mutex> lk(mu);
  if (warn != backupWarning) {
    backupWarning = warn;
    version++;
  }
}

}  // namespace core

namespace {
constexpr size_t kRankingBackupLimit = 32u << 20;
constexpr char kRankingHeader[] = "CHOOSEN-RANKING-1\n";
// with 保存フォルダ: then the list's length and the list itself come before the journal, all of it
// under the checksum. Written only when there are folders, so older versions read the others.
constexpr char kRankingHeader2[] = "CHOOSEN-RANKING-2\n";

std::string rankingBackupBytes(const std::string& data, bool folders = false) {
  uint64_t checksum = 14695981039346656037ULL;
  for (unsigned char c : data) checksum = (checksum ^ c) * 1099511628211ULL;
  return std::string(folders ? kRankingHeader2 : kRankingHeader) + hex64(checksum) + "\n" + data;
}

std::string rankingBackupOf(const std::string& journal, const std::string& folders, bool always = false) {
  if (folders.empty() && !always) return rankingBackupBytes(journal);
  return rankingBackupBytes(std::to_string(folders.size()) + "\n" + folders + journal, true);
}

bool validRankingJournal(const std::string& journal) {
  if (journal.find('\0') != std::string::npos) return false;
  for (size_t pos = 0; pos < journal.size();) {
    const auto end = journal.find('\n', pos);
    if (end == std::string::npos || end - pos > 65536) return false;
    auto line = journal.substr(pos, end - pos);
    pos = end + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const auto f = split(line, '\t');
    if (f.size() < 4 || f[2].size() != 16 || f[3].size() != 1 ||
        f[3].find_first_not_of("LSDKARX") != std::string::npos) return false;
    uint64_t tick, ms, fp;
    auto number = [](const std::string& s, uint64_t& n, int base) {
      const auto result = std::from_chars(s.data(), s.data() + s.size(), n, base);
      return result.ec == std::errc{} && result.ptr == s.data() + s.size();
    };
    if (!number(f[0], tick, 10) || tick > (1ULL << 60) ||
        !number(f[1], ms, 10) || ms > 253402300799999ULL ||
        !number(f[2], fp, 16) || fp == 0) return false;
  }
  return true;
}
}

bool exportRankingBackup(std::string& out) {
  std::lock_guard<std::mutex> m(core::mu);
  std::lock_guard<std::mutex> lk(core::jmu);
  const auto path = core::journalPath();
  const auto size = core::fileSize(path);
  std::string journal;
  if (size >= 0 && (size > kRankingBackupLimit - 64 || !readFileBytes(path, journal))) return false;
  if (!validRankingJournal(journal)) return false;
  out = rankingBackupOf(journal, core::boxesText());
  if (out.size() > kRankingBackupLimit) return false;  // it could not be read back
  return true;
}

// Takes a backup apart. false: damaged, or not one.
static bool readRankingBackup(const std::string& input, std::string& journal, std::string& folders, bool& withFolders) {
  withFolders = input.rfind(kRankingHeader2, 0) == 0;
  if (input.size() > kRankingBackupLimit || (!withFolders && input.rfind(kRankingHeader, 0) != 0)) return false;
  const size_t offset = sizeof(kRankingHeader) - 1 + 17;
  if (input.size() < offset) return false;
  journal = input.substr(offset);
  if (rankingBackupBytes(journal, withFolders) != input) return false;
  if (withFolders) {
    const size_t nl = journal.find('\n');
    size_t size = 0;
    if (nl == std::string::npos) return false;
    const auto r = std::from_chars(journal.data(), journal.data() + nl, size);
    if (r.ec != std::errc{} || r.ptr != journal.data() + nl || size > journal.size() - nl - 1) return false;
    folders = journal.substr(nl + 1, size);
    journal.erase(0, nl + 1 + size);
  }
  return validRankingJournal(journal);
}

// The journal and the folder list are two files, so an import is first written whole to
// data\\import.choosen ("<size> <hash>" of the journal it replaces, then the backup) and then put in
// place, the journal first; a start that finds that file finishes the import. If the old journal has
// grown since, the import never happened and ratings were given after it: it is dropped.
static std::wstring importPath() { return g_dataDir + L"\\import.choosen"; }
static std::string hashOf(const char* p, size_t n) {
  uint64_t h = 14695981039346656037ULL;
  for (size_t i = 0; i < n; ++i) h = (h ^ (unsigned char)p[i]) * 1099511628211ULL;
  return hex64(h);
}

void finishRankingImport() {
  std::string staged, input, journal, folders, now;
  bool withFolders = false;
  if (!readFileBytes(importPath(), staged)) return;
  const size_t nl = staged.find('\n');
  const auto head = split(staged.substr(0, nl == std::string::npos ? 0 : nl), ' ');
  if (head.size() == 2 && readRankingBackup(staged.substr(nl + 1), journal, folders, withFolders)) {
    readFileBytes(core::journalPath(), now);
    const size_t old = (size_t)std::strtoull(head[0].c_str(), nullptr, 10);
    const bool before = now.size() >= old && hashOf(now.data(), old) == head[1];
    if (before && now.size() == old) {
      if (!writeFileAtomic(core::journalPath(), journal)) return;  // nothing changed yet; tried again next time
      if (withFolders && !core::boxesReplace(folders)) return;
      logLine("import: finished the one that was interrupted");
    } else if (!before && now.compare(0, journal.size(), journal) == 0) {  // only the folders are missing
      if (withFolders && !core::boxesReplace(folders)) return;
    }
  }
  platDeleteFile(importPath());
}

int importRankingBackup(const std::string& input) {
  using namespace core;
  std::string journal, folders;
  bool withFolders = false;
  if (!readRankingBackup(input, journal, folders, withFolders)) return 400;
  std::lock_guard<std::mutex> one(rateMu);
  std::lock_guard<std::mutex> lock(mu);
  std::lock_guard<std::mutex> jlock(jmu);
  std::string current;
  const auto path = journalPath();
  const bool rated = fileSize(path) >= 0;
  const std::string before = boxesText();
  if (rated && !readFileBytes(path, current)) return 500;
  if (rated || !before.empty()) {  // what is here now can always be brought back
    auto recovery = g_dataDir + L"\\backup";
    if (!platMakeDir(recovery)) return 500;
    // with the folder list even when it is empty, and only if it can be read back
    const std::string all = rankingBackupOf(current, before, true);
    std::string j2, f2;
    bool w2 = false;
    if (!readRankingBackup(all, j2, f2, w2)) return 500;
    auto saved = recovery + L"\\before-import-" + std::to_wstring(nowMs()) + L".choosen";
    if (fileSize(saved) >= 0 || !writeFileAtomic(saved, all)) return 500;
  }
  const std::string old = std::to_string(current.size()) + " " + hashOf(current.data(), current.size()) + "\n";
  if (!writeFileAtomic(importPath(), old + input)) return 500;
  if (!writeFileAtomic(path, journal)) return platDeleteFile(importPath()), 500;
  // from here on it has happened; a folder list that cannot be written now is finished at the next start
  if (!withFolders || boxesReplace(folders)) platDeleteFile(importPath());
  for (auto& it : items) it.ev.clear();
  cidMap.clear();
  replacedBy.clear();
  pendingCids.clear();
  tick = 0;
  sessionSwipes = 0;
  loadJournal();
  for (auto& it : items) {
    std::stable_sort(it.ev.begin(), it.ev.end(), [](const Event& a, const Event& b) { return a.tick < b.tick; });
    computeItem(it);
  }
  sessionTick0 = tick;
  baselineDirty = true;
  rebuildFolders();
  version++;
  return 200;
}

