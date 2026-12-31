// JSON answers for the page: state, folders, statistics, card lists and rating.
#include "core_internal.h"

namespace core {

namespace {
thread_local bool loosePages = false;  // see coreSetLoosePages

// 保存フォルダ: an archived picture lies in one of the owner's own folders inside the app; its file
// stays where it is. Which one is part of its archiving in the journal (box=<id> into=<name>), so it
// is as safe as a rating and goes along in a ranking backup. data\\boxes.tsv holds the folders
// themselves: "box <id> <name>", and "gone <id>" for deleted ones. Ids are random, so folders of two
// devices never mix. Box 0 is always there (its name is empty until renamed: the page calls it
// アーカイブ); archives from before boxes and those of deleted folders lie in it.
struct Boxes {
  std::vector<std::pair<int, std::string>> list{{0, ""}};
  std::unordered_set<int> gone;
};
Boxes boxes;
int lastBox = 0;  // the one saved to last
bool boxesLoaded = false;

std::wstring boxesPath() { return g_dataDir + L"\\boxes.tsv"; }

std::pair<int, std::string>* findBox(Boxes& all, int id) {
  for (auto& b : all.list)
    if (b.first == id) return &b;
  return nullptr;
}

void readBoxes(const std::string& text, Boxes& into) {
  for (auto& line : split(text, '\n')) {
    auto f = split(line, '\t');
    if (f.size() < 2) continue;
    const int id = atoi(f[1].c_str());
    if (f[0] == "gone") into.gone.insert(id);
    else if (f[0] == "box" && f.size() > 2 && id >= 0) {
      if (auto* b = findBox(into, id)) b->second = f[2];
      else into.list.push_back({id, f[2]});
    }
  }
}

void loadBoxes() {
  if (boxesLoaded) return;
  boxesLoaded = true;
  std::string text;
  if (readFileBytes(boxesPath(), text)) readBoxes(text, boxes);
}

std::string boxesText(const Boxes& all) {
  std::string out;
  for (const auto& [id, name] : all.list)
    if (id || !name.empty()) out += "box\t" + std::to_string(id) + "\t" + name + "\n";
  for (int id : all.gone) out += "gone\t" + std::to_string(id) + "\n";
  return out;
}

bool saveBoxes(const Boxes& all) {
  if (writeFileAtomic(boxesPath(), boxesText(all))) return true;
  logLine("ERROR: could not write boxes.tsv");
  return false;
}
}  // namespace

int boxIdOf(const Item& it) {
  loadBoxes();
  return findBox(boxes, it.box) ? it.box : 0;
}

void boxSeen(int id, const std::string& name) {
  loadBoxes();
  // a folder this device does not know (a restored backup): it comes back with the name it had
  if (id > 0 && !name.empty() && !boxes.gone.count(id) && !findBox(boxes, id)) boxes.list.push_back({id, name});
  lastBox = findBox(boxes, id) ? id : 0;
}

// The key that says of how many journal lines a request is made (one alone needs none).
static std::string ofKey(size_t n) { return n > 1 ? "\tof=" + std::to_string(n) : std::string(); }

static std::string targetKey(const CidRef& t) {
  return "\ttarget=" + std::to_string(t.tick) + (t.ms ? "\tat=" + std::to_string(t.ms) : "");
}

std::string boxesText() {
  loadBoxes();
  return boxesText(boxes);
}

bool boxesReplace(const std::string& text) {
  Boxes next;
  readBoxes(text, next);
  if (!saveBoxes(next)) return false;
  boxes = std::move(next);
  boxesLoaded = true;
  return true;
}

// The events of a rating from before ids, named "tick-<n>-<fp>-<ms>" (older pages: without the end;
// then it must be the only one with that tick on its picture):
// that one and its copies on the other pages of its work. Which pages those were is read from the
// journal's own lines (same moment and verdict, same folder and work then), so neither regrouping
// nor moving a file changes the answer. Empty: withdrawn already, or unknown.
std::vector<CidRef> legacyRating(const std::string& ref, const std::string& fpHex) {
  char* rest = nullptr;
  const uint64_t t = std::strtoull(ref.c_str() + 5, &rest, 10);
  const auto part = split(*rest == '-' ? std::string(rest + 1) : fpHex, '-');
  const std::string self = part[0], when = part.size() > 1 ? part[1] : std::string(), tick = std::to_string(t);
  std::string s;
  if (self.size() != 16 || !readFileBytes(journalPath(), s)) return {};
  struct Line {
    std::string ms, fp, act, work;
  };
  std::vector<Line> lines;
  for (size_t a = 0; a < s.size();) {
    size_t b = s.find('\n', a);
    if (b == std::string::npos) b = s.size();
    if (s.compare(a, tick.size() + 1, tick + "\t") == 0) {
      std::string line = s.substr(a, b - a);
      if (!line.empty() && line.back() == '\r') line.pop_back();
      const auto f = split(line, '\t');
      if (f.size() > 3 && (f[3] == "L" || f[3] == "S" || f[3] == "D" || f[3] == "A")) {
        const std::string path = f.size() > 4 ? f[4] : std::string();
        const size_t cutAt = path.find_last_of("\\/") + 1;  // 0 when there is none
        std::string key;
        int page = 0;
        const bool pages = workPage(path.substr(cutAt), key, page);
        lines.push_back({f[1], f[2], f[3], pages ? path.substr(0, cutAt) + "|" + key : "=" + f[2]});
      }
    }
    a = b + 1;
  }
  std::vector<CidRef> out;
  auto mine = [&](const Line& l) { return toLower(l.fp) == toLower(self) && (when.empty() || l.ms == when); };
  auto me = std::find_if(lines.begin(), lines.end(), mine);
  if (me == lines.end()) return out;
  if (std::any_of(me + 1, lines.end(), [&](const Line& l) { return mine(l) && l.ms != me->ms; })) return out;
  const int64_t ms = std::strtoll(me->ms.c_str(), nullptr, 10);
  for (const Line& l : lines) {
    if (l.ms != me->ms || l.act != me->act || l.work != me->work) continue;
    auto f = byFp.find(parseHex64(l.fp));
    if (f == byFp.end()) continue;
    for (const Event& e : items[f->second].ev)
      if (e.tick == t && e.ms == ms && e.a == l.act[0]) {
        out.push_back({items[f->second].fp, t, ms});
        break;
      }
  }
  return out;
}

// JSON for one card. `i` is the image shown; its rating state comes from `stateOf` (the work's
// lead page); `pagesOf` >= 0 adds the work's page list for flipping through it.
std::string itemJson(int i, const char* kind, int stateOf, const std::vector<int>* pages) {
  const Item& shown = items[i];
  const Item& it = items[stateOf >= 0 ? stateOf : i];
  std::string name = baseName(shown.rel);
  std::string dir = folderKeyOf(shown);
  std::string o;
  o.reserve(256);
  o += "{\"id\":" + std::to_string(i);
  o += ",\"fp\":\"" + hex64(shown.fp) + "\"";
  o += ",\"name\":" + jsonStr(name);
  o += ",\"dir\":" + jsonStr(dir);
  o += ",\"ext\":" + jsonStr(extOf(shown.rel));
  if (pages && pages->size() > 1 && (g_cfg.groupWorks || loosePages)) {
    // grouping off: each page is its own card and is rated on its own, so each brings its own state,
    // and "at" says which of them this card is
    const bool own = !g_cfg.groupWorks;
    int at = 0;
    o += ",\"pages\":[";
    for (size_t k = 0; k < pages->size(); ++k) {
      const int pi = (*pages)[k];
      const Item& pg = items[pi];
      if (k) o += ',';
      o += "{\"id\":" + std::to_string(pi) + ",\"fp\":\"" + hex64(pg.fp) + "\",\"ext\":" + jsonStr(extOf(pg.rel)) +
           ",\"name\":" + jsonStr(baseName(pg.rel));
      if (own)
        o += std::string(",\"rated\":") + (pg.rated ? "true" : "false") + ",\"p\":" + fmtNum(pg.p, 0) +
             ",\"n\":" + std::to_string(pg.nRatings) + ",\"last\":\"" + (pg.last ? std::string(1, pg.last) : std::string()) + "\"";
      o += "}";
      if (pi == i) at = (int)k;
    }
    o += "]";
    if (own) o += ",\"perPage\":true,\"at\":" + std::to_string(at);
  }
  if (it.archived) o += ",\"archived\":true,\"box\":" + std::to_string(boxIdOf(shown));
  o += std::string(",\"rated\":") + (it.rated ? "true" : "false");
  o += ",\"p\":" + fmtNum(it.p, 0);
  o += ",\"n\":" + std::to_string(it.nRatings);
  if (it.nLike) o += ",\"nL\":" + std::to_string(it.nLike);
  if (it.nSuper) o += ",\"nS\":" + std::to_string(it.nSuper);
  o += ",\"last\":\"" + (it.last ? std::string(1, it.last) : std::string()) + "\"";
  o += ",\"dueIn\":" + std::to_string(it.touched ? (int64_t)it.due - (int64_t)tick : 0);
  o += ",\"ms\":" + std::to_string(it.lastMs);
  if (it.hold) o += ",\"hold\":true";
  if (kind && *kind) o += std::string(",\"kind\":\"") + kind + "\"";
  o += "}";
  return o;
}

// The gallery lists works whatever the grouping setting, for a page that can turn through them (V3).
// Grouping off, each page keeps its own rating, so a work shows its best page, whose rating
// counts for it.
static const std::vector<Work>& listed() { return loosePages ? groups : works; }
static int coverOf(const Work& w) { return g_cfg.groupWorks ? w.pages[0] : leadOf(w); }

// The card of any of a work's pages: the whole work (cover, the lead page's state, the pages).
static std::string cardJson(int anyPage) {
  const int w = items[anyPage].work;
  if (w < 0) return itemJson(anyPage, "");
  return itemJson(works[w].pages[0], "", leadOf(works[w]), works[w].shown());
}

// Ids are positions in `items`, which can differ between runs; the fingerprint is the real identity.
int resolveItem(int id, const std::string& fpHex) {
  uint64_t fp = fpHex.size() == 16 ? parseHex64(fpHex) : 0;
  if (id >= 0 && id < (int)items.size() && (!fp || items[id].fp == fp)) return id;
  if (fp) {
    auto f = byFp.find(fp);
    if (f != byFp.end()) return f->second;
  }
  return -1;
}

bool validCid(const std::string& c) {
  if (c.size() > 64) return false;
  for (char ch : c)
    if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '-' || ch == '_'))
      return false;
  return true;
}

}  // namespace core

