#pragma once
#ifndef BASE_DIR
#define BASE_DIR "/ZhiXia"
#endif
// 单词记忆模块（供 CydUsage 使用）
#include <Arduino.h>
#include <SD.h>

#define WORDS_FILE BASE_DIR "/words.txt"
#define WORD_MAX 150

struct Word {
  String en, ph, cn, date;
  uint8_t pass;
  uint8_t recent;
};

Word words[WORD_MAX];
int wordCount = 0;
long todayEpoch = 0;

int wDaysInMonth(int y, int m) {
  static const int d[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
  if (m < 1 || m > 12) return 30;
  return d[m - 1];
}

long wDateToEpoch(int y, int m, int d) {
  long days = 0;
  for (int yy = 1970; yy < y; yy++) days += (yy % 4 == 0 && (yy % 100 != 0 || yy % 400 == 0)) ? 366 : 365;
  for (int mm = 1; mm < m; mm++) days += wDaysInMonth(y, mm);
  days += d - 1;
  return days;
}

long wParseDate(const String &s) {
  int y = 0, mo = 0, da = 0;
  if (sscanf(s.c_str(), "%d-%d-%d", &y, &mo, &da) != 3) return -1;
  if (y < 1970 || mo < 1 || mo > 12 || da < 1 || da > 31) return -1;
  return wDateToEpoch(y, mo, da);
}

int wDaysSince(const String &date) {
  long e = wParseDate(date);
  if (e < 0 || todayEpoch <= 0) return 0;
  long d = todayEpoch - e;
  return d < 0 ? 0 : (int)d;
}

long wWeekEpochOfDate(const String &date) {
  long e = wParseDate(date);
  if (e < 0) e = todayEpoch > 0 ? todayEpoch : 0;
  long dow = ((e % 7) + 7) % 7;
  return e - ((dow + 3) % 7);
}

int wWordAgeWeeks(int idx) {
  if (todayEpoch <= 0) return 0;
  long nowWeek = todayEpoch - ((((todayEpoch % 7) + 7) % 7 + 3) % 7);
  long w = wWeekEpochOfDate(words[idx].date);
  long d = (nowWeek - w) / 7;
  if (d < 0) d = 0;
  if (d > 60) d = 60;
  return (int)d;
}

int wWeightFor(int mode, int idx) {
  int pass = words[idx].pass;
  if (pass > 5) pass = 5;
  int age = wWordAgeWeeks(idx);
  float ageF;
  if (mode == 3) {
    if (age > 6) age = 6;
    ageF = 1.0f + 5.0f * (float)age / (float)(age + 2);
  } else {
    if (age > 3) age = 3;
    ageF = 1.0f + (float)age;
  }
  float passF = 1.0f + (5 - pass) * 0.8f;
  int raw = (int)(ageF * passF + 0.5f);
  int maxRaw = (mode == 3) ? 24 : 20;
  int w = 1 + (int)((float)(raw - 1) * 4.0f / (float)(maxRaw - 1) + 0.5f);
  if (w < 1) w = 1;
  if (w > 5) w = 5;
  return w;
}

String wFieldAt(const String &line, int idx) {
  int p = 0;
  for (int k = 0; k < idx; k++) {
    p = line.indexOf('\t', p);
    if (p < 0) return "";
    p++;
  }
  int q = line.indexOf('\t', p);
  return (q < 0) ? line.substring(p) : line.substring(p, q);
}

String wEpochToDate(long e) {
  if (e < 0) return "";
  long days = e;
  int y = 1970;
  for (;;) {
    int dy = ((y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)) ? 366 : 365);
    if (days < dy) break;
    days -= dy;
    y++;
  }
  int m = 1;
  while (m < 12 && days >= wDaysInMonth(y, m)) {
    days -= wDaysInMonth(y, m);
    m++;
  }
  char b[16];
  snprintf(b, sizeof(b), "%04d-%02d-%02d", y, m, (int)days + 1);
  return String(b);
}

String wMondayOfDate(const String &date) {
  long e = wParseDate(date);
  if (e < 0) e = todayEpoch > 0 ? todayEpoch : 0;
  long dow = ((e % 7) + 7) % 7;
  long mon = e - ((dow + 3) % 7);
  return wEpochToDate(mon);
}

#define WORDS_DIR BASE_DIR "/wordlists"
#define WGROUP_MAX 60
#define WGROUP_FILE "words.txt"

struct WGroup {
  char path[52];
  char week[12];
  int count;
};

WGroup wGroups[WGROUP_MAX];
int wGroupCount = 0;
int wGroupCur = 0;