using namespace core;

void coreSetLoosePages(bool on) { loosePages = on; }

std::string apiState() {
  std::lock_guard<std::mutex> lk(mu);
  int present = 0, rated = 0, due = 0, fresh = 0, archived = 0;  // rated/due/fresh: per card
  for (auto& it : items)
    if (it.present) {
      if (it.archived) archived++;
      else present++;
    }
  for (const Work& w : works) {
    const Item& it = items[leadOf(w)];
    if (it.rated) rated++;
    if (!it.touched) fresh++;
    else if (it.due <= tick) due++;
  }
  std::string o = "{\"app\":\"choosen\",\"version\":" + std::to_string(version.load());
  o += ",\"instance\":\"" + hex64(sessionSeed) + "\"";
  o += ",\"warning\":" + jsonStr(backupWarning);
  o += ",\"backupDir\":" + jsonStr(g_cfg.backupDir);
  o += ",\"reviewShare\":" + fmtNum(g_cfg.reviewShare, 3);
  o += std::string(",\"groupWorks\":") + (g_cfg.groupWorks ? "true" : "false");
  o += std::string(",\"swipeButtons\":") + (g_cfg.swipeButtons ? "true" : "false");
  o += ",\"works\":" + std::to_string(works.size());
  o += ",\"groupedCount\":" + std::to_string(groups.size());
  o += ",\"root\":" + jsonStr(g_cfg.root);
  o += ",\"moreRoots\":[";
  for (size_t i = 0; i < g_cfg.moreRoots.size(); ++i) o += (i ? "," : "") + jsonStr(g_cfg.moreRoots[i]);
  o += "],\"maxDepths\":[";  // one per photo folder: the first, then moreRoots
  for (size_t i = 0; i <= g_cfg.moreRoots.size(); ++i) o += (i ? "," : "") + std::to_string(maxDepthOf((int)i));
  o += "],\"maxSubfolderDepth\":" + std::to_string(kMaxSubfolderDepth);
  o += std::string(",\"hasRoot\":") + (g_cfg.root.empty() ? "false" : "true");
  o += std::string(",\"scanning\":") + (scanning ? "true" : "false");
  o += ",\"scanError\":" + jsonStr(scanError);
  o += ",\"found\":" + std::to_string(scanFound.load());
  o += ",\"hashed\":" + std::to_string(scanHashed.load());
  o += ",\"toHash\":" + std::to_string(scanToHash.load());
  o += ",\"scansDone\":" + std::to_string(scansDone.load());
  o += ",\"scans\":[";
  for (const ScanResult& r : scanResults)
    o += (&r == &scanResults.front() ? "" : ",") + ("{\"scan\":" + std::to_string(r.scan)) + ",\"added\":" +
         std::to_string(r.added) + ",\"fresh\":" + std::to_string(r.fresh) + ",\"error\":" + jsonStr(r.error) + "}";
  o += "]";
  o += ",\"dupes\":" + std::to_string(scanDupes.load());
  o += ",\"copies\":" + std::to_string(copies.size());
  o += std::string(",\"remoteAccess\":") + (g_cfg.remote ? "true" : "false");
  o += ",\"items\":" + std::to_string(present);
  o += ",\"rated\":" + std::to_string(rated);
  o += ",\"due\":" + std::to_string(due);
  o += ",\"fresh\":" + std::to_string(fresh);
  o += ",\"tick\":" + std::to_string(tick);
  o += ",\"session\":" + std::to_string(sessionSwipes);
  o += ",\"artistDepth\":" + std::to_string(g_cfg.artistDepth);
  o += ",\"mouseMode\":" + std::to_string(g_cfg.mouseMode);
  o += ",\"keyMode\":" + std::to_string(g_cfg.keyMode);
  o += ",\"throwDelayMs\":" + std::to_string(g_cfg.throwDelayMs);
  o += ",\"longPressMs\":" + std::to_string(g_cfg.longPressMs);
  o += ",\"throwMs\":" + std::to_string(effectiveThrowMs());
  o += ",\"holdMs\":" + std::to_string(effectiveHoldMs());
  o += std::string(",\"advanced\":") + (g_cfg.advanced ? "true" : "false");
  o += std::string(",\"throwSlow\":") + (g_cfg.throwSlow ? "true" : "false");
  o += std::string(",\"overPoints\":") + (g_cfg.overPoints ? "true" : "false");
  o += std::string(",\"skipPassed\":") + (g_cfg.skipPassed ? "true" : "false");
  o += ",\"customKeys\":" + jsonStr(g_cfg.customKeys);
  o += ",\"customMouse\":" + jsonStr(g_cfg.customMouse);
  o += ",\"archived\":" + std::to_string(archived);
  o += ",\"ignore\":" + jsonStr(g_cfg.ignore);
  o += "}";
  return o;
}