// 周文件夹：/ZhiXia/wordlists/2026-10-05
static void wWeekDir(char *buf, size_t n, const char *week) {
  snprintf(buf, n, WORDS_DIR "/%s", week);
}

// 周词表：/ZhiXia/wordlists/2026-10-05/words.txt（超 150 词用 words_2.txt …）
static void wGroupPath(char *buf, size_t n, const char *week, int part) {
  if (part <= 1) snprintf(buf, n, WORDS_DIR "/%s/" WGROUP_FILE, week);
  else snprintf(buf, n, WORDS_DIR "/%s/words_%d.txt", week, part);
}

// 单词录音：/ZhiXia/wordlists/2026-10-05/adolescent.mp3
// 命名规则与手机端一致：小写，非 a-z0-9 转下划线，压缩连续下划线
void wWordAudioPath(char *buf, size_t n, const char *week, const String &en) {
  char name[40];
  int o = 0;
  bool lastUs = false;
  for (int i = 0; i < (int)en.length() && o < (int)sizeof(name) - 5; i++) {
    char c = en[i];
    if (c >= 'A' && c <= 'Z') c = c - 'A' + 'a';
    bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    if (ok) { name[o++] = c; lastUs = false; }
    else if (!lastUs && o > 0) { name[o++] = '_'; lastUs = true; }
  }
  while (o > 0 && name[o - 1] == '_') o--;
  name[o] = 0;
  snprintf(buf, n, WORDS_DIR "/%s/%s.mp3", week, name);
}

void wordsLoad() {
  wordCount = 0;
  File f = SD.open(WORDS_FILE, FILE_READ);
  if (!f) { Serial.println("words.txt not found"); return; }
  while (f.available() && wordCount < WORD_MAX) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (line.length() == 0 || line[0] == '#') continue;
    Word &w = words[wordCount];
    w.en = wFieldAt(line, 0);
    w.ph = wFieldAt(line, 1);
    w.cn = wFieldAt(line, 2);
    w.date = wFieldAt(line, 3);
    String ps = wFieldAt(line, 4);
    String rs = wFieldAt(line, 5);
    w.pass = ps.length() ? (uint8_t)ps.toInt() : 0;
    w.recent = rs.length() ? (uint8_t)rs.toInt() : 0;
    if (w.en.length() == 0) continue;
    wordCount++;
  }
  f.close();
  Serial.printf("words loaded: %d\n", wordCount);
}

void wordsSave() {
  File f = SD.open(WORDS_FILE, FILE_WRITE);
  if (f) {
    for (int i = 0; i < wordCount; i++) {
      f.print(words[i].en); f.print('\t');
      f.print(words[i].ph); f.print('\t');
      f.print(words[i].cn); f.print('\t');
      f.print(words[i].date); f.print('\t');
      f.print(words[i].pass); f.print('\t');
      f.println(words[i].recent);
    }
    f.close();
  }
  if (wGroupCount > 0 && wGroupCur >= 0 && wGroupCur < wGroupCount) {
    File g = SD.open(wGroups[wGroupCur].path, FILE_WRITE);
    if (g) {
      g.printf("#week %s\n", wGroups[wGroupCur].week);
      for (int i = 0; i < wordCount; i++) {
        g.print(words[i].en); g.print('\t');
        g.print(words[i].ph); g.print('\t');
        g.print(words[i].cn); g.print('\t');
        g.print(words[i].date); g.print('\t');
        g.print(words[i].pass); g.print('\t');
        g.println(words[i].recent);
      }
      g.close();
      wGroups[wGroupCur].count = wordCount;
    }
  }
}

// 清空某目录下的词表 txt（保留 mp3）
static void wClearTxtIn(const String &dir) {
  File d = SD.open(dir);
  if (!d || !d.isDirectory()) { if (d) d.close(); return; }
  String names[16];
  int n = 0;
  File e = d.openNextFile();
  while (e && n < 16) {
    bool isDir = e.isDirectory();
    String nm = e.name();
    int sl = nm.lastIndexOf('/');
    if (sl >= 0) nm = nm.substring(sl + 1);
    e.close();
    if (!isDir && nm.endsWith(".txt")) names[n++] = nm;
    e = d.openNextFile();
  }
  if (e) e.close();
  d.close();
  for (int i = 0; i < n; i++) SD.remove(dir + "/" + names[i]);
}