std::string apiFolders(int64_t sinceMs, int box) {
  std::lock_guard<std::mutex> lk(mu);
  if (box >= 0) loadBoxes();
  const std::vector<Folder> saved = box >= 0 ? boxFolders(box) : std::vector<Folder>();
  if (baselineDirty) computeBaseline();
  // rank0/score0 = the comparison point: this session's start, or a moment in the past
  std::vector<int> rank0, rated0;
  std::vector<double> score0;
  if (sinceMs > 0) {
    ranksBefore(true, (uint64_t)sinceMs, rank0, score0, rated0);
  } else {
    ranksBefore(false, sessionTick0, rank0, score0, rated0);
  }
  if (box >= 0) {  // no earlier ranks to compare with
    rank0.assign(folders.size(), 0);
    rated0.assign(folders.size(), 0);
    score0.assign(folders.size(), 0);
  }
  std::string o;
  o.reserve(folders.size() * 180);
  o += "{\"artistDepth\":" + std::to_string(g_cfg.artistDepth) + ",\"since\":" + std::to_string(sinceMs) +
       ",\"folders\":[";
  for (size_t i = 0; i < folders.size(); ++i) {
    const Folder& f = box >= 0 ? saved[i] : folders[i];
    if (i) o += ',';
    o += "{\"path\":" + jsonStr(f.path) + ",\"name\":" + jsonStr(f.name) + ",\"depth\":" + std::to_string(f.depth) +
         ",\"total\":" + std::to_string(f.total) + ",\"images\":" + std::to_string(f.images) +
         ",\"rated\":" + std::to_string(f.rated) +
         ",\"liked\":" + std::to_string(f.liked) + ",\"supers\":" + std::to_string(f.supers) +
         ",\"score\":" + fmtNum(f.score, 1) + ",\"rank\":" + std::to_string(f.rank) +
         (isArtist(f) ? ",\"artist\":true" : "") + ",\"rank0\":" + std::to_string(rank0[i]) + ",\"score0\":" + fmtNum(score0[i], 1) +
         ",\"rated0\":" + std::to_string(rated0[i]) + "}";
  }
  o += "]}";
  return o;
}

// Swipes per local day for the last `days` days (today last), for the statistics panel.
std::string apiStats(int days) {
  std::lock_guard<std::mutex> lk(mu);
  days = std::clamp(days, 1, 366);
  struct Day {
    int like = 0, super = 0, pass = 0, hold = 0, archive = 0;
  };
  std::unordered_map<std::string, Day> byDay;
  int64_t from = nowMs() - (int64_t)days * 86400000LL - 86400000LL;
  int totalRated = 0, liked = 0, supers = 0;
  for (const Work& w : works) {
    const Item& it = items[leadOf(w)];
    if (it.rated) {
      totalRated++;
      liked += it.last != 'D';
      supers += it.last == 'S';
    }
  }
  std::unordered_set<uint64_t> seen;  // one swipe = one tick, even when it rated every page of a work
  for (auto& it : items) {
    for (auto& e : it.ev) {
      if (e.ms < from || !seen.insert(e.tick).second) continue;
      Day& d = byDay[localDay(e.ms)];
      if (e.a == 'L') d.like++;
      else if (e.a == 'S') d.super++;
      else if (e.a == 'D') d.pass++;
      else if (e.a == 'K') d.hold++;
      else if (e.a == 'A') d.archive++;
    }
  }
  std::string o = "{\"rated\":" + std::to_string(totalRated) + ",\"liked\":" + std::to_string(liked) +
                  ",\"supers\":" + std::to_string(supers) + ",\"days\":[";
  int64_t now = nowMs();
  for (int k = days - 1; k >= 0; --k) {
    std::string key = localDay(now - (int64_t)k * 86400000LL);
    Day d;
    auto f = byDay.find(key);
    if (f != byDay.end()) d = f->second;
    if (k != days - 1) o += ',';
    o += "{\"day\":\"" + key + "\",\"like\":" + std::to_string(d.like) + ",\"super\":" + std::to_string(d.super) +
         ",\"pass\":" + std::to_string(d.pass) + ",\"hold\":" + std::to_string(d.hold) +
         ",\"archive\":" + std::to_string(d.archive) + "}";
  }
  o += "]}";
  return o;
}