void wordsSplitGroups() {
  if (!SD.exists(WORDS_DIR)) SD.mkdir(WORDS_DIR);
  // 清掉顶层遗留的 *.txt（旧结构），周文件夹保持不动
  wClearTxtIn(String(WORDS_DIR));

  String weeks[WGROUP_MAX];
  int wn = 0;
  File src = SD.open(WORDS_FILE, FILE_READ);
  if (!src) return;
  while (src.available()) {
    String line = src.readStringUntil('\n');
    line.trim();
    if (!line.length() || line[0] == '#') continue;
    String mon = wMondayOfDate(wFieldAt(line, 3));
    if (!mon.length()) continue;
    bool found = false;
    for (int i = 0; i < wn; i++) if (weeks[i] == mon) { found = true; break; }
    if (!found && wn < WGROUP_MAX) weeks[wn++] = mon;
  }
  src.close();

  for (int i = 0; i < wn; i++)
    for (int j = i + 1; j < wn; j++)
      if (weeks[j] > weeks[i]) { String t = weeks[i]; weeks[i] = weeks[j]; weeks[j] = t; }

  for (int wi = 0; wi < wn; wi++) {
    char dir[40];
    wWeekDir(dir, sizeof(dir), weeks[wi].c_str());
    if (!SD.exists(dir)) SD.mkdir(dir);
    wClearTxtIn(String(dir));

    File s2 = SD.open(WORDS_FILE, FILE_READ);
    if (!s2) return;
    int part = 1, cnt = 0;
    char path[52];
    wGroupPath(path, sizeof(path), weeks[wi].c_str(), part);
    File out = SD.open(path, FILE_WRITE);
    if (!out) { s2.close(); continue; }
    out.printf("#week %s\n", weeks[wi].c_str());
    while (s2.available()) {
      String line = s2.readStringUntil('\n');
      line.trim();
      if (!line.length() || line[0] == '#') continue;
      if (wMondayOfDate(wFieldAt(line, 3)) != weeks[wi]) continue;
      if (cnt >= WORD_MAX) {
        out.close();
        part++;
        wGroupPath(path, sizeof(path), weeks[wi].c_str(), part);
        out = SD.open(path, FILE_WRITE);
        if (!out) break;
        out.printf("#week %s\n#part %d\n", weeks[wi].c_str(), part);
        cnt = 0;
      }
      out.println(line);
      cnt++;
    }
    s2.close();
    if (out) out.close();
  }
  Serial.printf("words split into %d week folders\n", wn);
}

void wordsScanGroups() {
  wGroupCount = 0;
  File d = SD.open(WORDS_DIR);
  if (!d) return;
  File e = d.openNextFile();
  while (e && wGroupCount < WGROUP_MAX) {
    if (e.isDirectory()) {
      String n = e.name();
      int sl = n.lastIndexOf('/');
      if (sl >= 0) n = n.substring(sl + 1);
      e.close();
      if (n.length() >= 10) {
        char path[52];
        wGroupPath(path, sizeof(path), n.c_str(), 1);
        int cnt = 0;
        File f = SD.open(path, FILE_READ);
        if (f) {
          while (f.available()) {
            String l = f.readStringUntil('\n');
            l.trim();
            if (!l.length() || l[0] == '#') continue;
            cnt++;
          }
          f.close();
        }
        if (cnt > 0) {
          WGroup &g = wGroups[wGroupCount];
          snprintf(g.path, sizeof(g.path), "%s", path);
          snprintf(g.week, sizeof(g.week), "%s", n.substring(0, 10).c_str());
          g.count = cnt;
          wGroupCount++;
        }
      }
      e = d.openNextFile();
      continue;
    }
    e.close();
    e = d.openNextFile();
  }
  d.close();
  for (int i = 0; i < wGroupCount; i++)
    for (int j = i + 1; j < wGroupCount; j++)
      if (strcmp(wGroups[j].week, wGroups[i].week) > 0) { WGroup t = wGroups[i]; wGroups[i] = wGroups[j]; wGroups[j] = t; }
  Serial.printf("word groups: %d\n", wGroupCount);
  if (wGroupCount > 0) {
    long e2 = wParseDate(String(wGroups[0].week));
    if (e2 > 0) {
      todayEpoch = e2 + 7;
      Serial.printf("today = newest week + 1: %s\n", wEpochToDate(todayEpoch).c_str());
    }
  }
}