// Intersect the gallery scope with exact artist keys before computing counts, covers or pages.
// A root can have its own tile and separate child artists, so a subtree exclusion is incorrect.
static void excludeArtists(std::vector<char>& mask, const std::vector<int>& artist, const std::string& hidden) {
  if (hidden.empty()) return;
  std::vector<char> blocked(folders.size(), 0);
  for (const auto& key : split(hidden, '|')) {
    if (key.empty()) continue;
    auto f = folderByPath.find(key == "/*" ? "" : key);
    if (f != folderByPath.end() && (size_t)f->second < blocked.size()) blocked[f->second] = 1;
  }
  for (size_t f = 0; f < mask.size(); ++f) {
    const int a = artist[f];
    if ((size_t)a >= blocked.size() || blocked[a]) mask[f] = 0;
  }
}

std::string apiItems(const std::string& filter, const std::string& scope, const std::string& sort, int offset,
                     int limit, uint64_t seed, const std::string& hidden, int box) {
  std::lock_guard<std::mutex> lk(mu);
  auto m = scopeMask(scope);
  std::vector<int> artist;
  if (sort == "folder" || !hidden.empty()) artist = artistFolders();
  excludeArtists(m, artist, hidden);
  struct Card {
    int cover, lead;
    const std::vector<int>* pages;
  };
  std::vector<Card> cards;
  std::vector<std::vector<int>> archived;
  if (filter == "archived") {
    archived = archivedGroups(m, g_cfg.groupWorks || loosePages);
    if (box >= 0)
      archived.erase(std::remove_if(archived.begin(), archived.end(),
                                    [&](const std::vector<int>& g) { return boxIdOf(items[g[0]]) != box; }),
                     archived.end());
    for (auto& g : archived) {
      const Work W{-1, g, {}};
      cards.push_back({coverOf(W), leadOf(W), &g});
    }
  } else {
    for (const Work& W : listed()) {
      if ((size_t)W.folder >= m.size() || !m[W.folder]) continue;
      const int l = leadOf(W);
      if (cardMatches(filter, items[l])) cards.push_back({coverOf(W), l, W.shown()});
    }
  }
  auto S = [&](const Card& c) -> const Item& { return items[c.lead]; };
  // Every comparator ends on the cover id so pages of the same query never overlap or skip.
  if (sort == "folder") {
    // position of each artist folder in ranking order (ranked first, then by path), computed once
    std::vector<int> order(folders.size());
    for (size_t f = 0; f < folders.size(); ++f) order[f] = (int)f;
    std::sort(order.begin(), order.end(), [](int a, int b) {
      int ra = folders[a].rank ? folders[a].rank : INT_MAX, rb = folders[b].rank ? folders[b].rank : INT_MAX;
      if (ra != rb) return ra < rb;
      return folders[a].path < folders[b].path;
    });
    std::vector<int> pos(folders.size());
    for (size_t k = 0; k < order.size(); ++k) pos[order[k]] = (int)k;
    auto position = [&](int folder) {
      if ((size_t)folder >= artist.size()) return INT_MAX;
      int a = artist[folder];
      return (size_t)a < pos.size() ? pos[a] : INT_MAX;
    };
    std::sort(cards.begin(), cards.end(), [&](const Card& a, const Card& b) {
      int pa = position(items[a.cover].folder), pb = position(items[b.cover].folder);
      if (pa != pb) return pa < pb;
      if (S(a).p != S(b).p) return S(a).p > S(b).p;
      return a.cover < b.cover;
    });
  } else if (sort == "recent") {
    std::sort(cards.begin(), cards.end(), [&](const Card& a, const Card& b) {
      if (S(a).lastMs != S(b).lastMs) return S(a).lastMs > S(b).lastMs;
      return a.cover < b.cover;
    });
  } else if (sort == "name") {
    std::sort(cards.begin(), cards.end(), [](const Card& a, const Card& b) {
      if (items[a.cover].rel != items[b.cover].rel) return items[a.cover].rel < items[b.cover].rel;
      return a.cover < b.cover;
    });
  } else if (sort == "random") {  // seed lets "shuffle" give a new order each time
    std::vector<std::pair<uint64_t, size_t>> keyed;
    keyed.reserve(cards.size());
    for (size_t k = 0; k < cards.size(); ++k) keyed.push_back({mix64(items[cards[k].cover].fp ^ sessionSeed ^ seed), k});
    std::sort(keyed.begin(), keyed.end());
    std::vector<Card> shuffled;
    shuffled.reserve(cards.size());
    for (auto& kv : keyed) shuffled.push_back(cards[kv.second]);
    cards.swap(shuffled);
  } else {  // score
    std::sort(cards.begin(), cards.end(), [&](const Card& a, const Card& b) {
      const Item &A = S(a), &B = S(b);
      if (A.p != B.p) return A.p > B.p;
      if (A.nRatings != B.nRatings) return A.nRatings > B.nRatings;
      if (A.lastMs != B.lastMs) return A.lastMs > B.lastMs;
      return a.cover < b.cover;
    });
  }
  offset = std::max(0, offset);
  limit = std::clamp(limit, 1, 1000);
  std::string o = "{\"total\":" + std::to_string(cards.size()) + ",\"items\":[";
  for (int k = offset, c = 0; k < (int)cards.size() && c < limit; ++k, ++c) {
    if (c) o += ',';
    o += itemJson(cards[k].cover, "", cards[k].lead, cards[k].pages);
  }
  o += "]}";
  return o;
}

// The gallery's folder view: one tile per artist folder, with the best matching card as cover.
std::string apiFolderCards(const std::string& filter, const std::string& scope, const std::string& sort,
                           const std::string& hidden) {
  std::lock_guard<std::mutex> lk(mu);
  auto m = scopeMask(scope);
  std::vector<int> artist = artistFolders();
  excludeArtists(m, artist, hidden);
  struct Acc {
    int count = 0, cover = -1;
    double bestP = -1;
    int64_t bestMs = 0;
  };
  std::vector<Acc> acc(folders.size());
  for (const Work& W : listed()) {
    if ((size_t)W.folder >= m.size() || !m[W.folder] || (size_t)artist[W.folder] >= acc.size()) continue;
    const Item& it = items[leadOf(W)];
    if (!cardMatches(filter, it)) continue;
    Acc& a = acc[artist[W.folder]];
    a.count++;
    if (a.cover < 0 || it.p > a.bestP || (it.p == a.bestP && it.lastMs > a.bestMs))
      a.cover = coverOf(W), a.bestP = it.p, a.bestMs = it.lastMs;
  }
  std::vector<int> list;
  for (int f = 0; f < (int)folders.size(); ++f)
    if (acc[f].count > 0) list.push_back(f);
  std::sort(list.begin(), list.end(), [&](int a, int b) {
    if (sort == "count" && acc[a].count != acc[b].count) return acc[a].count > acc[b].count;
    if (sort == "name") return folders[a].path < folders[b].path;
    int ra = folders[a].rank ? folders[a].rank : INT_MAX, rb = folders[b].rank ? folders[b].rank : INT_MAX;
    if (ra != rb) return ra < rb;
    if (acc[a].count != acc[b].count) return acc[a].count > acc[b].count;
    return folders[a].path < folders[b].path;
  });
  std::string o = "{\"total\":" + std::to_string(list.size()) + ",\"folders\":[";
  for (size_t k = 0; k < list.size(); ++k) {
    const Folder& f = folders[list[k]];
    const Item& cv = items[acc[list[k]].cover];
    if (k) o += ',';
    o += "{\"path\":" + jsonStr(f.path) + ",\"name\":" + jsonStr(f.name) + ",\"depth\":" + std::to_string(f.depth) +
         ",\"rank\":" + std::to_string(f.rank) + ",\"score\":" + fmtNum(f.score, 1) +
         ",\"liked\":" + std::to_string(f.liked) + ",\"rated\":" + std::to_string(f.rated) +
         ",\"total\":" + std::to_string(f.total) + ",\"images\":" + std::to_string(f.images) +
         ",\"count\":" + std::to_string(acc[list[k]].count) + ",\"cover\":{\"id\":" +
         std::to_string(acc[list[k]].cover) + ",\"fp\":\"" + hex64(cv.fp) + "\"}}";
  }
  o += "]}";
  return o;
}