bool wordsLoadGroup(int gi) {
  wordCount = 0;
  wGroupCur = gi;
  if (gi < 0 || gi >= wGroupCount) return false;
  File f = SD.open(wGroups[gi].path, FILE_READ);
  if (!f) return false;
  while (f.available() && wordCount < WORD_MAX) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (!line.length() || line[0] == '#') continue;
    Word &w = words[wordCount];
    w.en = wFieldAt(line, 0);
    w.ph = wFieldAt(line, 1);
    w.cn = wFieldAt(line, 2);
    w.date = wFieldAt(line, 3);
    String ps = wFieldAt(line, 4);
    String rs = wFieldAt(line, 5);
    w.pass = ps.length() ? (uint8_t)ps.toInt() : 0;
    w.recent = rs.length() ? (uint8_t)rs.toInt() : 0;
    if (w.en.length() == 0) continue;
    wordCount++;
  }
  f.close();
  Serial.printf("group %d/%d loaded: %d words\n", gi + 1, wGroupCount, wordCount);
  return true;
}

void wordsBoot() {
  wordsScanGroups();
  if (wGroupCount == 0 && SD.exists(WORDS_FILE)) {
    wordsSplitGroups();
    wordsScanGroups();
  }
  if (wGroupCount > 0) {
    wordsLoadGroup(0);
  } else {
    wordsLoad();
  }
}

// 结构迁移：
//   /ZhiXia/words/*.txt          → /ZhiXia/wordlists/<week>/words.txt
//   /ZhiXia/wordlists/<week>.txt → /ZhiXia/wordlists/<week>/words.txt
void wordsMigrateDir() {
  for (int pass = 0; pass < 2; pass++) {
    const char *srcDir = (pass == 0) ? (BASE_DIR "/words") : WORDS_DIR;
    if (!SD.exists(srcDir)) continue;
    File d = SD.open(srcDir);
    if (!d || !d.isDirectory()) { if (d) d.close(); continue; }

    String names[WGROUP_MAX];
    int n = 0;
    File e = d.openNextFile();
    while (e && n < WGROUP_MAX) {
      bool isDir = e.isDirectory();
      String nm = e.name();
      int sl = nm.lastIndexOf('/');
      if (sl >= 0) nm = nm.substring(sl + 1);
      e.close();
      if (!isDir && nm.endsWith(".txt") && nm.length() >= 10) names[n++] = nm;
      e = d.openNextFile();
    }
    if (e) e.close();
    d.close();

    int moved = 0;
    for (int i = 0; i < n; i++) {
      String week = names[i].substring(0, 10);
      char dir[40];
      wWeekDir(dir, sizeof(dir), week.c_str());
      if (!SD.exists(dir)) SD.mkdir(dir);
      String from = String(srcDir) + "/" + names[i];
      String to = String(dir) + "/" WGROUP_FILE;
      if (SD.exists(to)) SD.remove(from);
      else if (SD.rename(from, to)) moved++;
      else SD.remove(from);
    }
    if (moved > 0) Serial.printf("migrated %d week files into folders\n", moved);
    if (pass == 0 && n > 0) SD.rmdir(srcDir);
  }
}

// 把各周文件夹里的词表汇总回 /ZhiXia/words.txt（去重），供 App 补全旧词
void wordsRebuildSource() {
  if (!SD.exists(WORDS_DIR)) return;
  File d = SD.open(WORDS_DIR);
  if (!d || !d.isDirectory()) { if (d) d.close(); return; }

  String dirs[WGROUP_MAX];
  int dn = 0;
  File e = d.openNextFile();
  while (e && dn < WGROUP_MAX) {
    bool isDir = e.isDirectory();
    String nm = e.name();
    int sl = nm.lastIndexOf('/');
    if (sl >= 0) nm = nm.substring(sl + 1);
    e.close();
    if (isDir && nm.length() >= 10) dirs[dn++] = nm;
    e = d.openNextFile();
  }
  if (e) e.close();
  d.close();

  File tmp = SD.open(BASE_DIR "/words_new.txt", FILE_WRITE);
  if (!tmp) return;
  String seenAll = "|";
  int total = 0;
  for (int i = 0; i < dn; i++) {
    char path[52];
    wGroupPath(path, sizeof(path), dirs[i].c_str(), 1);
    File f = SD.open(path, FILE_READ);
    while (f && f.available()) {
      String line = f.readStringUntil('\n');
      line.trim();
      if (!line.length() || line[0] == '#') continue;
      String key = wFieldAt(line, 0);
      key.toLowerCase();
      if (key.length() == 0) continue;
      if (seenAll.indexOf("|" + key + "|") >= 0) continue;
      seenAll += key + "|";
      tmp.println(line);
      total++;
    }
    if (f) f.close();
  }
  tmp.close();
  SD.remove(WORDS_FILE);
  SD.rename(BASE_DIR "/words_new.txt", WORDS_FILE);
  Serial.printf("words source rebuilt: %d words from %d week folders\n", total, dn);
}