// Rates one image. The journal line is written and flushed before memory changes, so an
// acknowledged rating is always on disk; the slow flush (data lives on an HDD) runs outside `mu`
// so choosing the next card never waits for it.
std::string apiRate(int id, const std::string& fpHex, char a, const std::string& cid, const std::string& replaceCid,
                    int& status, int box, bool exact) {
  std::lock_guard<std::mutex> one(rateMu);  // see core_internal.h
  std::unique_lock<std::mutex> lk(mu);
  if ((a != 'L' && a != 'S' && a != 'D' && a != 'K' && a != 'A' && a != 'R' && a != 'M') || fpHex.size() != 16 ||
      !validCid(cid) || !validCid(replaceCid)) {
    status = 400;
    return "{\"error\":\"bad request\"}";
  }
  int idx = resolveItem(id, fpHex);
  if (idx < 0) {
    status = 404;
    return "{\"error\":\"unknown image\"}";
  }
  loadBoxes();
  if (a == 'A' && box >= 0 && !findBox(boxes, box))  // chosen, but deleted meanwhile: nothing changes
    return "{\"saved\":false,\"error\":\"box\"}";
  if (!cid.empty() && cidMap.count(cid)) {  // a retry of a rating that was already stored
    return "{\"saved\":true,\"duplicate\":true,\"tick\":" + std::to_string(cidMap[cid].front().tick) +
           ",\"item\":" + cardJson(idx) + ",\"chain\":[]}";
  }
  if (!cid.empty() && !pendingCids.insert(cid).second) {  // the same rating is being written right now
    status = 409;
    return "{\"error\":\"in progress\"}";
  }
  struct Unpend {  // runs with `mu` held on every exit path below
    const std::string& c;
    ~Unpend() {
      if (!c.empty()) pendingCids.erase(c);
    }
  } unpend{cid};
  if (a == 'M') {  // one more of what it is now, decided here, behind every earlier request
    const int w = items[idx].work;
    a = items[w >= 0 ? leadOf(works[w]) : idx].last == 'S' ? 'S' : 'L';
  }
  // One swipe rates the whole card: every page of the work gets the same event.
  std::vector<uint64_t> fps;
  const bool moved = a == 'A' && items[idx].archived;  // into another 保存フォルダ
  if (a == 'R' || moved) {  // the whole archived work (archived pages belong to no card)
    for (int p : archivedWith(idx)) fps.push_back(items[p].fp);
  } else if (items[idx].work >= 0) {
    for (int p : works[items[idx].work].pages) fps.push_back(items[p].fp);
  } else {
    fps.push_back(items[idx].fp);
  }
  // A correction revokes exactly the events created by the rating it replaces, and re-rates
  // exactly the files that rating covered (the card may have been regrouped or archived since).
  std::vector<CidRef> targets;
  if (!replaceCid.empty()) {
    auto r = cidMap.find(replaceCid);
    if (r != cidMap.end()) {
      // as they stand now: a rating corrected elsewhere since (the full view's "latest") is found
      // through the correction that replaced it, so this replaces that one instead of adding to it
      for (const CidRef& ref : r->second) {
        auto f = byFp.find(ref.fp);
        const uint64_t now = f == byFp.end() ? kNoTick : currentTick(items[f->second], ref.tick);
        if (now != kNoTick) targets.push_back({ref.fp, now});
      }
    } else if (replaceCid.rfind("tick-", 0) == 0) {
      targets = legacyRating(replaceCid, hex64(items[idx].fp));
    } else if (replaceCid == "latest") {
      // the card's newest rating at the moment this request is applied (requests arrive in order, so
      // quick corrections replace one another)
      uint64_t t = 0;
      for (uint64_t fp : fps)  // any page may carry it (rated while ungrouped)
        for (const Event& e : items[byFp[fp]].ev)
          if (e.a == 'L' || e.a == 'S' || e.a == 'D' || e.a == 'A') t = std::max(t, e.tick + 1);
      t = t ? t - 1 : UINT64_MAX;  // none: nothing to replace
      for (uint64_t fp : fps)
        for (const Event& e : items[byFp[fp]].ev)
          if (e.tick == t && (e.a == 'L' || e.a == 'S' || e.a == 'D' || e.a == 'A')) {
            targets.push_back({fp, t});
            break;
          }
    }
  }
  if (!targets.empty() && replaceCid != "latest" && !moved && a != 'R') {
    // a named rating keeps its extent: only the pictures it was given to, however they are grouped now
    fps.clear();
    for (const CidRef& t : targets)
      if (std::find(fps.begin(), fps.end(), t.fp) == fps.end() && byFp.count(t.fp)) fps.push_back(t.fp);
  }
  if (moved)  // the new place replaces the old one, in one write
    for (uint64_t fp : fps) {
      const auto& ev = items[byFp[fp]].ev;
      auto e = std::find_if(ev.rbegin(), ev.rend(), [](const Event& x) { return x.a == 'A'; });
      const uint64_t t = e == ev.rend() ? kNoTick : e->tick;
      if (t != kNoTick && std::none_of(targets.begin(), targets.end(), [&](const CidRef& r) { return r.fp == fp && r.tick == t; }))
        targets.push_back({fp, t});
    }
  int into = 0;
  std::string where;
  if (a == 'A') {
    loadBoxes();
    into = box >= 0 ? box : findBox(boxes, lastBox) ? lastBox : 0;
    if (into) where = "\tbox=" + std::to_string(into) + "\tinto=" + findBox(boxes, into)->second;
  }
  for (const CidRef& t : targets)
    if (std::find(fps.begin(), fps.end(), t.fp) == fps.end() && byFp.count(t.fp)) fps.push_back(t.fp);
  if (exact && !replaceCid.empty() && targets.empty())  // taken back meanwhile (another window)
    return "{\"saved\":false,\"error\":\"gone\"}";
  const uint64_t evTick = tick++;
  const int64_t ms = nowMs();
  const std::string of = ofKey(targets.size() + fps.size());
  std::string lines;
  for (const CidRef& t : targets) {
    auto f = byFp.find(t.fp);
    std::string abs = f == byFp.end() ? std::string() : absPathOf(items[f->second]);
    lines += std::to_string(evTick) + "\t" + std::to_string(ms) + "\t" + hex64(t.fp) + "\tX\t" + abs +
             targetKey(t) + of + "\n";
  }
  for (uint64_t fp : fps) {
    std::string abs = absPathOf(items[byFp[fp]]);
    lines += std::to_string(evTick) + "\t" + std::to_string(ms) + "\t" + hex64(fp) + "\t" + a + "\t" + abs +
             (cid.empty() ? "" : "\tcid=" + cid) + where + of + "\n";
  }

  std::unique_lock<std::mutex> jl(jmu);  // keeps journal order == tick order
  lk.unlock();
  if (g_journalHook) g_journalHook();
  bool saved = appendJournal(lines);
  jl.unlock();
  lk.lock();
  if (!saved) {
    logLine("ERROR: could not write ratings.log");
    status = 500;
    return "{\"error\":\"could not save\"}";
  }

  // items may have grown or been regrouped while unlocked; fingerprints and ids stay valid
  idx = byFp[fps[0]];
  std::vector<std::string> chain;  // by path: an archive rebuilds (and renumbers) the folders
  std::vector<double> before;
  std::vector<int> rankBefore;
  for (int f = items[idx].folder; f >= 0; f = folders[f].parent) {
    chain.push_back(folders[f].path);
    before.push_back(folders[f].score);
    rankBefore.push_back(folders[f].rank);
  }
  bool replaced = false;
  bool visibility = a == 'A' || a == 'R';  // archive changes which images form cards
  for (const CidRef& t : targets) {
    auto f = byFp.find(t.fp);
    if (f == byFp.end()) continue;
    Item& it = items[f->second];
    for (size_t k = it.ev.size(); k-- > 0;)
      if (t.is(it.ev[k])) {
        visibility |= it.ev[k].a == 'A' || it.ev[k].a == 'R';
        it.ev.erase(it.ev.begin() + (ptrdiff_t)k);
        replacedBy[{t.fp, t.tick}] = evTick;  // the new rating below is on this picture too
        replaced = true;
        break;
      }
    computeItem(it);
  }
  for (uint64_t fp : fps) {
    Item& it = items[byFp[fp]];
    Event ev{evTick, ms, a, into};
    it.ev.insert(std::upper_bound(it.ev.begin(), it.ev.end(), ev,
                                  [](const Event& x, const Event& y) { return x.tick < y.tick; }),
                 ev);
    if (!cid.empty()) cidMap[cid].push_back({fp, evTick});
    computeItem(it);
  }
  if (a == 'A') lastBox = into;
  if (!replaced && a != 'R') sessionSwipes++;
  if (visibility)
    rebuildFolders();
  else
    computeFolders();
  version++;

  std::string o = "{\"saved\":true,\"tick\":" + std::to_string(evTick) + ",\"replaced\":" +
                  (replaced ? "true" : "false") + ",\"pages\":" + std::to_string(fps.size()) +
                  ",\"item\":" + cardJson(idx) + ",\"chain\":[";
  for (size_t k = 0; k < chain.size(); ++k) {
    auto fi = folderByPath.find(chain[k]);
    if (fi == folderByPath.end()) continue;  // the folder has no cards left
    const Folder& f = folders[fi->second];
    if (o.back() != '[') o += ',';
    o += "{\"path\":" + jsonStr(f.path) + ",\"name\":" + jsonStr(f.name) + ",\"depth\":" + std::to_string(f.depth) +
         ",\"before\":" + fmtNum(before[k], 2) + ",\"after\":" + fmtNum(f.score, 2) +
         ",\"rankBefore\":" + std::to_string(rankBefore[k]) + ",\"rank\":" + std::to_string(f.rank) +
         ",\"rated\":" + std::to_string(f.rated) + ",\"total\":" + std::to_string(f.total) +
         (isArtist(f) ? ",\"artist\":true" : "") + "}";
  }
  o += "]}";
  return o;
}

namespace {

// Writes revocations (journal "X" lines, as a correction does) for the given events, then drops
// them from memory. Call with `lk` holding `mu`; it is released while the journal is written.
bool revokeEvents(std::unique_lock<std::mutex>& lk, const std::vector<CidRef>& targets) {
  const uint64_t evTick = tick++;
  const int64_t ms = nowMs();
  std::string lines;
  for (const CidRef& t : targets) {
    auto f = byFp.find(t.fp);
    std::string abs = f == byFp.end() ? std::string() : absPathOf(items[f->second]);
    lines += std::to_string(evTick) + "\t" + std::to_string(ms) + "\t" + hex64(t.fp) + "\tX\t" + abs +
             targetKey(t) + ofKey(targets.size()) + "\n";
  }
  std::unique_lock<std::mutex> jl(jmu);  // keeps journal order == tick order
  lk.unlock();
  bool saved = appendJournal(lines);
  jl.unlock();
  lk.lock();
  if (!saved) {
    logLine("ERROR: could not write ratings.log");
    return false;
  }
  bool visibility = false;
  for (const CidRef& t : targets) {
    auto f = byFp.find(t.fp);
    if (f == byFp.end()) continue;
    Item& it = items[f->second];
    for (size_t k = it.ev.size(); k-- > 0;)
      if (t.is(it.ev[k])) {
        visibility |= it.ev[k].a == 'A' || it.ev[k].a == 'R';
        it.ev.erase(it.ev.begin() + (ptrdiff_t)k);
        break;
      }
    computeItem(it);
  }
  if (visibility)
    rebuildFolders();
  else
    computeFolders();
  baselineDirty = true;  // the session's starting ranks are recomputed from what is left
  version++;
  return true;
}

}  // namespace

std::string apiRevoke(const std::string& cid, int& status, const std::string& fpHex) {
  std::lock_guard<std::mutex> one(rateMu);  // see core_internal.h
  std::unique_lock<std::mutex> lk(mu);
  if (cid.empty() || !validCid(cid)) {
    status = 400;
    return "{\"error\":\"bad request\"}";
  }
  if (cid.rfind("tick-", 0) == 0) {  // a rating from before ids, named as apiHistory does
    const std::vector<CidRef> old = legacyRating(cid, fpHex);
    if (old.empty()) return "{\"revoked\":0}";
    if (!revokeEvents(lk, old)) {
      status = 500;
      return "{\"error\":\"could not save\"}";
    }
    return "{\"revoked\":" + std::to_string(old.size()) + "}";
  }
  auto r = cidMap.find(cid);
  if (r == cidMap.end()) return "{\"revoked\":0}";
  // the ratings as they stand now: one corrected since (also on another screen or device) is
  // found through the correction that replaced it; one cancelled already is gone
  std::vector<CidRef> targets;
  for (const CidRef& t : r->second) {
    auto f = byFp.find(t.fp);
    if (f == byFp.end()) continue;
    const uint64_t now = currentTick(items[f->second], t.tick);
    if (now != kNoTick) targets.push_back({t.fp, now});
  }
  if (targets.empty()) {
    cidMap.erase(r);
    return "{\"revoked\":0}";
  }
  const int idx = byFp[targets[0].fp];
  if (!revokeEvents(lk, targets)) {
    status = 500;
    return "{\"error\":\"could not save\"}";
  }
  cidMap.erase(cid);
  return "{\"revoked\":" + std::to_string(targets.size()) + ",\"item\":" + itemJson(idx, "") + "}";
}

std::string apiResetRatings(const std::string& scope, bool dryRun, int& status) {
  std::lock_guard<std::mutex> one(rateMu);  // see core_internal.h
  std::unique_lock<std::mutex> lk(mu);
  if (scope.empty()) {  // never "everything" by accident
    status = 400;
    return "{\"error\":\"no folder\"}";
  }
  auto m = scopeMask(scope);
  std::vector<CidRef> targets;
  int images = 0;
  for (const Item& it : items) {
    if (it.folder < 0 || !m[it.folder]) continue;
    bool any = false;
    for (const Event& e : it.ev)
      if (e.a == 'L' || e.a == 'S' || e.a == 'D' || e.a == 'K') targets.push_back({it.fp, e.tick}), any = true;
    images += any;
  }
  const std::string counts = "\"images\":" + std::to_string(images) + ",\"ratings\":" + std::to_string(targets.size());
  if (dryRun || targets.empty()) return "{" + counts + "}";
  if (!revokeEvents(lk, targets)) {
    status = 500;
    return "{\"error\":\"could not save\"}";
  }
  logLine("reset: the ratings of " + std::to_string(images) + " images were revoked");
  return "{\"reset\":true," + counts + "}";
}

namespace {

std::vector<std::pair<uint64_t, int64_t>> picks;  // fingerprint, when; oldest first
bool picksLoaded = false;

std::wstring picksPath() { return g_dataDir + L"\\picks.tsv"; }

void loadPicks() {
  if (picksLoaded) return;
  picksLoaded = true;
  std::string text;
  if (!readFileBytes(picksPath(), text)) return;
  for (auto& line : split(text, '\n')) {
    auto f = split(line, '\t');
    if (f.empty() || f[0].size() != 16) continue;
    const uint64_t fp = std::strtoull(f[0].c_str(), nullptr, 16);
    if (fp) picks.push_back({fp, f.size() > 1 ? std::strtoll(f[1].c_str(), nullptr, 10) : 0});
  }
}

bool savePicks() {
  std::string out;
  for (auto& p : picks) out += hex64(p.first) + "\t" + std::to_string(p.second) + "\n";
  return writeFileAtomic(picksPath(), out);
}

}  // namespace

std::string apiPicks(const std::string& hidden) {
  std::lock_guard<std::mutex> lk(mu);
  loadPicks();
  std::vector<char> visible;
  if (!hidden.empty()) {
    visible.assign(folders.size(), 1);
    excludeArtists(visible, artistFolders(), hidden);
  }
  std::string o = "{\"items\":[";
  bool first = true;
  std::unordered_set<int> shown;  // works: two pages picked while ungrouped are one card
  for (auto p = picks.rbegin(); p != picks.rend(); ++p) {
    auto f = byFp.find(p->first);
    if (f == byFp.end() || (size_t)f->second >= items.size()) continue;
    const Item& item = items[f->second];
    if (!item.present) continue;  // moved or deleted: kept, not shown
    if (!hidden.empty() && ((size_t)item.folder >= visible.size() || !visible[item.folder])) continue;
    const int w = loosePages ? item.group : item.work;
    if (w >= 0 && !shown.insert(w).second) continue;
    if (!first) o += ',';
    first = false;
    // a work with its pages, as in the gallery; grouping off, the page that was picked
    if (w >= 0 && !g_cfg.groupWorks) o += itemJson(f->second, "", -1, listed()[w].shown());
    else o += cardJson(f->second);
  }
  return o + "]}";
}