int wBuildCandidates(int mode, int *out) {
  int n = 0;
  for (int i = 0; i < wordCount; i++) {
    int ds = wDaysSince(words[i].date);
    uint8_t p = words[i].pass;
    bool ok = false;
    if (mode == 1) ok = (ds <= 21);
    else if (mode == 2) ok = (ds <= 21 && p <= 3);
    else if (mode == 3) ok = (ds <= 42);
    else if (mode == 4) ok = (ds <= 42) && ((p <= 5) || words[i].recent);
    if (ok) out[n++] = i;
  }
  return n;
}

int wWeightOf(int mode, int idx) {
  int w = (mode == 2) ? (3 - (int)words[idx].pass) : (6 - (int)words[idx].pass);
  if (w < 1) w = 1;
  w = 1 + w * w;
  if (wDaysSince(words[idx].date) > (mode == 2 ? 14 : 28)) w += 3;
  return w;
}

int wPickWeighted(int mode, int *cand, int n, int avoid) {
  if (n <= 0) return -1;
  if (mode == 1 || mode == 3) return cand[random(n)];
  long wsum = 0;
  for (int i = 0; i < n; i++) {
    if (cand[i] == avoid && n > 1) continue;
    wsum += wWeightOf(mode, cand[i]);
  }
  if (wsum <= 0) {
    for (int i = 0; i < n; i++) if (cand[i] != avoid || n <= 1) return cand[i];
    return cand[0];
  }
  long r = random(wsum);
  for (int i = 0; i < n; i++) {
    if (cand[i] == avoid && n > 1) continue;
    r -= wWeightOf(mode, cand[i]);
    if (r < 0) return cand[i];
  }
  for (int i = n - 1; i >= 0; i--) if (cand[i] != avoid) return cand[i];
  return cand[n - 1];
}

uint8_t wSeen[WORD_MAX];

void wSeenReset() { memset(wSeen, 0, sizeof(wSeen)); }

int wDrawWeight100(int mode, int idx) {
  if (mode == 2) {
    int pass = words[idx].pass;
    if (pass > 3) pass = 3;
    int base = (4 - pass) * 25;
    int ds = wDaysSince(words[idx].date);
    if (ds > 7 && ds <= 14) base = base * 90 / 100;
    else if (ds > 14) base = base * 85 / 100;
    return base;
  }
  int pass = words[idx].pass;
  if (pass > 5) pass = 5;
  int base = (6 - pass) * 100 / 6;
  int ds = wDaysSince(words[idx].date);
  int f = 100;
  if (ds > 7) {
    int wk = (ds - 1) / 7;
    if (wk > 5) wk = 5;
    f = 100 - wk * 5;
  }
  return base * f / 100;
}

int wPickOnce(int mode, int *cand, int n) {
  if (n <= 0) return -1;
  long wsum = 0;
  for (int i = 0; i < n; i++) {
    int idx = cand[i];
    if (wSeen[idx]) continue;
    wsum += wDrawWeight100(mode, idx);
  }
  if (wsum <= 0) return -1;
  long r = random(wsum);
  for (int i = 0; i < n; i++) {
    int idx = cand[i];
    if (wSeen[idx]) continue;
    r -= wDrawWeight100(mode, idx);
    if (r < 0) { wSeen[idx] = 1; return idx; }
  }
  return -1;
}
void wMarkRemembered(int idx) {
  if (idx < 0 || idx >= wordCount) return;
  if (words[idx].pass < 250) words[idx].pass++;
  words[idx].recent = 0;
  wordsSave();
}

void wMarkForgot(int idx, bool fromDetect2) {
  if (idx < 0 || idx >= wordCount) return;
  words[idx].pass = 0;
  if (fromDetect2) words[idx].recent = 1;
  wordsSave();
}

void wShuffleByWeight(int *a, int n, int mode) {
  static uint32_t key[WORD_MAX];
  for (int i = 0; i < n; i++) key[i] = (uint32_t)random(65536) * 100u / (uint32_t)wWeightFor(mode, a[i]);
  for (int i = 1; i < n; i++) {
    uint32_t k = key[i];
    int v = a[i];
    int j = i - 1;
    while (j >= 0 && key[j] > k) { key[j + 1] = key[j]; a[j + 1] = a[j]; j--; }
    key[j + 1] = k;
    a[j + 1] = v;
  }
}

int wAddWeekRepeat(int *cand, int n, int mode) {
  if (mode != 1 && mode != 3) return n;
  int add = 0;
  for (int i = 0; i < n; i++) {
    if (wWordAgeWeeks(cand[i]) != 0) continue;
    if (n + add >= WORD_MAX) break;
    cand[n + add] = cand[i];
    add++;
  }
  return n + add;
}