std::string apiPick(const std::string& fpHex, bool add, int& status) {
  std::lock_guard<std::mutex> lk(mu);
  const uint64_t fp = fpHex.size() == 16 ? std::strtoull(fpHex.c_str(), nullptr, 16) : 0;
  if (!fp) {
    status = 400;
    return "{\"error\":\"bad request\"}";
  }
  loadPicks();
  // a work is one pick, as it is listed: any of its saved pages stands for it (pages picked while
  // ungrouped), so adding the cover adds nothing more and taking it out takes them all out
  auto f = byFp.find(fp);
  const int w = f != byFp.end() ? items[f->second].group : -1;
  auto same = [&](const std::pair<uint64_t, int64_t>& p) {
    if (p.first == fp) return true;
    auto g = byFp.find(p.first);
    return w >= 0 && g != byFp.end() && items[g->second].group == w;
  };
  const bool picked = std::any_of(picks.begin(), picks.end(), same);
  if (add && !picked) picks.push_back({fp, nowMs()});
  else if (!add && picked) picks.erase(std::remove_if(picks.begin(), picks.end(), same), picks.end());
  else return "{\"ok\":true,\"count\":" + std::to_string(picks.size()) + "}";
  if (!savePicks()) {
    status = 500;
    return "{\"error\":\"could not save\"}";
  }
  return "{\"ok\":true,\"count\":" + std::to_string(picks.size()) + "}";
}

std::string apiBoxes() {
  std::lock_guard<std::mutex> lk(mu);
  loadBoxes();
  std::unordered_map<int, int> n;
  for (auto& g : archivedGroups(std::vector<char>(folders.size(), 1), g_cfg.groupWorks || loosePages)) n[boxIdOf(items[g[0]])]++;
  std::string o = "{\"last\":" + std::to_string(findBox(boxes, lastBox) ? lastBox : 0) + ",\"boxes\":[";
  for (const auto& [id, name] : boxes.list)
    o += (id ? "," : "") + ("{\"id\":" + std::to_string(id)) + ",\"name\":" + jsonStr(name) + ",\"n\":" + std::to_string(n[id]) + "}";
  return o + "]}";
}

std::string apiBoxOp(const std::string& op, int id, std::string name, int& status) {
  std::lock_guard<std::mutex> lk(mu);
  loadBoxes();
  auto bad = [&](const char* why) {
    status = 400;
    return std::string("{\"ok\":false,\"error\":\"") + why + "\"}";
  };
  for (char& c : name)
    if ((unsigned char)c < 0x20) c = ' ';
  while (!name.empty() && name.back() == ' ') name.pop_back();
  name.erase(0, std::min(name.find_first_not_of(' '), name.size()));
  Boxes next = boxes;  // changed here, used only once it is on the disk
  auto* b = findBox(next, id);
  if (op == "add" || op == "rename") {
    if (name.empty() || name.size() > 180) return bad("name");
    for (const auto& x : next.list)
      if (toLower(x.second) == toLower(name) && (op == "add" || x.first != id)) {
        if (op == "rename") return bad("exists");
        return "{\"ok\":true,\"id\":" + std::to_string(x.first) + "}";  // the one there is
      }
    if (op == "add") {
      for (uint64_t k = (uint64_t)nowMs();; ++k) {
        id = (int)(mix64(k ^ sessionSeed) & 0x3fffffff);
        if (id && !findBox(next, id) && !next.gone.count(id)) break;
      }
      next.list.push_back({id, name});
    } else if (b) {
      b->second = name;
    } else {
      return bad("box");
    }
  } else if (op == "delete") {  // its pictures stay archived, in box 0
    if (!b || id == 0) return bad("box");
    std::erase_if(next.list, [&](const auto& x) { return x.first == id; });
    next.gone.insert(id);
  } else {
    return bad("op");
  }
  if (!saveBoxes(next)) {
    status = 500;
    return "{\"ok\":false,\"error\":\"save\"}";
  }
  boxes = std::move(next);
  version++;
  return "{\"ok\":true,\"id\":" + std::to_string(id) + "}";
}

void coreForgetPicksForTest() {
  std::lock_guard<std::mutex> lk(mu);
  boxes = Boxes();
  lastBox = 0, boxesLoaded = false;
  picks.clear();
  picksLoaded = false;
}

// One picture's ratings in order (withdrawn ones are gone already), each with the points it had
// right after it, replayed as computeItem does, and how to name it for a correction (/api/rate's
// replace): the id of the rating it came from, or "tick-<n>-<fp>-<ms>" for one from before ids (fp: the page whose history it is in).
// {"events":[{"a":"L","ms":..,"p":67,"ref":".."},...]}
std::string apiHistory(int id, const std::string& fpHex) {
  std::lock_guard<std::mutex> lk(mu);
  int idx = resolveItem(id, fpHex);
  if (idx < 0) return "{\"events\":[]}";
  // a work rated as one: the page that speaks for it (rated while ungrouped, it may not be the cover)
  if (g_cfg.groupWorks && items[idx].work >= 0) idx = leadOf(works[items[idx].work]);
  const Item& it = items[idx];
  std::unordered_map<uint64_t, const std::string*> cidOfTick;
  for (const auto& [c, refs] : cidMap)
    for (const CidRef& r : refs)
      if (r.fp == it.fp) cidOfTick[r.tick] = &c;
  double p = 0;
  int nL = 0, nS = 0;
  std::string o = "{\"events\":[";
  bool first = true;
  for (const Event& e : it.ev) {
    if (e.a != 'L' && e.a != 'S' && e.a != 'D' && e.a != 'A') continue;
    if (e.a == 'L') {
      p = nL + nS == 0 ? kPtsLike : p + (nS ? kAddLikeOnSuper : kAddLike);
      nL++;
    } else if (e.a == 'S') {
      p = nS ? p + kAddSuper : std::max(kPtsSuper, p + kAddSuper);
      nS++;
    }
    o += std::string(first ? "" : ",") + "{\"a\":\"" + e.a + "\",\"ms\":" + std::to_string(e.ms) + ",\"p\":" + fmtNum(p, 0);
    auto c = cidOfTick.find(e.tick);
    o += ",\"ref\":" + jsonStr(c != cidOfTick.end() ? *c->second : "tick-" + std::to_string(e.tick) + "-" + hex64(it.fp) + "-" + std::to_string(e.ms));
    o += "}";
    first = false;
  }
  return o + "]}";
}
