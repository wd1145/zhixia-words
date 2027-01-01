#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <time.h>
#include <sys/time.h>
#include <math.h>
#include <SPI.h>
#include <SD.h>
#include <Preferences.h>
#include <WebServer.h>
#include <JPEGDEC.h>
#include <AudioFileSourceSD.h>
#include <AudioGeneratorMP3.h>
#include <AudioGeneratorWAV.h>
#include <AudioOutput.h>
#include <AudioOutputI2S.h>
#include "driver/i2s.h"
#include "esp_sleep.h"
#define BASE_DIR "/Zhixia"
#include "config.h"
#include "logo.h"
#include "esplogo.h"
#include "pinyin.h"
#include "gbk.h"
#include "words.h"
#include "ipafont.h"
#include "esp32/rom/miniz.h"

enum Page { PAGE_HOME, PAGE_BALANCE, PAGE_FILES, PAGE_SETTINGS, PAGE_ABOUT, PAGE_GPIO, PAGE_MUSIC, PAGE_NOTE, PAGE_CALC, PAGE_TXT, PAGE_NOTELIST, PAGE_NOTENAME, PAGE_WIFI, PAGE_WIFIPASS, PAGE_RGB, PAGE_FILENAME, PAGE_IMG, PAGE_GRAPH, PAGE_PLAYLIST, PAGE_WAVE, PAGE_FUNCIN, PAGE_WORDS, PAGE_WMODE, PAGE_WNEW, PAGE_CAM, PAGE_CAMPHOTO, PAGE_WLIST, PAGE_WVIEW, PAGE_WRECK, PAGE_WFILT, PAGE_WQUIZ, PAGE_WADDPICK, PAGE_APHOT };
Page page = PAGE_HOME;
Preferences prefs;
extern JPEGDEC jpeg;
void powerOffNow();

#define DS_BLUE 0x4B5F
#define DS_BLUE_DIM 0x851F
#define DEG2RAD 0.01745329252f

#define GH_BG 0x0882
#define GH_TEXT 0xCE9B
#define GH_BLUE 0x583F
#define GH_BORDER 0x31A7
#define GH_MUTED 0x8CB3
#define GH_GREEN 0x3DCA
#define GH_CARD 0x10C4
#define GH_DARK 0x0000

#define F_MAIN 2
#define F_SMALL 1

#define ENABLE_VIDEO 1

uint8_t rot = 0;

class Panel_MirrorX : public lgfx::Panel_ST7789 {
protected:
  uint8_t getMadCtl(uint8_t r) const override {
    return lgfx::Panel_ST7789::getMadCtl(r) ^ 0x04;
  }
};

class LGFX : public lgfx::LGFX_Device {
  Panel_MirrorX _panel;
  lgfx::Bus_SPI _bus;
  lgfx::Light_PWM _light;
  lgfx::Touch_XPT2046 _touch;

public:
  LGFX() {
    {
      auto cfg = _bus.config();
      cfg.spi_host = SPI2_HOST;
      cfg.spi_mode = 0;
      cfg.freq_write = 40000000;
      cfg.freq_read = 16000000;
      cfg.spi_3wire = false;
      cfg.use_lock = true;
      cfg.dma_channel = 1;
      cfg.pin_sclk = 14;
      cfg.pin_mosi = 13;
      cfg.pin_miso = 12;
      cfg.pin_dc = 2;
      _bus.config(cfg);
      _panel.setBus(&_bus);
    }
    {
      auto cfg = _panel.config();
      cfg.pin_cs = 15;
      cfg.pin_rst = -1;
      cfg.pin_busy = -1;
      cfg.panel_width = 240;
      cfg.panel_height = 320;
      cfg.offset_x = 0;
      cfg.offset_y = 0;
      cfg.offset_rotation = 0;
      cfg.dummy_read_pixel = 8;
      cfg.dummy_read_bits = 1;
      cfg.readable = true;
      cfg.invert = false;
      cfg.rgb_order = false;
      cfg.dlen_16bit = false;
      cfg.bus_shared = false;
      _panel.config(cfg);
    }
    {
      auto cfg = _light.config();
      cfg.pin_bl = 21;
      cfg.invert = false;
      cfg.freq = 44100;
      cfg.pwm_channel = 7;
      _light.config(cfg);
      _panel.setLight(&_light);
    }
    {
      auto cfg = _touch.config();
      cfg.spi_host = -1;
      cfg.bus_shared = false;
      cfg.freq = 1000000;
      cfg.pin_sclk = 25;
      cfg.pin_mosi = 32;
      cfg.pin_miso = 39;
      cfg.pin_cs = 33;
      cfg.pin_int = 36;
      cfg.offset_rotation = 0;
      cfg.x_min = 3700;
      cfg.x_max = 200;
      cfg.y_min = 240;
      cfg.y_max = 3800;
      _touch.config(cfg);
      _panel.setTouch(&_touch);
    }
    setPanel(&_panel);
  }
};

LGFX lcd;

struct Balance {
  bool ok;
  bool available;
  String currency;
  String total;
  String granted;
  String topped;
};

void showStatus(const String &msg, uint16_t color) {
  lcd.setTextDatum(top_center);
  lcd.setTextSize(1);
  lcd.setTextColor(color, TFT_BLACK);
  lcd.fillRect(0, 36, 240, 16, TFT_BLACK);
  lcd.drawString(msg, 120, 40);
}

bool apEnabled = false;
bool wifiOn = true;

void setWifiEnabled(bool on) {
  if (on) {
    WiFi.begin(WIFI_SSID, WIFI_PASS);
  } else {
    WiFi.disconnect(false);
  }
  wifiOn = on;
  Serial.printf("wifi %s\n", on ? "ON" : "OFF");
}

void connectWiFi() {
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_SSID, AP_PASS);
  apEnabled = true;
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.printf("AP: %s / %s -> %s\n", AP_SSID, AP_PASS, WiFi.softAPIP().toString().c_str());
  Serial.println("WiFi begin (non-blocking)");
}

void setHotspot(bool on) {
  if (on) {
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP(AP_SSID, AP_PASS);
    apEnabled = true;
  } else {
    WiFi.softAPdisconnect(true);
    apEnabled = false;
  }
}

Balance fetchBalance() {
  Balance b = {false, false, "", "", "", ""};
  if (WiFi.status() != WL_CONNECTED) return b;

  WiFiClientSecure client;
  client.setInsecure();
  client.setTimeout(4000);

  HTTPClient http;
  http.setTimeout(4000);
  if (!http.begin(client, "https://api.deepseek.com/user/balance")) {
    Serial.println("http.begin failed");
    return b;
  }
  http.addHeader("Accept", "application/json");
  http.addHeader("Authorization", String("Bearer ") + DEEPSEEK_KEY);

  int code = http.GET();
  Serial.print("HTTP code: ");
  Serial.println(code);
  if (code != HTTP_CODE_OK) {
    Serial.println(http.getString());
    http.end();
    return b;
  }

  String payload = http.getString();
  http.end();

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, payload);
  if (err) {
    Serial.print("JSON error: ");
    Serial.println(err.c_str());
    return b;
  }

  b.ok = true;
  b.available = doc["is_available"] | false;
  JsonArray arr = doc["balance_infos"].as<JsonArray>();
  if (!arr.isNull() && arr.size() > 0) {
    JsonObject o = arr[0];
    b.currency = o["currency"].as<String>();
    b.total = o["total_balance"].as<String>();
    b.granted = o["granted_balance"].as<String>();
    b.topped = o["topped_up_balance"].as<String>();
  }
  return b;
}

#define LOGO_X ((240 - DS_LOGO_W) / 2)
#define LOGO_Y 54

bool logoWhite = false;
bool gRefresh = false;
int musicPlayingFrom = 0;
bool screenOff = false;
bool prefsDirty = false;
int mp3LoopMode = 0;   // 0 off, 1 one, 2 all
int mp3TimerMin = 0;
uint32_t mp3TimerDeadline = 0;
bool mp3Chain = false;
bool mp3StopChain = false;
int mp3Nav = 0;
bool mp3TogglePause = false;
int mp3Step = 1;

// 当前播放队列：指向 playlist[] 或 musicPaths[]，用于显示“下一首”
const String *mp3Queue = nullptr;
int mp3QueueCount = 0;
int mp3QueuePos = -1;
bool mp3QueueIsMusic = false;
String mp3NextPath();

#define HIST_MAX 240
struct Sample {
  uint32_t t;
  float v;
};
Sample hist[HIST_MAX];
int histCount = 0;
int histHead = 0;

void histPush(uint32_t t, float v) {
  hist[histHead].t = t;
  hist[histHead].v = v;
  histHead = (histHead + 1) % HIST_MAX;
  if (histCount < HIST_MAX) histCount++;
}

bool histSpent(uint32_t windowSec, float current, float &spent) {
  if (histCount == 0) return false;
  uint32_t now = millis() / 1000;
  uint32_t cutoff = now > windowSec ? now - windowSec : 0;
  for (int i = 0; i < histCount; i++) {
    int idx = (histHead - histCount + i + HIST_MAX) % HIST_MAX;
    if (hist[idx].t >= cutoff) {
      spent = hist[idx].v - current;
      return true;
    }
  }
  return false;
}

void drawLogo() {
  lcd.pushImage(LOGO_X, LOGO_Y, DS_LOGO_W, DS_LOGO_H,
                logoWhite ? DS_LOGO_WHITE : DS_LOGO_BLUE);
}

void drawBackButton() {
  lcd.fillRoundRect(6, 8, 38, 28, 7, GH_CARD);
  lcd.setTextDatum(middle_center);
  lcd.setTextColor(GH_TEXT, GH_CARD);
  lcd.setTextSize(F_MAIN);
  lcd.drawString("<", 25, 22);
}

bool backHit(int32_t tx, int32_t ty) {
  return tx >= 6 && tx <= 44 && ty >= 8 && ty <= 36;
}

void drawStatusBar() {
}

void drawHeaderNoBack(const char *title) {
  lcd.setTextDatum(middle_left);
  lcd.setTextColor(GH_TEXT, GH_BG);
  lcd.setTextSize(F_MAIN);
  lcd.drawString(title, 12, 22);
  lcd.fillRect(0, 44, 240, 1, GH_BORDER);
  drawStatusBar();
}

void drawHeader(const char *title) {
  lcd.setTextDatum(middle_left);
  lcd.setTextColor(GH_TEXT, GH_BG);
  lcd.setTextSize(F_MAIN);
  lcd.drawString(title, 54, 22);
  lcd.fillRect(0, 44, 240, 1, GH_BORDER);
  drawBackButton();
  drawStatusBar();
}

void drawBalance(const Balance &b, const String &err, bool hasSpent, float spent) {
  lcd.fillScreen(GH_BG);
  drawLogo();
  drawHeader("DeepSeek");

  int y = 190;
  if (!b.ok) {
    lcd.setTextDatum(top_center);
    lcd.setTextColor(TFT_RED, GH_BG);
    lcd.setTextSize(F_MAIN);
    lcd.drawString("Load failed", 120, y);
    lcd.setTextSize(F_SMALL);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.drawString(err, 120, y + 30);
  } else {
    lcd.setTextDatum(middle_left);
    lcd.setTextSize(F_MAIN);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.drawString("Balance", 14, y);
    lcd.setTextDatum(middle_right);
    lcd.setTextColor(GH_BLUE, GH_BG);
    lcd.drawString(b.total + " " + b.currency, 226, y);
    lcd.fillRect(14, y + 16, 212, 1, GH_BORDER);

    lcd.setTextDatum(middle_left);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.drawString("Last 1h", 14, y + 36);
    lcd.setTextDatum(middle_right);
    char db[24];
    if (hasSpent) snprintf(db, sizeof(db), "%+.2f", -spent);
    else snprintf(db, sizeof(db), "--");
    lcd.setTextColor(hasSpent ? (spent > 0 ? TFT_ORANGE : GH_GREEN) : GH_MUTED, GH_BG);
    lcd.drawString(db, 226, y + 36);
    lcd.fillRect(14, y + 52, 212, 1, GH_BORDER);

    lcd.setTextDatum(middle_left);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.drawString("Status", 14, y + 72);
    lcd.setTextDatum(middle_right);
    lcd.setTextColor(b.available ? GH_GREEN : TFT_RED, GH_BG);
    lcd.drawString(b.available ? "available" : "unavailable", 226, y + 72);
  }

  lcd.setTextDatum(bottom_left);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_MUTED, GH_BG);
  lcd.drawString(WiFi.SSID() + " " + WiFi.RSSI() + "dBm", 12, 312);

  lcd.setTextDatum(bottom_right);
  char tbuf[16] = "--:--:--";
  struct tm ti;
  if (getLocalTime(&ti, 0)) strftime(tbuf, sizeof(tbuf), "%H:%M:%S", &ti);
  lcd.drawString(tbuf, 228, 312);
}

#define SD_CS 5
#define MEDIA_DIR BASE_DIR "/Media"
#define MP3POS_FILE BASE_DIR "/mp3pos.txt"
#define PLAYLIST_FILE BASE_DIR "/playlist.txt"
#define NOTE_FILE BASE_DIR "/note.txt"
#define GPIOCAP_FILE BASE_DIR "/gpio_cap.txt"
bool sdOk = false;

// 递归删除：文件直接删，目录先清空再 rmdir，返回删除条目数
int sdRemoveTree(const String &path) {
  int n = 0;
  File f = SD.open(path);
  if (!f) return 0;
  bool isDir = f.isDirectory();
  if (!isDir) {
    f.close();
    return SD.remove(path) ? 1 : 0;
  }
  while (true) {
    File e = f.openNextFile();
    if (!e) break;
    String child = path;
    if (!child.endsWith("/")) child += "/";
    child += e.name();
    bool childDir = e.isDirectory();
    e.close();
    if (childDir) n += sdRemoveTree(child);
    else if (SD.remove(child)) n++;
  }
  f.close();
  SD.rmdir(path);
  return n;
}
String curDir = "/";
bool newFolderMode = false;

struct FileEntry {
  String name;
  uint32_t size;
  bool isDir;
};
FileEntry files[24];
int fileCount = 0;
int newFolderIdx = -1;
int filePage = 0;
int rowY[24];
int rowH[24];

void scanSd() {
  fileCount = 0;
  while (curDir.length() > 1 && curDir.endsWith("/")) curDir = curDir.substring(0, curDir.length() - 1);
  if (curDir != "/") {
    files[fileCount].name = "..";
    files[fileCount].size = 0;
    files[fileCount].isDir = true;
    fileCount++;
  }
  File root = SD.open(curDir);
  if (!root || !root.isDirectory()) {
    if (root) root.close();
    return;
  }
  File f = root.openNextFile();
  while (f && fileCount < 24) {
    String n = f.name();
    int sl = n.lastIndexOf('/');
    if (sl >= 0) n = n.substring(sl + 1);
    if (n == "." || n == "..") {
      f.close();
      f = root.openNextFile();
      continue;
    }
    files[fileCount].name = n;
    files[fileCount].size = f.size();
    files[fileCount].isDir = f.isDirectory();
    fileCount++;
    f.close();
    f = root.openNextFile();
  }
  if (f) f.close();
  root.close();

  // 末尾追加一个“像普通文件”的新建文件夹入口
  newFolderIdx = fileCount;
  if (fileCount < 24) {
    files[fileCount].name = "New Folder";
    files[fileCount].size = 0;
    files[fileCount].isDir = false;
    fileCount++;
  }

  Serial.print("SD files: ");
  Serial.println(fileCount);
}

String joinDir(const String &dir, const String &name) {
  String d = dir;
  if (!d.endsWith("/")) d += "/";
  return d + name;
}

String baseName(const String &path) {
  int sl = path.lastIndexOf('/');
  return (sl >= 0) ? path.substring(sl + 1) : path;
}

static void moveFileIf(const char *from, const char *to) {
  if (!SD.exists(from) || SD.exists(to)) return;
  if (SD.rename(from, to)) return;
  File s = SD.open(from, FILE_READ);
  if (!s) return;
  File d = SD.open(to, FILE_WRITE);
  if (!d) { s.close(); return; }
  uint8_t buf[512];
  while (s.available()) {
    size_t r = s.read(buf, sizeof(buf));
    if (!r) break;
    d.write(buf, r);
  }
  d.close();
  s.close();
  SD.remove(from);
}

static void moveDirIf(const char *from, const char *to) {
  if (!SD.exists(from) || strcmp(from, to) == 0) return;
  if (!SD.exists(to)) {
    if (SD.rename(from, to)) return;
    SD.mkdir(to);
  }
  File d = SD.open(from);
  if (!d) return;
  File f = d.openNextFile();
  while (f) {
    if (!f.isDirectory()) {
      String n = f.name();
      int sl = n.lastIndexOf('/');
      if (sl >= 0) n = n.substring(sl + 1);
      String from2 = String(from) + "/" + n;
      String to2 = String(to) + "/" + n;
      f.close();
      moveFileIf(from2.c_str(), to2.c_str());
    } else {
      f.close();
    }
    f = d.openNextFile();
  }
  d.close();
  SD.rmdir(from);
}

void migrateData() {
  if (!SD.exists(BASE_DIR)) SD.mkdir(BASE_DIR);
  moveFileIf("/words.txt", WORDS_FILE);
  moveFileIf("/playlist.txt", PLAYLIST_FILE);
  moveFileIf("/mp3pos.txt", MP3POS_FILE);
  moveFileIf("/note.txt", NOTE_FILE);
  moveFileIf("/gpio_cap.txt", GPIOCAP_FILE);
  moveDirIf("/Media", MEDIA_DIR);
  moveDirIf("/words", WORDS_DIR);
}

void initSd(bool quiet = false) {
  if (!SD.begin(SD_CS)) {
    if (!quiet) Serial.println("SD init FAILED");
    sdOk = false;
    return;
  }
  sdOk = true;
  if (!quiet) Serial.println("SD init OK");
  if (!SD.exists(BASE_DIR)) SD.mkdir(BASE_DIR);
  migrateData();
  if (!SD.exists(MEDIA_DIR)) SD.mkdir(MEDIA_DIR);
  if (!SD.exists(WORDS_DIR)) SD.mkdir(WORDS_DIR);
  scanSd();
}

bool isVideo(const String &n) {
#if ENABLE_VIDEO
  String t = n;
  t.toLowerCase();
  return t.endsWith(".mjpg") || t.endsWith(".mjp");
#else
  (void)n;
  return false;
#endif
}

bool isAudio(const String &n) {
  String t = n;
  t.toLowerCase();
  return t.endsWith(".mp3") || t.endsWith(".wav");
}

bool isText(const String &n) {
  String t = n;
  t.toLowerCase();
  return t.endsWith(".txt");
}

bool isEpub(const String &n) {
  String t = n;
  t.toLowerCase();
  return t.endsWith(".epub");
}

bool isBook(const String &n) {
  String t = n;
  t.toLowerCase();
  return t.endsWith(".txt") || t.endsWith(".htm") || t.endsWith(".html") ||
         t.endsWith(".xhtml") || t.endsWith(".fb2") || t.endsWith(".epub");
}

bool isImage(const String &n) {
  String t = n;
  t.toLowerCase();
  return t.endsWith(".jpg") || t.endsWith(".jpeg");
}

bool isPlayable(const String &n) {
  return isVideo(n) || isAudio(n);
}

#define POS_MAX 20
String posNames[POS_MAX];
uint32_t posMs[POS_MAX];
int posCount = 0;

void loadPos() {
  posCount = 0;
  if (!sdOk) return;
  File f = SD.open(MP3POS_FILE, FILE_READ);
  if (!f) return;
  while (f.available() && posCount < POS_MAX) {
    String line = f.readStringUntil('\n');
    line.trim();
    int tab = line.indexOf('\t');
    if (tab > 0) {
      posNames[posCount] = line.substring(0, tab);
      posMs[posCount] = (uint32_t)line.substring(tab + 1).toInt();
      posCount++;
    }
  }
  f.close();
  Serial.print("mp3 pos entries: ");
  Serial.println(posCount);
}

void savePos() {
  if (!sdOk) return;
  File f = SD.open(MP3POS_FILE, FILE_WRITE);
  if (!f) return;
  for (int i = 0; i < posCount; i++) {
    f.print(posNames[i]);
    f.print('\t');
    f.println(posMs[i]);
  }
  f.close();
}

uint32_t getPos(const String &name) {
  for (int i = 0; i < posCount; i++) if (posNames[i] == name) return posMs[i];
  return 0;
}

void setPos(const String &name, uint32_t ms) {
  for (int i = 0; i < posCount; i++) if (posNames[i] == name) { posMs[i] = ms; return; }
  if (posCount < POS_MAX) {
    posNames[posCount] = name;
    posMs[posCount] = ms;
    posCount++;
  }
}

// 删除文件时同步删除 /mp3pos.txt 中的进度记录
void removePos(const String &name) {
  int j = 0;
  for (int i = 0; i < posCount; i++) {
    if (posNames[i] != name) {
      posNames[j] = posNames[i];
      posMs[j] = posMs[i];
      j++;
    }
  }
  if (j != posCount) {
    posCount = j;
    savePos();
  }
}

#define CARD_H 42
#define CARD_GAP 4

void drawMediaCard(int y, const String &name, int kind, uint32_t size) {
  lcd.fillRoundRect(8, y, 224, CARD_H, 8, GH_CARD);
  lcd.drawRoundRect(8, y, 224, CARD_H, 8, GH_BORDER);
  int cx = 28, cy = y + CARD_H / 2;
  lcd.fillCircle(cx, cy, 14, GH_BLUE);
  if (kind == 0) {
    lcd.fillRect(cx - 9, cy - 4, 18, 10, GH_BG);
    lcd.fillRect(cx - 11, cy - 7, 9, 5, GH_BG);
  } else if (kind == 1) {
    lcd.fillCircle(cx - 3, cy + 4, 5, GH_BG);
    lcd.fillRect(cx + 1, cy - 10, 3, 15, GH_BG);
    lcd.fillRect(cx + 1, cy - 10, 9, 3, GH_BG);
  } else if (kind == 3) {
    lcd.fillRect(cx - 6, cy - 7, 12, 3, GH_BG);
    lcd.fillRect(cx - 6, cy - 1, 9, 3, GH_BG);
    lcd.fillRect(cx - 6, cy + 5, 11, 3, GH_BG);
  } else {
    lcd.fillTriangle(cx - 5, cy - 8, cx - 5, cy + 8, cx + 8, cy, GH_BG);
  }
  String nm = cutUtf8(name, 10);
  lcd.setTextDatum(middle_left);
  lcd.setTextColor(GH_TEXT, GH_CARD);
  lcd.setFont(&fonts::efontCN_16);
  lcd.setTextSize(1);
  lcd.drawString(nm, 50, y + 14);
  lcd.setFont(&fonts::Font0);
  lcd.setTextSize(F_SMALL);
  char sz[24];
  if (kind == 0) snprintf(sz, sizeof(sz), "folder");
  else if (kind == 3) snprintf(sz, sizeof(sz), "txt");
  else snprintf(sz, sizeof(sz), "%u KB", (unsigned)(size / 1024));
  lcd.setTextColor(GH_MUTED, GH_CARD);
  lcd.drawString(sz, 50, y + 30);
}

int fileKind(bool isDir, const String &name) {
  if (isDir) return 0;
  if (isAudio(name)) return 1;
  if (isVideo(name)) return 2;
  if (isText(name)) return 3;
  if (isBook(name)) return 3;
  if (isImage(name)) return 5;
  return 4;
}

#define FILE_ROWS 5
#define FROW_H 34
#define FROW_PITCH 38
#define FROW_TOP 80
bool fileSelMode = false;
bool selItem[24];
String clipPath = "";
bool clipCut = false;

String cutUtf8(const String &s, int maxChars) {
  int n = 0, i = 0;
  long L = (long)s.length();
  while (i < L && n < maxChars) {
    unsigned char c = (unsigned char)s[i];
    int adv = (c < 0x80) ? 1 : ((c >> 5) == 6 ? 2 : ((c >> 4) == 14 ? 3 : 4));
    i += adv; n++;
  }
  if (i < L) return s.substring(0, i) + "~";
  return s;
}

void drawFileCard(int y, int idx, const String &name, int kind, uint32_t size) {
  bool sel = fileSelMode && idx >= 0 && idx < 24 && selItem[idx];
  bool isNew = (idx == newFolderIdx);
  uint16_t bgc = sel ? GH_BLUE : GH_CARD;
  lcd.fillRoundRect(8, y, 224, FROW_H, 8, bgc);
  lcd.drawRoundRect(8, y, 224, FROW_H, 8, GH_BORDER);
  int cx = 25, cy = y + FROW_H / 2;
  if (fileSelMode) {
    lcd.drawCircle(cx, cy, 9, GH_BG);
    if (sel) lcd.fillCircle(cx, cy, 5, GH_BG);
  } else {
    lcd.fillCircle(cx, cy, 12, isNew ? GH_GREEN : GH_BLUE);
    if (isNew) {
      lcd.fillRect(cx - 7, cy - 2, 14, 4, GH_BG);
      lcd.fillRect(cx - 2, cy - 7, 4, 14, GH_BG);
    } else if (kind == 0) {
      lcd.fillRect(cx - 9, cy - 7, 8, 4, GH_BG);
      lcd.fillRect(cx - 9, cy - 4, 18, 11, GH_BG);
    } else if (kind == 1) {
      lcd.fillCircle(cx - 4, cy + 4, 4, GH_BG);
      lcd.fillCircle(cx + 5, cy + 2, 3, GH_BG);
      lcd.fillRect(cx - 1, cy - 9, 3, 14, GH_BG);
      lcd.fillRect(cx + 7, cy - 11, 3, 14, GH_BG);
      lcd.fillRect(cx - 1, cy - 11, 11, 3, GH_BG);
    } else if (kind == 2) {
      lcd.drawRoundRect(cx - 9, cy - 7, 18, 14, 3, GH_BG);
      lcd.fillTriangle(cx - 3, cy - 5, cx - 3, cy + 5, cx + 5, cy, GH_BG);
    } else if (kind == 5) {
      lcd.drawRect(cx - 8, cy - 7, 16, 14, GH_BG);
      lcd.fillTriangle(cx - 7, cy + 6, cx - 1, cy - 2, cx + 4, cy + 6, GH_BG);
      lcd.fillCircle(cx + 4, cy - 3, 2, GH_BG);
    } else {
      lcd.drawRect(cx - 6, cy - 8, 12, 16, GH_BG);
      lcd.fillTriangle(cx + 2, cy - 8, cx + 6, cy - 4, cx + 2, cy - 4, GH_BG);
      lcd.fillRect(cx - 4, cy - 2, 8, 2, GH_BG);
      lcd.fillRect(cx - 4, cy + 2, 6, 2, GH_BG);
    }
  }
  String nm = cutUtf8(name, 10);
  lcd.setTextDatum(middle_left);
  lcd.setTextColor(sel ? GH_BG : GH_TEXT, bgc);
  lcd.setFont(&fonts::efontCN_16);
  lcd.setTextSize(1);
  lcd.drawString(nm, 42, cy);
  lcd.setFont(&fonts::Font0);
  lcd.setTextSize(F_SMALL);
  char sz[16];
  if (isNew) snprintf(sz, sizeof(sz), "new");
  else if (kind == 0) snprintf(sz, sizeof(sz), "dir");
  else snprintf(sz, sizeof(sz), "%uK", (unsigned)(size / 1024));
  lcd.setTextDatum(middle_right);
  lcd.setTextColor(sel ? GH_BG : GH_MUTED, bgc);
  lcd.drawString(sz, 226, cy);
}

void drawFilesPage() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);

  lcd.setTextDatum(middle_left);
  lcd.setTextColor(GH_TEXT, GH_BG);
  lcd.setTextSize(F_MAIN);
  lcd.drawString("SD Files", 52, 22);
  lcd.fillRect(0, 44, 240, 1, GH_BORDER);
  drawBackButton();

  lcd.fillRoundRect(150, 5, 84, 34, 8, fileSelMode ? GH_GREEN : GH_BLUE);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(GH_BG, fileSelMode ? GH_GREEN : GH_BLUE);
  lcd.drawString(fileSelMode ? "Done" : "Select", 192, 22);

  if (fileSelMode) {
    lcd.fillRoundRect(6, 44, 74, 32, 6, GH_CARD);
    lcd.fillRoundRect(84, 44, 74, 32, 6, GH_CARD);
    lcd.fillRoundRect(162, 44, 74, 32, 6, TFT_RED);
    lcd.setTextDatum(middle_center);
    lcd.setTextSize(F_MAIN);
    lcd.setTextColor(GH_TEXT, GH_CARD);
    lcd.drawString("All", 43, 60);
    lcd.drawString("Inv", 121, 60);
    lcd.setTextColor(TFT_WHITE, TFT_RED);
    lcd.drawString("Del", 199, 60);
  } else if (clipPath.length() > 0) {
    lcd.fillRoundRect(8, 44, 96, 32, 6, GH_CARD);
    lcd.setTextDatum(middle_center);
    lcd.setTextSize(F_MAIN);
    lcd.setTextColor(GH_GREEN, GH_CARD);
    lcd.drawString("Paste", 56, 60);
  }

  if (!fileSelMode && clipPath.length() == 0) {
    lcd.fillRoundRect(8, 46, 96, 30, 6, GH_CARD);
    lcd.setTextDatum(middle_center);
    lcd.setTextSize(F_SMALL);
    lcd.setTextColor(sdOk ? GH_BLUE : TFT_RED, GH_CARD);
    lcd.drawString(sdOk ? "Refresh SD" : "Retry SD", 56, 61);
  }

  int visible = fileCount;
  if (fileSelMode && newFolderIdx >= 0 && newFolderIdx < fileCount) visible--;

  if (!sdOk) {
    lcd.setTextDatum(top_left);
    lcd.setTextColor(TFT_RED, GH_BG);
    lcd.setTextSize(F_SMALL);
    lcd.drawString("SD init failed", 12, 88);
  } else if (visible == 0) {
    lcd.setTextDatum(top_left);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.setTextSize(F_SMALL);
    lcd.drawString("(empty)", 12, 88);
  } else {
    int pages = (visible + FILE_ROWS - 1) / FILE_ROWS;
    if (pages < 1) pages = 1;
    if (filePage >= pages) filePage = pages - 1;
    for (int r = 0; r < FILE_ROWS; r++) {
      int idx = filePage * FILE_ROWS + r;
      if (idx >= visible) break;
      int y = FROW_TOP + r * FROW_PITCH;
      drawFileCard(y, idx, files[idx].name, fileKind(files[idx].isDir, files[idx].name), files[idx].size);
    }
    drawPageArrows(filePage, pages);
  }

  lcd.setTextDatum(bottom_center);
  lcd.setTextColor(GH_MUTED, GH_BG);
  lcd.setTextSize(F_SMALL);
  lcd.drawString("tap to open / hold for menu", 120, 316);
}

int fileIndexAt(int32_t ty) {
  if (ty < FROW_TOP) return -1;
  int r = (ty - FROW_TOP) / FROW_PITCH;
  if (r < 0 || r >= FILE_ROWS) return -1;
  return filePage * FILE_ROWS + r;
}

String txtTitle = "";
String txtLines[300];
int txtLineCount = 0;
int txtPage = 0;
int txtTop = 0;
#define TXT_COLS 15
#define TXT_ROWS 13

void drawTxtPage() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("");
  lcd.setFont(&fonts::efontCN_16);
  lcd.setTextDatum(middle_left);
  lcd.setTextColor(GH_TEXT, GH_BG);
  lcd.setTextSize(1);
  lcd.drawString(cutUtf8(txtTitle, 10), 54, 22);

  lcd.setFont(&fonts::efontCN_16);
  lcd.setTextDatum(top_left);
  lcd.setTextColor(GH_TEXT, GH_BG);
  int maxTop = txtLineCount - TXT_ROWS;
  if (maxTop < 0) maxTop = 0;
  if (txtTop > maxTop) txtTop = maxTop;
  if (txtTop < 0) txtTop = 0;
  int y = 54;
  for (int i = 0; i < TXT_ROWS; i++) {
    int li = txtTop + i;
    if (li >= txtLineCount) break;
    lcd.drawString(txtLines[li], 6, y);
    y += 17;
  }
  lcd.setFont(&fonts::Font0);

  int py = 284, h = 32;
  lcd.fillRoundRect(6, py, 52, h, 6, txtTop > 0 ? GH_CARD : GH_BG);
  lcd.fillRoundRect(64, py, 40, h, 6, txtTop > 0 ? GH_CARD : GH_BG);
  lcd.fillRoundRect(136, py, 40, h, 6, txtTop < maxTop ? GH_CARD : GH_BG);
  lcd.fillRoundRect(182, py, 56, h, 6, txtTop < maxTop ? GH_CARD : GH_BG);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(GH_TEXT, GH_CARD);
  lcd.drawString("<", 32, py + 16);
  lcd.drawString("^", 84, py + 16);
  lcd.drawString("v", 156, py + 16);
  lcd.drawString(">", 210, py + 16);
  int pages = (txtLineCount + TXT_ROWS - 1) / TXT_ROWS;
  if (pages < 1) pages = 1;
  int pg = txtTop / TXT_ROWS + 1;
  if (pg > pages) pg = pages;
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_MUTED, GH_BG);
  char pb[12];
  snprintf(pb, sizeof(pb), "%d/%d", pg, pages);
  lcd.drawString(pb, 120, py + 16);
}

void openTxt(const String &path) {
  txtTitle = path;
  int slash = path.lastIndexOf('/');
  if (slash >= 0) txtTitle = path.substring(slash + 1);
  txtLineCount = 0;
  txtPage = 0;
  txtTop = 0;
  File f = SD.open(path, FILE_READ);
  if (!f) {
    txtLines[txtLineCount++] = "(open failed)";
  } else {
    if (f.available() >= 3) {
      uint8_t b0 = f.read(), b1 = f.read(), b2 = f.read();
      if (!(b0 == 0xEF && b1 == 0xBB && b2 == 0xBF)) f.seek(0);
    }
    String cur = "";
    int total = 0;
    int chars = 0;
    while (f.available() && total < 8000 && txtLineCount < 300) {
      int ci = f.read();
      if (ci < 0) break;
      total++;
      unsigned char uc = (unsigned char)ci;
      char c = (char)ci;
      if (c == '\r') continue;
      if (c == '\n') { txtLines[txtLineCount++] = cur; cur = ""; chars = 0; continue; }
      if (uc < 0x20 && c != '\t') continue;
      bool lead = ((uc & 0xC0) != 0x80);
      if (lead && chars >= TXT_COLS) { txtLines[txtLineCount++] = cur; cur = ""; chars = 0; }
      cur += c;
      if (lead) chars++;
      if (txtLineCount >= 300) break;
    }
    if (txtLineCount < 300 && cur.length()) txtLines[txtLineCount++] = cur;
    f.close();
    if (txtLineCount == 0) txtLines[txtLineCount++] = "(empty)";
  }
  page = PAGE_TXT;
  drawTxtPage();
}

// ---------- e-book reading (txt / html / fb2 / epub) ----------
String bookLine = "";
int bookLineChars = 0;

void bookReset() {
  txtLineCount = 0;
  txtPage = 0;
  txtTop = 0;
  bookLine = "";
  bookLineChars = 0;
}

void bookFlushLine() {
  if (txtLineCount < 300) txtLines[txtLineCount++] = bookLine;
  bookLine = "";
  bookLineChars = 0;
}

void bookFeed(char c) {
  if (txtLineCount >= 300) return;
  if (c == '\r') return;
  if (c == '\n') { if (bookLine.length() > 0) bookFlushLine(); return; }
  unsigned char uc = (unsigned char)c;
  if (uc < 0x20 && c != '\t') return;
  bool lead = ((uc & 0xC0) != 0x80);
  if (lead && bookLineChars >= TXT_COLS) bookFlushLine();
  bookLine += c;
  if (lead) bookLineChars++;
}

void bookFeedStr(const char *s) { while (*s) bookFeed(*s++); }

int gbkToUni(int b1, int b2) {
  if (b1 < 0xA1 || b1 > 0xF7 || b2 < 0xA1 || b2 > 0xFE) return 0;
  return GB2312TBL[(b1 - 0xA1) * 94 + (b2 - 0xA1)];
}

int utf8enc(int u, char *out) {
  if (u < 0x80) { out[0] = (char)u; return 1; }
  if (u < 0x800) { out[0] = 0xC0 | (u >> 6); out[1] = 0x80 | (u & 0x3F); return 2; }
  out[0] = 0xE0 | (u >> 12); out[1] = 0x80 | ((u >> 6) & 0x3F); out[2] = 0x80 | (u & 0x3F);
  return 3;
}

void bookFeedUni(int u) {
  if (u <= 0) return;
  char b[4];
  int n = utf8enc(u, b);
  for (int i = 0; i < n; i++) bookFeed(b[i]);
}

bool validUtf8(const uint8_t *b, int n) {
  int i = 0;
  while (i < n) {
    uint8_t c = b[i];
    if (c < 0x80) { i++; continue; }
    int extra;
    if ((c & 0xE0) == 0xC0) extra = 1;
    else if ((c & 0xF0) == 0xE0) extra = 2;
    else if ((c & 0xF8) == 0xF0) extra = 3;
    else return false;
    if (i + extra >= n) return true;
    for (int k = 1; k <= extra; k++) if ((b[i + k] & 0xC0) != 0x80) return false;
    i += extra + 1;
  }
  return true;
}

bool fileIsGbk(File &f) {
  uint8_t buf[256];
  f.seek(0);
  int n = f.read(buf, 256);
  f.seek(0);
  if (n <= 0) return false;
  return !validUtf8(buf, n);
}

int gbkLeadT = -1, gbkLeadH = -1;

void txtByte(uint8_t b, bool gbk) {
  if (!gbk) { bookFeed((char)b); return; }
  if (gbkLeadT >= 0) { int u = gbkToUni(gbkLeadT, b); gbkLeadT = -1; if (u) bookFeedUni(u); return; }
  if (b >= 0x81 && b <= 0xFE) { gbkLeadT = b; return; }
  bookFeed((char)b);
}

void htmlByte(uint8_t b, bool gbk) {
  if (!gbk) { feedHtmlChar((char)b); return; }
  if (gbkLeadH >= 0) {
    int u = gbkToUni(gbkLeadH, b);
    gbkLeadH = -1;
    if (u) { char t[4]; int n = utf8enc(u, t); for (int i = 0; i < n; i++) feedHtmlChar(t[i]); }
    return;
  }
  if (b >= 0x81 && b <= 0xFE) { gbkLeadH = b; return; }
  feedHtmlChar((char)b);
}

void bookEntity(const String &e) {
  if (e == "amp") bookFeed('&');
  else if (e == "lt") bookFeed('<');
  else if (e == "gt") bookFeed('>');
  else if (e == "quot") bookFeed('"');
  else if (e == "apos") bookFeed('\'');
  else if (e == "nbsp") bookFeed(' ');
  else if (e.length() > 1 && e[0] == '#') {
    long code = (e[1] == 'x' || e[1] == 'X') ? strtol(e.c_str() + 2, NULL, 16) : strtol(e.c_str() + 1, NULL, 10);
    if (code > 0 && code < 128) bookFeed((char)code);
    else if (code > 0) {
      char b[4]; int n = 0;
      if (code < 0x800) { b[n++] = 0xC0 | (code >> 6); b[n++] = 0x80 | (code & 0x3F); }
      else if (code < 0x10000) { b[n++] = 0xE0 | (code >> 12); b[n++] = 0x80 | ((code >> 6) & 0x3F); b[n++] = 0x80 | (code & 0x3F); }
      else { b[n++] = 0xF0 | (code >> 18); b[n++] = 0x80 | ((code >> 12) & 0x3F); b[n++] = 0x80 | ((code >> 6) & 0x3F); b[n++] = 0x80 | (code & 0x3F); }
      for (int i = 0; i < n; i++) bookFeed(b[i]);
    }
  } else { bookFeed('&'); bookFeedStr(e.c_str()); bookFeed(';'); }
}

bool htmlInTag = false, htmlInEnt = false, htmlSkip = false;
String htmlEnt = "", htmlTag = "";

void feedHtmlChar(char c) {
  if (htmlInEnt) {
    if (c == ';') { bookEntity(htmlEnt); htmlInEnt = false; htmlEnt = ""; return; }
    if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '#') { htmlEnt += c; return; }
    bookFeed('&'); bookFeedStr(htmlEnt.c_str()); htmlEnt = ""; htmlInEnt = false;
    feedHtmlChar(c);
    return;
  }
  if (htmlInTag) {
    if (c == '>') {
      htmlInTag = false;
      if (htmlTag == "/script" || htmlTag == "/style") htmlSkip = false;
      htmlTag = "";
      return;
    }
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
      if (!htmlSkip && (htmlTag == "script" || htmlTag == "style")) htmlSkip = true;
      return;
    }
    htmlTag += (char)tolower(c);
    return;
  }
  if (c == '<') { htmlInTag = true; htmlTag = ""; return; }
  if (c == '&') { htmlInEnt = true; htmlEnt = ""; return; }
  if (htmlSkip) return;
  bookFeed(c);
}

void openHtmlBook(const String &path) {
  File f = SD.open(path, FILE_READ);
  if (!f) return;
  bool gbk = fileIsGbk(f);
  if (f.available() >= 3) {
    uint8_t b0 = f.read(), b1 = f.read(), b2 = f.read();
    if (!(b0 == 0xEF && b1 == 0xBB && b2 == 0xBF)) f.seek(0);
  }
  htmlInTag = htmlInEnt = htmlSkip = false; htmlEnt = ""; htmlTag = "";
  gbkLeadH = -1;
  int total = 0;
  while (f.available() && total < 80000 && txtLineCount < 300) {
    int ci = f.read();
    if (ci < 0) break;
    total++;
    htmlByte((uint8_t)ci, gbk);
  }
  f.close();
  bookFlushLine();
}

uint32_t zU32(File &f) { uint8_t b[4]; f.read(b, 4); return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24); }
uint16_t zU16(File &f) { uint8_t b[2]; f.read(b, 2); return (uint16_t)b[0] | ((uint16_t)b[1] << 8); }

bool zipFind(File &f, const String &name, uint32_t &lho, uint16_t &method, uint32_t &csize, uint32_t &usize) {
  uint32_t sz = f.size();
  if (sz < 22) return false;
  uint32_t scan = sz > 66000 ? 66000 : sz;
  uint8_t *buf = (uint8_t *)malloc(scan);
  if (!buf) return false;
  f.seek(sz - scan);
  f.read(buf, scan);
  int eocd = -1;
  for (int i = (int)scan - 22; i >= 0; i--) {
    if (buf[i] == 0x50 && buf[i + 1] == 0x4b && buf[i + 2] == 0x05 && buf[i + 3] == 0x06) { eocd = i; break; }
  }
  if (eocd < 0) { free(buf); return false; }
  uint16_t nEnt = buf[eocd + 10] | (buf[eocd + 11] << 8);
  uint32_t cdOff = (uint32_t)buf[eocd + 16] | ((uint32_t)buf[eocd + 17] << 8) | ((uint32_t)buf[eocd + 18] << 16) | ((uint32_t)buf[eocd + 19] << 24);
  free(buf);
  f.seek(cdOff);
  for (int e = 0; e < nEnt; e++) {
    if (zU32(f) != 0x02014b50) break;
    uint16_t methodE = zU16(f);
    zU16(f); zU16(f); zU16(f);
    uint32_t cszE = zU32(f);
    uint32_t uszE = zU32(f);
    uint16_t nlen = zU16(f);
    uint16_t elen = zU16(f);
    uint16_t clen = zU16(f);
    zU16(f); zU16(f); zU32(f);
    uint32_t lhoE = zU32(f);
    char nm[300];
    int rl = nlen < 299 ? nlen : 299;
    f.read((uint8_t *)nm, rl); nm[rl] = 0;
    for (int k = rl; k < nlen; k++) f.read();
    for (int k = 0; k < elen + clen; k++) f.read();
    if (name == nm) { lho = lhoE; method = methodE; csize = cszE; usize = uszE; return true; }
  }
  return false;
}

int zipExtract(File &f, const String &name, uint8_t *out, uint32_t outCap) {
  uint32_t lho; uint16_t method; uint32_t csize, usize;
  if (!zipFind(f, name, lho, method, csize, usize)) return 0;
  if (csize > 300000 || usize > outCap) return 0;
  f.seek(lho + 26);
  uint16_t nlen = zU16(f);
  uint16_t elen = zU16(f);
  f.seek(lho + 30 + nlen + elen);
  uint8_t *cb = (uint8_t *)malloc(csize);
  if (!cb) return 0;
  f.read(cb, csize);
  int rd = 0;
  if (method == 0) {
    uint32_t n = csize < outCap ? csize : outCap;
    memcpy(out, cb, n);
    rd = (int)n;
  } else if (method == 8) {
    size_t r = tinfl_decompress_mem_to_mem(out, outCap, cb, csize, 0);
    rd = (r == TINFL_DECOMPRESS_MEM_TO_MEM_FAILED) ? 0 : (int)r;
  }
  free(cb);
  if (rd > 0 && (uint32_t)rd < outCap) out[rd] = 0;
  return rd;
}

void openEpubBook(const String &path) {
  File f = SD.open(path, FILE_READ);
  if (!f) return;
  uint8_t *out = (uint8_t *)malloc(60000);
  if (!out) { f.close(); return; }

  String opfPath = "";
  int n = zipExtract(f, "META-INF/container.xml", out, 60000);
  if (n > 0) {
    String s((char *)out);
    int i = s.indexOf("full-path=");
    if (i >= 0) {
      int q = s.indexOf('"', i);
      int q2 = s.indexOf('"', q + 1);
      if (q >= 0 && q2 > q) opfPath = s.substring(q + 1, q2);
    }
  }
  if (opfPath.length() == 0) { free(out); f.close(); return; }
  String baseDir = "";
  int sl = opfPath.lastIndexOf('/');
  if (sl >= 0) baseDir = opfPath.substring(0, sl + 1);

  n = zipExtract(f, opfPath, out, 60000);
  if (n <= 0) { free(out); f.close(); return; }
  String opf((char *)out);

  static String mid[80], mhref[80];
  int mcnt = 0;
  int p = 0;
  while (mcnt < 80) {
    int it = opf.indexOf("<item", p);
    if (it < 0) break;
    int end = opf.indexOf('>', it);
    if (end < 0) break;
    String tag = opf.substring(it, end);
    p = end + 1;
    if (tag.indexOf("xhtml") < 0) continue;
    int idp = tag.indexOf("id=");
    int hp = tag.indexOf("href=");
    if (idp < 0 || hp < 0) continue;
    int q = tag.indexOf('"', idp), q2 = tag.indexOf('"', q + 1);
    int hq = tag.indexOf('"', hp), hq2 = tag.indexOf('"', hq + 1);
    if (q < 0 || hq < 0) continue;
    mid[mcnt] = tag.substring(q + 1, q2);
    mhref[mcnt] = tag.substring(hq + 1, hq2);
    mcnt++;
  }

  int sp = opf.indexOf("<spine");
  if (sp >= 0) {
    int spp = opf.indexOf('>', sp);
    int spe = opf.indexOf("</spine>", spp);
    if (spe < 0) spe = opf.length();
    int pp = spp;
    while (pp < spe && txtLineCount < 300) {
      int ir = opf.indexOf("<itemref", pp);
      if (ir < 0 || ir > spe) break;
      int ie = opf.indexOf('>', ir);
      if (ie < 0) break;
      String tag = opf.substring(ir, ie);
      pp = ie + 1;
      int rp = tag.indexOf("idref=");
      if (rp < 0) continue;
      int q = tag.indexOf('"', rp), q2 = tag.indexOf('"', q + 1);
      if (q < 0) continue;
      String idref = tag.substring(q + 1, q2);
      String href = "";
      for (int k = 0; k < mcnt; k++) if (mid[k] == idref) { href = mhref[k]; break; }
      if (href.length() == 0) continue;
      href.replace("%20", " ");
      String full = baseDir + href;
      int rn = zipExtract(f, full, out, 60000);
      if (rn <= 0) continue;
      htmlInTag = htmlInEnt = htmlSkip = false; htmlEnt = ""; htmlTag = "";
      for (int k = 0; k < rn; k++) feedHtmlChar((char)out[k]);
      if (bookLine.length() > 0) bookFlushLine();
    }
  }
  free(out);
  f.close();
}

void openEbook(const String &path) {
  txtTitle = path;
  int sl = path.lastIndexOf('/');
  if (sl >= 0) txtTitle = path.substring(sl + 1);
  bookReset();
  if (isEpub(path)) {
    openEpubBook(path);
  } else if (isText(path)) {
    File f = SD.open(path, FILE_READ);
    if (f) {
      bool gbk = fileIsGbk(f);
      if (f.available() >= 3) {
        uint8_t b0 = f.read(), b1 = f.read(), b2 = f.read();
        if (!(b0 == 0xEF && b1 == 0xBB && b2 == 0xBF)) f.seek(0);
      }
      gbkLeadT = -1;
      int total = 0;
      while (f.available() && total < 8000 && txtLineCount < 300) {
        int ci = f.read();
        if (ci < 0) break;
        total++;
        txtByte((uint8_t)ci, gbk);
      }
      f.close();
      bookFlushLine();
    }
  } else {
    openHtmlBook(path);
  }
  if (txtLineCount == 0) txtLines[txtLineCount++] = "(empty)";
  page = PAGE_TXT;
  drawTxtPage();
}

void openFile(int idx) {
  if (idx < 0 || idx >= fileCount) return;
  if (idx == newFolderIdx) { startNewFolder(); return; }
  if (files[idx].isDir) {
    if (files[idx].name == "..") {      String d = curDir;
      while (d.length() > 1 && d.endsWith("/")) d = d.substring(0, d.length() - 1);
      int sl = d.lastIndexOf('/');
      curDir = (sl > 0) ? d.substring(0, sl) : "/";
    } else {
      curDir = joinDir(curDir, files[idx].name);
    }
    fileSelMode = false;
    filePage = 0;
    scanSd();
    drawFilesPage();
    return;
  }
  String path = joinDir(curDir, files[idx].name);
  String low = files[idx].name; low.toLowerCase();
  if (low.endsWith(".txt")) {
    File tf = SD.open(path, FILE_READ);
    size_t tsz = tf ? tf.size() : 0;
    if (tf) tf.close();
    if (tsz <= 400) loadNote(path);   // 小 txt 进编辑器
    else openEbook(path);             // 大文件仍用阅读器
  } else if (isBook(files[idx].name)) {
    openEbook(path);
  } else if (isImage(files[idx].name)) {
    showImage(path);
  } else if (isVideo(files[idx].name)) {
    sdFile(path);
  } else if (isAudio(files[idx].name)) {
    mp3File(path);
  } else {
    Serial.println("unsupported: " + files[idx].name);
    lcd.setTextDatum(bottom_center);
    lcd.setTextColor(TFT_RED, GH_BG);
    lcd.setTextSize(F_SMALL);
    lcd.drawString("not playable / readable", 120, 306);
    delay(900);
    drawFilesPage();
  }
}

int jpegDraw(JPEGDRAW *pDraw) {
  lcd.pushImage(pDraw->x, pDraw->y, pDraw->iWidth, pDraw->iHeight, (uint16_t *)pDraw->pPixels);
  return 1;
}

void showImage(const String &path) {
  File f = SD.open(path, FILE_READ);
  if (!f) { Serial.println("img open failed"); return; }
  size_t sz = f.size();
  if (sz == 0 || sz > 500000) {
    f.close();
    Serial.println("img size unsupported");
    return;
  }
  uint8_t *buf = (uint8_t *)malloc(sz);
  if (!buf) { f.close(); Serial.println("img oom"); return; }
  f.read(buf, sz);
  f.close();

  lcd.setRotation(rot);
  lcd.fillScreen(TFT_BLACK);
  if (jpeg.openRAM(buf, sz, jpegDraw)) {
    jpeg.setPixelType(RGB565_BIG_ENDIAN);
    int w = jpeg.getWidth(), h = jpeg.getHeight();
    bool landscapeImg = (w > h);
    bool baseLandscape = ((rot & 1) != 0);
    int r = rot;
    if (landscapeImg != baseLandscape) r = (rot + 1) & 3;
    lcd.setRotation(r);
    lcd.fillScreen(TFT_BLACK);
    int sw = lcd.width(), sh = lcd.height();
    int opt = 0, k = 0, dw = w, dh = h;
    while ((dw > sw || dh > sh) && k < 3) {
      dw >>= 1;
      dh >>= 1;
      k++;
    }
    if (k == 1) opt = JPEG_SCALE_HALF;
    else if (k == 2) opt = JPEG_SCALE_QUARTER;
    else if (k == 3) opt = JPEG_SCALE_EIGHTH;
    int ox = (sw - dw) / 2, oy = (sh - dh) / 2;
    if (ox < 0) ox = 0;
    if (oy < 0) oy = 0;
    jpeg.decode(ox, oy, opt);
    jpeg.close();
    Serial.printf("img %dx%d rot=%d scale=1/%d at %d,%d\n", w, h, r, 1 << k, ox, oy);
  } else {
    Serial.println("jpeg decode open failed");
  }
  free(buf);

  page = PAGE_IMG;
  int32_t tx = 0, ty = 0;
  uint32_t t0 = millis();
  while (millis() - t0 < 60000) {
    if (lcd.getTouch(&tx, &ty)) break;
    delay(30);
  }
  delay(200);
  page = PAGE_FILES;
  lcd.setRotation(rot);
  drawFilesPage();
}

JPEGDEC jpeg;

// ---- Camera image transfer / photo / video / settings ----
#define CAM_MAX 24000
uint8_t *camBuf = nullptr;
volatile size_t camLen = 0;
volatile bool camReady = false;
volatile uint32_t camFrameCount = 0;
bool camFirstChunk = true;

String camIp = "";
bool camParams = false;
int camBright = 0, camContrast = 0, camSat = 0, camQuality = 12;
bool camFlipH = false, camFlipV = false;
String camToast = "";
uint32_t camToastUntil = 0;
uint32_t camWaitStart = 0;

File aviFile;
File camPhotoFile;
bool camPhotoOk = false;
bool aviRec = false;
uint32_t aviFrameCount = 0;
uint32_t aviRiffSizePos = 0, aviAvihFramesPos = 0, aviStrhLengthPos = 0, aviMoviSizePos = 0, aviMoviStart = 0;
uint32_t aviOff[1500], aviLen[1500];

void camW32(File &f, uint32_t v) {
  f.write((uint8_t)(v & 0xFF)); f.write((uint8_t)((v >> 8) & 0xFF));
  f.write((uint8_t)((v >> 16) & 0xFF)); f.write((uint8_t)((v >> 24) & 0xFF));
}
void camW16(File &f, uint16_t v) { f.write((uint8_t)(v & 0xFF)); f.write((uint8_t)(v >> 8)); }
void camTag(File &f, const char *t) { f.write((const uint8_t *)t, 4); }

String camStamp() {
  struct tm ti;
  char b[24];
  if (getLocalTime(&ti, 0)) strftime(b, sizeof(b), "%Y%m%d_%H%M%S", &ti);
  else snprintf(b, sizeof(b), "%lu", millis());
  return String(b);
}

void enterCam() {
  lcd.setRotation(1);
  lcd.fillScreen(TFT_BLACK);
  lcd.fillRoundRect(6, 6, 66, 26, 6, TFT_DARKGREY);
  lcd.setTextDatum(middle_center);
  lcd.setTextColor(TFT_WHITE, TFT_DARKGREY);
  lcd.setTextSize(1);
  lcd.drawString("< Back", 39, 19);
  lcd.setTextColor(TFT_WHITE, TFT_BLACK);
  lcd.setTextSize(2);
  lcd.drawString("Waiting camera...", 160, 110);
  lcd.setTextSize(1);
  lcd.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  lcd.drawString("tap top-left to exit", 160, 140);
  drawCamButtons();
  camParams = false;
  camWaitStart = millis();
  page = PAGE_CAM;
}

void drawCamButtons() {
  const int cx = 288, r = 27;
  const int cy[4] = {30, 90, 150, 210};
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(1);

  lcd.fillCircle(cx, cy[0], r, TFT_DARKGREY);
  lcd.drawCircle(cx, cy[0], r, TFT_WHITE);
  lcd.setTextColor(TFT_WHITE, TFT_DARKGREY);
  lcd.drawString("Set", cx, cy[0]);

  lcd.fillCircle(cx, cy[1], r, TFT_WHITE);
  lcd.drawCircle(cx, cy[1], r, TFT_LIGHTGREY);

  if (aviRec) {
    lcd.fillCircle(cx, cy[2], r, TFT_RED);
    lcd.fillRect(cx - 9, cy[2] - 9, 18, 18, TFT_WHITE);
  } else {
    lcd.fillCircle(cx, cy[2], r, TFT_WHITE);
    lcd.fillCircle(cx, cy[2], 12, TFT_RED);
  }

  lcd.fillCircle(cx, cy[3], r, TFT_DARKGREY);
  lcd.drawCircle(cx, cy[3], r, TFT_WHITE);
  lcd.setTextColor(TFT_WHITE, TFT_DARKGREY);
  lcd.drawString("Pics", cx, cy[3]);
}

void drawCamFrame() {
  if (!camReady || !camBuf || camLen == 0) return;
  camReady = false;
  if (jpeg.openRAM(camBuf, camLen, jpegDraw)) {
    jpeg.setPixelType(RGB565_BIG_ENDIAN);
    jpeg.decode(0, 0, 0);
    jpeg.close();
  }
  lcd.fillRoundRect(6, 6, 66, 26, 6, TFT_DARKGREY);
  lcd.setTextDatum(middle_center);
  lcd.setTextColor(TFT_WHITE, TFT_DARKGREY);
  lcd.setTextSize(1);
  lcd.drawString("< Back", 39, 19);

  drawCamButtons();

  if (millis() < camToastUntil && camToast.length() > 0) {
    lcd.fillRoundRect(24, 178, 200, 22, 6, TFT_DARKGREY);
    lcd.setTextColor(TFT_WHITE, TFT_DARKGREY);
    lcd.drawString(camToast, 124, 189);
  }
}

void drawCamParams() {
  lcd.fillScreen(GH_BG);
  lcd.setTextDatum(top_center);
  lcd.setTextSize(2);
  lcd.setTextColor(GH_BLUE, GH_BG);
  lcd.drawString("Camera Settings", 160, 8);
  const char *labels[] = {"Bright", "Contrast", "Saturation", "Quality"};
  int vals[] = {camBright, camContrast, camSat, camQuality};
  for (int i = 0; i < 4; i++) {
    int y = 42 + i * 28;
    lcd.setTextDatum(middle_left);
    lcd.setTextSize(F_MAIN);
    lcd.setTextColor(GH_TEXT, GH_BG);
    lcd.drawString(labels[i], 14, y);
    lcd.setTextDatum(middle_center);
    lcd.setTextColor(GH_BLUE, GH_BG);
    lcd.drawString(String(vals[i]), 190, y);
    lcd.fillRoundRect(220, y - 12, 32, 24, 6, GH_CARD);
    lcd.fillRoundRect(260, y - 12, 32, 24, 6, GH_CARD);
    lcd.setTextColor(GH_TEXT, GH_CARD);
    lcd.drawString("-", 236, y);
    lcd.drawString("+", 276, y);
  }
  lcd.setTextDatum(middle_left);
  lcd.setTextColor(GH_TEXT, GH_BG);
  lcd.drawString("Flip H", 14, 164);
  lcd.drawString("Flip V", 14, 192);
  lcd.fillRoundRect(220, 152, 84, 24, 6, camFlipH ? GH_GREEN : GH_CARD);
  lcd.fillRoundRect(220, 180, 84, 24, 6, camFlipV ? GH_GREEN : GH_CARD);
  lcd.setTextDatum(middle_center);
  lcd.setTextColor(camFlipH ? GH_BG : GH_TEXT, camFlipH ? GH_GREEN : GH_CARD);
  lcd.drawString(camFlipH ? "ON" : "OFF", 262, 164);
  lcd.setTextColor(camFlipV ? GH_BG : GH_TEXT, camFlipV ? GH_GREEN : GH_CARD);
  lcd.drawString(camFlipV ? "ON" : "OFF", 262, 192);
  lcd.fillRoundRect(110, 208, 100, 26, 8, GH_BLUE);
  lcd.setTextColor(GH_BG, GH_BLUE);
  lcd.drawString("Done", 160, 221);
}

bool aviStart(const String &path) {
  aviFile = SD.open(path, FILE_WRITE);
  if (!aviFile) return false;
  aviFrameCount = 0;
  camTag(aviFile, "RIFF"); aviRiffSizePos = aviFile.position(); camW32(aviFile, 0); camTag(aviFile, "AVI ");
  camTag(aviFile, "LIST"); camW32(aviFile, 192); camTag(aviFile, "hdrl");
  camTag(aviFile, "avih"); camW32(aviFile, 56);
  camW32(aviFile, 250000); camW32(aviFile, 0); camW32(aviFile, 0); camW32(aviFile, 0x10);
  aviAvihFramesPos = aviFile.position(); camW32(aviFile, 0);
  camW32(aviFile, 0); camW32(aviFile, 1); camW32(aviFile, 0);
  camW32(aviFile, 320); camW32(aviFile, 240);
  camW32(aviFile, 0); camW32(aviFile, 0); camW32(aviFile, 0); camW32(aviFile, 0);
  camTag(aviFile, "LIST"); camW32(aviFile, 116); camTag(aviFile, "strl");
  camTag(aviFile, "strh"); camW32(aviFile, 56);
  camTag(aviFile, "vids"); camTag(aviFile, "MJPG");
  camW32(aviFile, 0); camW16(aviFile, 0); camW16(aviFile, 0);
  camW32(aviFile, 0); camW32(aviFile, 1); camW32(aviFile, 4); camW32(aviFile, 0);
  aviStrhLengthPos = aviFile.position(); camW32(aviFile, 0);
  camW32(aviFile, 0); camW32(aviFile, 0xFFFFFFFF); camW32(aviFile, 0);
  camW16(aviFile, 0); camW16(aviFile, 0); camW16(aviFile, 320); camW16(aviFile, 240);
  camTag(aviFile, "strf"); camW32(aviFile, 40);
  camW32(aviFile, 40); camW32(aviFile, 320); camW32(aviFile, 240); camW16(aviFile, 1); camW16(aviFile, 24);
  camTag(aviFile, "MJPG"); camW32(aviFile, 320 * 240 * 3);
  camW32(aviFile, 0); camW32(aviFile, 0); camW32(aviFile, 0); camW32(aviFile, 0);
  camTag(aviFile, "LIST"); aviMoviSizePos = aviFile.position(); camW32(aviFile, 0); camTag(aviFile, "movi");
  aviMoviStart = aviFile.position();
  aviRec = true;
  return true;
}

void aviAdd(const uint8_t *buf, size_t len) {
  if (!aviRec || aviFrameCount >= 1500) return;
  uint32_t pos = aviFile.position();
  uint32_t off = pos - (aviMoviStart - 4);
  camTag(aviFile, "00dc"); camW32(aviFile, len);
  aviFile.write(buf, len);
  if (len & 1) aviFile.write((uint8_t)0);
  aviOff[aviFrameCount] = off;
  aviLen[aviFrameCount] = len;
  aviFrameCount++;
}

void aviStop() {
  if (!aviRec) return;
  uint32_t moviEnd = aviFile.position();
  camTag(aviFile, "idx1"); camW32(aviFile, aviFrameCount * 16);
  for (uint32_t i = 0; i < aviFrameCount; i++) {
    camTag(aviFile, "00dc"); camW32(aviFile, 0x10); camW32(aviFile, aviOff[i]); camW32(aviFile, aviLen[i]);
  }
  uint32_t end = aviFile.position();
  aviFile.seek(aviMoviSizePos); camW32(aviFile, moviEnd - (aviMoviSizePos + 4));
  aviFile.seek(aviRiffSizePos); camW32(aviFile, end - 8);
  aviFile.seek(aviAvihFramesPos); camW32(aviFile, aviFrameCount);
  aviFile.seek(aviStrhLengthPos); camW32(aviFile, aviFrameCount);
  aviFile.close();
  aviRec = false;
}

void saveCamPhoto() {
  if (!camBuf || camLen == 0) return;
  SD.mkdir(BASE_DIR "/Camera"); SD.mkdir(BASE_DIR "/Camera/Photo");
  String p = BASE_DIR "/Camera/Photo/IMG_" + camStamp() + ".jpg";
  File f = SD.open(p, FILE_WRITE);
  if (f) {
    f.write(camBuf, camLen);
    f.close();
    camToast = "Photo: " + p;
  } else {
    camToast = "Photo save failed";
  }
  camToastUntil = millis() + 1800;
}

void camToggleVideo() {
  if (aviRec) {
    aviStop();
    camToast = "Video saved";
  } else {
    SD.mkdir(BASE_DIR "/Camera"); SD.mkdir(BASE_DIR "/Camera/Video");
    String p = BASE_DIR "/Camera/Video/VID_" + camStamp() + ".avi";
    camToast = aviStart(p) ? "REC started" : "Video save failed";
  }
  camToastUntil = millis() + 1800;
}

#define CAMPHOTO_DIR BASE_DIR "/Camera/Photo"
#define CAMPHOTO_MAX 40
static char camPhotoNames[CAMPHOTO_MAX][32];
static int camPhotoCount = 0;
static int camPhotoIdx = 0;

void camPhotoScan() {
  camPhotoCount = 0;
  File d = SD.open(CAMPHOTO_DIR);
  if (!d) return;
  File f = d.openNextFile();
  while (f && camPhotoCount < CAMPHOTO_MAX) {
    if (!f.isDirectory()) {
      String n = f.name();
      int sl = n.lastIndexOf('/');
      if (sl >= 0) n = n.substring(sl + 1);
      String lo = n;
      lo.toLowerCase();
      if (lo.endsWith(".jpg")) {
        snprintf(camPhotoNames[camPhotoCount], 32, "%s", n.c_str());
        camPhotoCount++;
      }
    }
    f.close();
    f = d.openNextFile();
  }
  d.close();
  for (int i = 0; i < camPhotoCount; i++)
    for (int j = i + 1; j < camPhotoCount; j++)
      if (strcmp(camPhotoNames[j], camPhotoNames[i]) > 0) {
        char t[32];
        strcpy(t, camPhotoNames[i]);
        strcpy(camPhotoNames[i], camPhotoNames[j]);
        strcpy(camPhotoNames[j], t);
      }
}

void camPhotoShow(int idx) {
  if (camPhotoCount == 0) return;
  if (idx < 0) idx = camPhotoCount - 1;
  if (idx >= camPhotoCount) idx = 0;
  camPhotoIdx = idx;
  String p = String(CAMPHOTO_DIR) + "/" + camPhotoNames[idx];
  File f = SD.open(p, FILE_READ);
  lcd.setRotation(1);
  lcd.fillScreen(TFT_BLACK);
  lcd.setTextDatum(top_left);
  lcd.setTextSize(1);
  lcd.setTextColor(TFT_WHITE, TFT_BLACK);
  lcd.drawString("< Back", 8, 4);
  if (!f) {
    lcd.setTextDatum(middle_center);
    lcd.drawString("open failed", 160, 120);
    return;
  }
  size_t sz = f.size();
  uint8_t *b = (sz && sz <= 400000) ? (uint8_t *)malloc(sz) : nullptr;
  if (!b) {
    f.close();
    lcd.setTextDatum(middle_center);
    lcd.drawString("too big / no mem", 160, 120);
    return;
  }
  f.read(b, sz);
  f.close();
  if (jpeg.openRAM(b, sz, jpegDraw)) {
    jpeg.setPixelType(RGB565_BIG_ENDIAN);
    int w = jpeg.getWidth(), h = jpeg.getHeight();
    int sw = lcd.width(), sh = lcd.height();
    int opt = 0, k = 0, dw = w, dh = h;
    while ((dw > sw || dh > sh) && k < 3) {
      dw >>= 1;
      dh >>= 1;
      k++;
    }
    if (k == 1) opt = JPEG_SCALE_HALF;
    else if (k == 2) opt = JPEG_SCALE_QUARTER;
    else if (k == 3) opt = JPEG_SCALE_EIGHTH;
    int ox = (sw - dw) / 2, oy = (sh - dh) / 2;
    jpeg.decode(ox < 0 ? 0 : ox, oy < 0 ? 0 : oy, opt);
    jpeg.close();
  }
  free(b);
  char nb[24];
  snprintf(nb, sizeof(nb), "%d/%d", idx + 1, camPhotoCount);
  lcd.setTextDatum(top_right);
  lcd.setTextColor(TFT_WHITE, TFT_BLACK);
  lcd.drawString(nb, 312, 4);
}

void camOpenGallery() {
  camPhotoScan();
  page = PAGE_CAMPHOTO;
  lcd.setRotation(1);
  lcd.fillScreen(TFT_BLACK);
  if (camPhotoCount == 0) {
    lcd.setTextDatum(middle_center);
    lcd.setTextSize(2);
    lcd.setTextColor(TFT_WHITE, TFT_BLACK);
    lcd.drawString("No photos", 160, 110);
    lcd.setTextSize(1);
    lcd.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    lcd.drawString("tap to go back", 160, 142);
  } else {
    camPhotoShow(0);
  }
}

void camApply() {
  if (camIp.isEmpty()) return;
  HTTPClient http;
  http.setConnectTimeout(800);
  http.setTimeout(800);
  String q = "b=" + String(camBright) + "&c=" + String(camContrast) + "&sa=" + String(camSat) +
             "&q=" + String(camQuality) + "&fh=" + String(camFlipH ? 1 : 0) + "&fv=" + String(camFlipV ? 1 : 0);
  http.begin("http://" + camIp + "/set?" + q);
  http.GET();
  http.end();
}

#define VFBUF_SIZE 16384
uint8_t *vfbuf = nullptr;

#define BAR_TOP_H 48
#define BAR_BOT_Y 192
#define BTN_CX 160
#define BTN_CY 128
#define BTN_R 32
bool gCtrl = false;

int JPEGDraw(JPEGDRAW *pDraw) {
  int x = pDraw->x, y = pDraw->y, w = pDraw->iWidth, h = pDraw->iHeight;
  uint16_t *px = pDraw->pPixels;
  if (!gCtrl) {
    lcd.pushImage(x, y, w, h, px);
    return 1;
  }
  if (y + h <= BAR_TOP_H) return 1;
  if (y >= BAR_BOT_Y) return 1;
  if (y + h > BTN_CY - BTN_R && y < BTN_CY + BTN_R) {
    int bx0 = BTN_CX - BTN_R, bx1 = BTN_CX + BTN_R;
    int x1 = x + w;
    int lw = (bx0 < x1 ? bx0 : x1) - x;
    if (lw > 0) lcd.pushImage(x, y, lw, h, px);
    if (x1 > bx1) {
      int rx = x > bx1 ? x : bx1;
      lcd.pushImage(rx, y, x1 - rx, h, px + (rx - x));
    }
    return 1;
  }
  lcd.pushImage(x, y, w, h, px);
  return 1;
}

uint16_t vrdU16(File &f) {
  uint8_t b[2] = {0, 0};
  f.read(b, 2);
  return (uint16_t)(b[0] | (b[1] << 8));
}

uint32_t vrdU32(File &f) {
  uint8_t b[4] = {0, 0, 0, 0};
  f.read(b, 4);
  return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

#define AUDIO_RATE 22050
#define AUDIO_BYTES_PER_SEC (AUDIO_RATE * 4)
#define DAC_PIN 26
static int16_t abuf[2048];
uint8_t volume = 60;
uint32_t g_dacNext = 0;
uint16_t g_dacRate = AUDIO_RATE;

void dacBegin(uint16_t rate) {
  g_dacRate = rate ? rate : AUDIO_RATE;
  dacWrite(DAC_PIN, 128);
  g_dacNext = micros();
}

// 立体声 16bit 样本 -> 板载 DAC（GPIO26），带节拍与音量
void dacWriteBlock(int16_t *buf, size_t samples) {
  uint32_t period = 1000000UL / g_dacRate;
  for (size_t i = 0; i + 1 < samples; i += 2) {
    int32_t v = (buf[i] + buf[i + 1]) / 2;
    v = (int32_t)(v * (volume / 100.0f));
    int32_t b = (v >> 8) + 128;
    if (b < 0) b = 0; else if (b > 255) b = 255;
    dacWrite(DAC_PIN, (uint8_t)b);
    g_dacNext += period;
    while ((int32_t)(micros() - g_dacNext) < 0) { }
  }
}

// MP3 输出到板载 DAC（非 I2S）
class AudioOutputDAC : public AudioOutput {
public:
  AudioOutputDAC() { hertz = AUDIO_RATE; }
  bool SetRate(int hz) override { hertz = hz; return true; }
  bool begin() override { dacBegin(hertz); return true; }
  bool ConsumeSample(int16_t sample[2]) override {
    int32_t v = (sample[0] + sample[1]) / 2;
    v = (int32_t)(v * (volume / 100.0f));
    int32_t b = (v >> 8) + 128;
    if (b < 0) b = 0; else if (b > 255) b = 255;
    dacWrite(DAC_PIN, (uint8_t)b);
    uint32_t period = 1000000UL / hertz;
    g_dacNext += period;
    while ((int32_t)(micros() - g_dacNext) < 0) { }
    if (++_cnt >= 512) { _cnt = 0; return false; }
    return true;
  }
  bool stop() override { dacWrite(DAC_PIN, 128); return true; }
private:
  uint16_t _cnt = 0;
};

#define VC_X0 16
#define VC_X1 304
#define VC_Y 214
#define VC_TOP 192

void drawProgressBar(lgfx::LovyanGFX &g, uint32_t playPos, uint32_t totalMs) {
  g.fillRect(VC_X0, VC_Y, VC_X1 - VC_X0, 4, GH_CARD);
  uint32_t tp = totalMs ? (uint32_t)((uint64_t)playPos * (VC_X1 - VC_X0) / totalMs) : 0;
  if (tp > (uint32_t)(VC_X1 - VC_X0)) tp = VC_X1 - VC_X0;
  g.fillRect(VC_X0, VC_Y, (int)tp, 4, GH_BLUE);
  g.fillCircle(VC_X0 + (int)tp, VC_Y + 2, 5, GH_BLUE);

  char tb[32];
  uint32_t cur = playPos / 1000, tot = totalMs / 1000;
  snprintf(tb, sizeof(tb), "%02u:%02u / %02u:%02u", (unsigned)(cur / 60), (unsigned)(cur % 60),
           (unsigned)(tot / 60), (unsigned)(tot % 60));
  g.fillRect(VC_X0, 195, 170, 16, GH_DARK);
  g.setTextDatum(middle_left);
  g.setTextColor(GH_TEXT, GH_DARK);
  g.setTextSize(F_SMALL);
  g.drawString(tb, VC_X0, 203);
}

void drawVideoControls(lgfx::LovyanGFX &g, uint32_t playPos, uint32_t totalMs, bool userPaused, bool full) {
  if (full) {
    g.fillRect(0, 0, 320, BAR_TOP_H, GH_DARK);
    g.fillCircle(26, 20, 16, GH_CARD);
    g.setTextDatum(middle_center);
    g.setTextColor(GH_TEXT, GH_CARD);
    g.setTextSize(F_MAIN);
    g.drawString("<", 26, 20);

    g.fillRect(0, VC_TOP, 320, 240 - VC_TOP, GH_DARK);

    g.fillRect(BTN_CX - BTN_R, BTN_CY - BTN_R, BTN_R * 2, BTN_R * 2, GH_CARD);
    if (userPaused) {
      g.fillTriangle(BTN_CX - 10, BTN_CY - 17, BTN_CX - 10, BTN_CY + 17, BTN_CX + 24, BTN_CY, GH_TEXT);
    } else {
      g.fillRect(BTN_CX - 13, BTN_CY - 17, 9, 34, GH_TEXT);
      g.fillRect(BTN_CX + 4, BTN_CY - 17, 9, 34, GH_TEXT);
    }
  }
  drawProgressBar(g, playPos, totalMs);
}

bool looksLikeMp3(const String &path) {
  File f = SD.open(path, FILE_READ);
  if (!f) return false;
  uint8_t buf[512];
  int n = f.read(buf, sizeof(buf));
  f.close();
  if (n < 3) return false;
  if (n >= 4 && buf[0] == 'R' && buf[1] == 'I' && buf[2] == 'F' && buf[3] == 'F') return true;
  for (int i = 0; i + 2 < n; i++) {
    if (buf[i] == 'I' && buf[i + 1] == 'D' && buf[i + 2] == '3') return true;
    if (buf[i] == 0xFF && (buf[i + 1] & 0xE0) == 0xE0) return true;
  }
  return false;
}

void showNotMp3() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("Music");
  lcd.setTextDatum(top_center);
  lcd.setTextColor(TFT_RED, GH_BG);
  lcd.setTextSize(F_MAIN);
  lcd.drawString("Not a valid MP3", 120, 150);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_MUTED, GH_BG);
  lcd.drawString("MP4/AAC renamed to .mp3?", 120, 180);
}

uint32_t wavTotalMs(const String &path) {
  File f = SD.open(path, FILE_READ);
  if (!f) return 0;
  uint8_t h[44];
  if (f.read(h, 44) != 44) { f.close(); return 0; }
  f.close();
  if (memcmp(h, "RIFF", 4) != 0 || memcmp(h + 8, "WAVE", 4) != 0) return 0;
  uint32_t rate = (uint32_t)h[24] | ((uint32_t)h[25] << 8) | ((uint32_t)h[26] << 16) | ((uint32_t)h[27] << 24);
  uint16_t ch = (uint16_t)h[22] | ((uint16_t)h[23] << 8);
  uint16_t bits = (uint16_t)h[34] | ((uint16_t)h[35] << 8);
  uint32_t dataSz = (uint32_t)h[40] | ((uint32_t)h[41] << 8) | ((uint32_t)h[42] << 16) | ((uint32_t)h[43] << 24);
  uint32_t br = rate * ch * (bits / 8);
  if (!br) return 0;
  return (uint32_t)((uint64_t)dataSz * 1000 / br);
}

uint32_t mp3TotalMs(const String &path, uint32_t fileSize) {
  if (!fileSize) return 0;
  File f = SD.open(path, FILE_READ);
  if (!f) return 0;
  uint8_t h[10];
  if (f.read(h, 10) == 10 && h[0] == 'I' && h[1] == 'D' && h[2] == '3') {
    uint32_t sz = ((uint32_t)(h[6] & 0x7f) << 21) | ((uint32_t)(h[7] & 0x7f) << 14) |
                  ((uint32_t)(h[8] & 0x7f) << 7) | (uint32_t)(h[9] & 0x7f);
    f.seek(10 + sz);
  } else {
    f.seek(0);
  }
  static const uint16_t brV1L3[16] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0};
  static const uint16_t brV2L3[16] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0};
  uint32_t br = 0;
  for (int i = 0; i < 8192; i++) {
    uint8_t b[4];
    if (f.read(b, 4) != 4) break;
    if (b[0] == 0xFF && (b[1] & 0xE0) == 0xE0) {
      int ver = (b[1] >> 3) & 3;
      int layer = (b[1] >> 1) & 3;
      int brIdx = (b[2] >> 4) & 0xF;
      if (layer == 1 && brIdx >= 1 && brIdx <= 14) {
        br = (ver == 3) ? brV1L3[brIdx] : brV2L3[brIdx];
        br *= 1000;
        break;
      }
    }
    f.seek(f.position() - 3);
  }
  f.close();
  if (!br) return 0;
  return (uint32_t)((uint64_t)fileSize * 8 * 1000 / br);
}

#define MPB_X0 16
#define MPB_X1 224
#define MPB_Y 230

void drawMusicProgress(uint32_t posBytes, uint32_t sizeBytes, uint32_t elapsedMs, uint32_t totalMs) {
  int w = MPB_X1 - MPB_X0;
  lcd.fillRect(MPB_X0, MPB_Y, w, 3, GH_CARD);
  uint32_t tp = sizeBytes ? (uint32_t)((uint64_t)posBytes * (uint32_t)w / sizeBytes) : 0;
  if (tp > (uint32_t)w) tp = w;
  lcd.fillRect(MPB_X0, MPB_Y, (int)tp, 3, GH_BLUE);

  char tb[32];
  uint32_t cur = elapsedMs / 1000, tot = totalMs / 1000;
  if (totalMs) snprintf(tb, sizeof(tb), "%02u:%02u / %02u:%02u", (unsigned)(cur / 60), (unsigned)(cur % 60),
                        (unsigned)(tot / 60), (unsigned)(tot % 60));
  else snprintf(tb, sizeof(tb), "%02u:%02u / --:--", (unsigned)(cur / 60), (unsigned)(cur % 60));
  lcd.fillRect(MPB_X0, MPB_Y + 6, 180, 16, GH_BG);
  lcd.setTextDatum(middle_left);
  lcd.setTextColor(GH_TEXT, GH_BG);
  lcd.setTextSize(F_SMALL);
  lcd.drawString(tb, MPB_X0, MPB_Y + 14);
}

float playSpeed = 1.0f;
bool autoPron = false;   // 翻词自动发音
bool pronPending = false;

uint8_t brightness = 128;
const uint16_t sleepOpts[5] = {0, 5, 15, 30, 60};
int sleepIdx = 0;
const uint16_t screenOpts[5] = {0, 1, 3, 5, 10};
int screenIdx = 0;
int setPage = 0;
uint32_t lastActivity = 0;
uint32_t sleepMin = 0;
uint32_t sleepDeadline = 0;

void savePrefs() {
  prefs.putUChar("bright", brightness);
  prefs.putUChar("sleep", sleepIdx);
  prefs.putUChar("scr", screenIdx);
  prefs.putFloat("speed", playSpeed);
  prefs.putUChar("rot", rot);
  Serial.println("prefs saved");
}

// change playback speed by scaling the I2S sample rate (pitch follows -> 倍速)
class AudioOutputSpeed : public AudioOutputI2S {
public:
  AudioOutputSpeed(int port) : AudioOutputI2S(port, INTERNAL_DAC) {}
  float speed = 1.0f;
  int baseHz = 44100;
  bool SetRate(int hz) override {
    baseHz = hz;
    return AudioOutputI2S::SetRate((int)(hz * speed));
  }
  void setSpeed(float s) {
    speed = s;
    i2s_set_sample_rates(I2S_NUM_0, (int)(baseHz * speed));
  }
};

void mp3File(const String &path) {
  if (!looksLikeMp3(path)) {
    Serial.print("not an MP3: "); Serial.println(path);
    showNotMp3();
    int32_t ttx = 0, tty = 0;
    uint32_t t0 = millis();
    while (!lcd.getTouch(&ttx, &tty) && millis() - t0 < 2500) delay(10);
    drawFilesPage();
    return;
  }
  AudioFileSourceSD *src = new AudioFileSourceSD();
  if (!src->open(path.c_str())) {
    Serial.println("mp3 open failed");
    delete src;
    return;
  }
  String lpath = path;
  lpath.toLowerCase();
  bool isWav = lpath.endsWith(".wav");
  AudioGeneratorMP3 *mp3 = isWav ? nullptr : new AudioGeneratorMP3();
  AudioGeneratorWAV *wav = isWav ? new AudioGeneratorWAV() : nullptr;
  AudioGenerator *gen = isWav ? (AudioGenerator *)wav : (AudioGenerator *)mp3;
  AudioOutputSpeed *i2sOut = new AudioOutputSpeed(0);
  i2sOut->speed = playSpeed;
  i2sOut->SetOutputModeMono(true);
  i2sOut->SetGain(1.0f);
  AudioOutput *out = i2sOut;
  bool ok = gen->begin(src, out);
  i2s_set_dac_mode(I2S_DAC_CHANNEL_LEFT_EN);   // only GPIO26
  pinMode(25, OUTPUT); digitalWrite(25, LOW);
  pinMode(32, OUTPUT);
  pinMode(33, OUTPUT);
  pinMode(39, INPUT_PULLUP);
  Serial.printf("mp3 %s ok=%d heap=%u\n", path.c_str(), ok ? 1 : 0, (unsigned)ESP.getFreeHeap());

  lcd.setRotation(rot);

  bool paused = false, running = ok, exiting = false, pressed = false;
  uint32_t lastUi = 0;
  uint32_t elapsedMs = 0, lastTick = millis();
  uint32_t totalMs = isWav ? wavTotalMs(path) : mp3TotalMs(path, src->getSize());

  uint32_t savedMs = getPos(path);
  if (savedMs > 3000 && totalMs > 0 && savedMs + 3000 < totalMs) {
    uint32_t bp = (uint32_t)((uint64_t)savedMs * src->getSize() / totalMs);
    src->seek(bp, 0);
    if (mp3) mp3->desync();
    elapsedMs = savedMs;
    lastTick = millis();
    Serial.printf("mp3 resume at %ums\n", (unsigned)savedMs);
  }

  auto drawButton = [&]() {
    lcd.fillRect(80, 140, 80, 80, GH_CARD);
    if (paused) {
      lcd.fillTriangle(108, 158, 108, 202, 146, 180, GH_TEXT);
    } else {
      lcd.fillRect(104, 158, 11, 44, GH_TEXT);
      lcd.fillRect(124, 158, 11, 44, GH_TEXT);
    }
  };

  auto drawNavBar = [&]() {
    lcd.fillRect(0, 256, 240, 44, GH_BG);
    const int y = 262, h = 34;
    lcd.fillRoundRect(8, y, 52, h, 6, GH_CARD);
    lcd.fillRoundRect(64, y, 52, h, 6, GH_CARD);
    lcd.fillRoundRect(120, y, 52, h, 6, mp3LoopMode ? GH_BLUE : GH_CARD);
    lcd.fillRoundRect(176, y, 52, h, 6, GH_CARD);
    lcd.setTextDatum(middle_center);
    lcd.setTextSize(F_SMALL);
    lcd.setTextColor(GH_TEXT, GH_CARD);
    lcd.drawString("-15s", 34, y + h / 2);
    lcd.drawString("+15s", 202, y + h / 2);
    char sb[12];
    snprintf(sb, sizeof(sb), "%.1fx", playSpeed);
    lcd.drawString(sb, 90, y + h / 2);
    lcd.setTextColor(mp3LoopMode ? GH_BG : GH_TEXT, mp3LoopMode ? GH_BLUE : GH_CARD);
    lcd.drawString(mp3LoopMode == 0 ? "loop" : (mp3LoopMode == 1 ? "one" : "all"), 146, y + h / 2);
  };

  auto drawNext = [&]() {
    lcd.fillRect(0, 100, 240, 22, GH_BG);
    String np = mp3NextPath();
    String line = (mp3LoopMode == 1) ? String("Next (repeat): ") : String("Next: ");
    line += (np.length() > 0) ? baseName(np) : String("--");
    lcd.setFont(&fonts::efontCN_16);
    lcd.setTextSize(1);
    while (line.length() > 2 && lcd.textWidth(line.c_str()) > 214) {
      int last = line.length() - 1;
      while (last > 0 && ((unsigned char)line[last] & 0xC0) == 0x80) last--;
      line = line.substring(0, last);
    }
    lcd.setTextDatum(top_left);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.drawString(line, 14, 102);
    lcd.setFont(&fonts::Font0);
    lcd.setTextSize(F_SMALL);
  };

  lcd.fillScreen(GH_BG);
  drawHeader("Music");
  lcd.fillRoundRect(48, 6, 92, 32, 6, GH_CARD);
  lcd.fillRoundRect(144, 6, 90, 32, 6, GH_CARD);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_BLUE, GH_CARD);
  lcd.drawString("+Playlist", 94, 22);
  lcd.setTextColor(GH_GREEN, GH_CARD);
  char tb0[16];
  if (mp3TimerMin == 0) snprintf(tb0, sizeof(tb0), "Timer off");
  else snprintf(tb0, sizeof(tb0), "Timer %dm", mp3TimerMin);
  lcd.drawString(tb0, 189, 22);
  lcd.setTextDatum(top_left);
  lcd.setTextColor(GH_TEXT, GH_BG);
  String showName = path;
  int sl2 = showName.lastIndexOf('/');
  if (sl2 >= 0) showName = showName.substring(sl2 + 1);
  lcd.setTextSize(F_SMALL);
  lcd.drawString("now playing", 14, 50);
  lcd.setFont(&fonts::efontCN_16);
  lcd.setTextSize(1);
  lcd.drawString(cutUtf8(showName, 14), 14, 66);
  lcd.setFont(&fonts::Font0);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_MUTED, GH_BG);
  lcd.drawString(ok ? (isWav ? "WAV playing" : "MP3 playing") : "decode failed", 14, 90);
  drawButton();
  drawMusicProgress(0, src->getSize(), 0, totalMs);
  drawNavBar();
  drawNext();

  int32_t tx = 0, ty = 0;
  pressed = lcd.getTouch(&tx, &ty);

  bool dragging = false;
  uint32_t dragFrac = 0;
  auto seekToMs = [&](uint32_t ms) {
    if (totalMs == 0 || src->getSize() == 0) return;
    if (ms > totalMs) ms = totalMs;
    uint32_t bp = (uint32_t)((uint64_t)ms * src->getSize() / totalMs);
    src->seek(bp, 0);
    if (mp3) mp3->desync();
    elapsedMs = ms;
    lastTick = millis();
  };

  Serial.println("mp3 enter loop");
  while (running && !exiting) {
    if (mp3TimerMin > 0 && (int32_t)(millis() - mp3TimerDeadline) >= 0) {
      Serial.println("mp3 timer expired -> off");
      gen->stop();
      delete gen; delete out; delete src;
      powerOffNow();
    }
    if (!screenOff && screenOpts[screenIdx] > 0 &&
        millis() - lastActivity > (uint32_t)screenOpts[screenIdx] * 60000UL) {
      screenOff = true;
      lcd.setBrightness(0);
      Serial.println("auto screen off (during playback)");
    }
    {
      static bool bootPrevM = false;
      bool bootM = (digitalRead(0) == LOW);
      if (!bootM && bootPrevM) {
        if (screenOff) {
          screenOff = false;
          lastActivity = millis();
          lcd.setBrightness(brightness);
        } else {
          screenOff = true;
          lcd.setBrightness(0);
        }
      }
      bootPrevM = bootM;
    }
    uint32_t nowMs = millis();
    if (!paused && !dragging) elapsedMs += (uint32_t)((nowMs - lastTick) * playSpeed);
    lastTick = nowMs;

    mp3PollButtons();
    if (mp3TogglePause) {
      mp3TogglePause = false;
      paused = !paused;
      drawButton();
      Serial.printf("btn: %s\n", paused ? "pause" : "play");
    }
    if (mp3Nav) {
      int dir = mp3Nav;
      mp3Nav = 0;
      Serial.printf("btn: %s\n", dir > 0 ? "next" : "prev");
      if (mp3Chain) {
        mp3Step = dir;
        exiting = true;
      }
    }

    bool now = lcd.getTouch(&tx, &ty);
    if (now && screenOff) now = false;
    if (now) lastActivity = millis();
    bool inTop = (ty >= 4 && ty <= 40 && tx >= 46 && tx <= 236);
    bool inBar = (ty >= 226 && ty <= 248 && tx >= 4 && tx <= 236);
    bool inNav = (ty >= 262 && ty <= 296 && tx >= 8 && tx <= 232);

    if (now && inBar) {
      int cx = tx; if (cx < MPB_X0) cx = MPB_X0; else if (cx > MPB_X1) cx = MPB_X1;
      dragFrac = (uint32_t)((int64_t)(cx - MPB_X0) * 1000 / (MPB_X1 - MPB_X0));
      uint32_t pvPos = (uint32_t)((uint64_t)dragFrac * src->getSize() / 1000);
      uint32_t pvMs  = (uint32_t)((uint64_t)dragFrac * totalMs / 1000);
      drawMusicProgress(pvPos, src->getSize(), pvMs, totalMs);
      dragging = true;
      pressed = true;
    } else if (now && inNav) {
      if (!pressed) {
        if (tx < 60) {
          seekToMs(elapsedMs > 15000 ? elapsedMs - 15000 : 0);
        } else if (tx < 116) {
          if (playSpeed < 1.0f) playSpeed = 1.0f;
          else if (playSpeed < 1.5f) playSpeed = 1.5f;
          else if (playSpeed < 2.0f) playSpeed = 2.0f;
          else playSpeed = 0.5f;
          i2sOut->setSpeed(playSpeed);
          prefsDirty = true;
          drawNavBar();
        } else if (tx < 172) {
          mp3LoopMode = (mp3LoopMode + 1) % 3;
          Serial.printf("loop mode = %d\n", mp3LoopMode);
          drawNavBar();
          drawNext();
        } else {
          seekToMs(elapsedMs + 15000);
        }
      }
      pressed = true;
    } else if (now && inTop) {
      if (!pressed) {
        if (tx < 142) {
          String nm = path;
          int sl = nm.lastIndexOf('/');
          if (sl >= 0) nm = nm.substring(sl + 1);
          plAdd(nm);
          lcd.setTextDatum(bottom_center);
          lcd.setTextSize(F_SMALL);
          lcd.setTextColor(GH_GREEN, GH_BG);
          lcd.drawString("added to playlist", 120, 320);
        } else {
          static const int topts[5] = {0, 5, 15, 30, 60};
          static int ti = 0;
          ti = (ti + 1) % 5;
          mp3TimerMin = topts[ti];
          if (mp3TimerMin > 0) mp3TimerDeadline = millis() + (uint32_t)mp3TimerMin * 60000UL;
          Serial.printf("mp3 timer = %d min\n", mp3TimerMin);
          lcd.fillRoundRect(144, 6, 90, 32, 6, GH_CARD);
          lcd.setTextDatum(middle_center);
          lcd.setTextSize(F_SMALL);
          lcd.setTextColor(GH_GREEN, GH_CARD);
          char tb2[16];
          if (mp3TimerMin == 0) snprintf(tb2, sizeof(tb2), "Timer off");
          else snprintf(tb2, sizeof(tb2), "Timer %dm", mp3TimerMin);
          lcd.drawString(tb2, 189, 22);
        }
      }
      pressed = true;
    } else {
      if (dragging && !now) {
        uint32_t newPos = (uint32_t)((uint64_t)dragFrac * src->getSize() / 1000);
        src->seek(newPos, 0);   // SEEK_SET
        if (mp3) mp3->desync();
        elapsedMs = (uint32_t)((uint64_t)dragFrac * totalMs / 1000);
        lastTick = millis();
        dragging = false;
      } else if (now && !pressed) {
        if (backHit(tx, ty)) {
          exiting = true;
          if (mp3Chain) mp3StopChain = true;
        } else {
          int dx = tx - 120, dy = ty - 180;
          if (dx * dx + dy * dy <= 48 * 48) {
            paused = !paused;
            drawButton();
          }
        }
      }
      pressed = now;
    }

    if (!paused && !dragging) {
      if (!gen->loop()) {
        bool repeat = (mp3LoopMode == 1) ||
                      (mp3LoopMode == 2 && mp3NextPath().length() == 0);
        if (repeat) {
          src->seek(0, 0);
          if (mp3) mp3->desync();
          elapsedMs = 0;
          lastTick = millis();
          Serial.println("loop: restart");
        } else {
          running = false;
        }
      }
    }

    if (nowMs - lastUi > 500) {
      if (!dragging) drawMusicProgress(src->getPos(), src->getSize(), elapsedMs, totalMs);
      lastUi = nowMs;
    }
    delay(1);
  }

  uint32_t sMs = elapsedMs;
  if (totalMs > 0 && sMs > totalMs - 5000) sMs = 0;
  setPos(path, sMs);
  savePos();
  Serial.printf("mp3 save pos %ums\n", (unsigned)sMs);

  gen->stop();
  delete gen;
  delete out;
  delete src;
  dacWrite(DAC_PIN, 128);

  lcd.setRotation(rot);
  if (!mp3Chain) {
    if (musicPlayingFrom) {
      musicPlayingFrom = 0;
      drawMusicPage();
    } else {
      drawFilesPage();
    }
  }
}

void sdFile(const String &path) {
  File vf = SD.open(path, FILE_READ);
  if (!vf) {
    Serial.println("video open failed");
    return;
  }
  char magic[4];
  vf.read((uint8_t *)magic, 4);
  if (memcmp(magic, "MJP2", 4) != 0) {
    vf.close();
    Serial.println("not a MJP2 file");
    return;
  }
  uint16_t w = vrdU16(vf);
  uint16_t h = vrdU16(vf);
  uint16_t fps = vrdU16(vf);
  vrdU16(vf);
  uint32_t frames = vrdU32(vf);
  if (fps == 0) fps = 15;
  Serial.printf("play %s %ux%u %ufps %u frames\n", path.c_str(), w, h, fps, frames);

  String apath = path;
  apath.replace(".mjpg", ".pcm");
  File af = SD.open(apath, FILE_READ);
  bool hasAudio = (bool)af;
  uint32_t totalAudio = hasAudio ? af.size() : 0;

  lcd.setRotation(rot ^ 1);
  lcd.fillScreen(GH_DARK);
  lcd.setTextDatum(middle_center);
  lcd.setTextColor(GH_TEXT, GH_DARK);
  lcd.setTextSize(F_MAIN);
  lcd.drawString("loading...", 160, 120);

  if (!vfbuf) vfbuf = (uint8_t *)malloc(VFBUF_SIZE);
  uint32_t *offsets = (uint32_t *)malloc(frames * 4);
  if (!vfbuf || !offsets) {
    if (offsets) free(offsets);
    vf.close();
    if (af) af.close();
    Serial.println("video alloc failed");
    drawFilesPage();
    return;
  }
  vf.read((uint8_t *)offsets, frames * 4);
  Serial.printf("offs0=%u offsn=%u heap=%u\n", offsets[0], offsets[frames - 1], (unsigned)ESP.getFreeHeap());

  if (hasAudio) dacBegin(AUDIO_RATE);
  lcd.fillScreen(GH_DARK);

  int32_t tx = 0, ty = 0;
  while (lcd.getTouch(&tx, &ty)) delay(10);

  uint32_t frameMs = 1000UL / fps;
  uint32_t totalMs = (uint32_t)((uint64_t)frames * frameMs);
  uint32_t playPos = 0, lastMs = millis();
  uint32_t audioWritten = 0;
  int32_t curShown = -1;
  bool ctrl = false, userPaused = false;
  uint32_t ctrlTime = 0;
  bool pressed = false;
  gCtrl = false;

  auto showFrame = [&](uint32_t idx) -> bool {
    if (idx >= frames) return false;
    vf.seek(offsets[idx]);
    uint32_t len = vrdU32(vf);
    if (len == 0 || len > VFBUF_SIZE) return false;
    if (vf.read(vfbuf, len) != (int)len) return false;
    if (jpeg.openRAM(vfbuf, len, JPEGDraw)) {
      jpeg.setPixelType(RGB565_BIG_ENDIAN);
      jpeg.decode(0, 0, 0);
      jpeg.close();
    }
    curShown = idx;
    return true;
  };

  uint32_t frameIdx = 0;
  while (true) {
    uint32_t nowMs = millis();
    bool paused = userPaused;
    if (!paused) playPos += nowMs - lastMs;
    lastMs = nowMs;

    if (!paused) {
      if (hasAudio) {
        uint32_t want = (uint64_t)playPos * AUDIO_BYTES_PER_SEC / 1000;
        want &= ~3u;
        if (want > totalAudio) want = totalAudio;
        while (audioWritten < want) {
          size_t need = want - audioWritten;
          if (need > sizeof(abuf)) need = sizeof(abuf);
          size_t r = af.read((uint8_t *)abuf, need);
          if (r == 0) { hasAudio = false; break; }
          dacWriteBlock(abuf, r / 2);
          audioWritten += r;
        }
      }
      uint32_t target = playPos / frameMs;
      if (target >= frames) break;
      if ((int32_t)target != curShown) {
        gCtrl = ctrl;
        showFrame(target);
        if (ctrl) drawProgressBar(lcd, playPos, totalMs);
      }
      frameIdx = target + 1;
    }

    bool now = lcd.getTouch(&tx, &ty);
    if (now && !pressed) {
      if (!ctrl) {
        ctrl = true;
        gCtrl = true;
        ctrlTime = nowMs;
        drawVideoControls(lcd, playPos, totalMs, userPaused, true);
      } else {
        ctrlTime = nowMs;
        int ex = tx - 26, ey = ty - 20;
        int px = tx - BTN_CX, py = ty - BTN_CY;
        if (ex * ex + ey * ey <= 22 * 22) {
          break;
        } else if (px * px + py * py <= 40 * 40) {
          userPaused = !userPaused;
          gCtrl = true;
          drawVideoControls(lcd, playPos, totalMs, userPaused, true);
        } else if (ty >= VC_TOP) {
          int cx = tx < VC_X0 ? VC_X0 : (tx > VC_X1 ? VC_X1 : tx);
          uint32_t k = (uint32_t)((int64_t)(cx - VC_X0) * (frames - 1) / (VC_X1 - VC_X0));
          playPos = k * frameMs;
          if (hasAudio) {
            uint32_t b = (uint64_t)playPos * AUDIO_BYTES_PER_SEC / 1000;
            if (b > totalAudio) b = totalAudio;
            af.seek(b);
            audioWritten = b;
          }
          gCtrl = true;
          showFrame(k);
          frameIdx = k + 1;
          drawVideoControls(lcd, playPos, totalMs, userPaused, true);
        } else if (!userPaused) {
          ctrl = false;
          gCtrl = false;
        }
      }
    }
    pressed = now;

    if (ctrl && !userPaused && nowMs - ctrlTime > 3000) {
      ctrl = false;
      gCtrl = false;
    }

    if (paused) delay(20);
  }

  if (offsets) free(offsets);
  vf.close();
  if (af) af.close();
  dacWrite(DAC_PIN, 128);

  lcd.setRotation(rot);
  drawFilesPage();
}

Balance gB;
String gErr;
bool gHasSpent = false;
float gSpent = 0;

void drawBalancePage() {
  drawBalance(gB, gErr, gHasSpent, gSpent);
}

#define COLS 3
#define CELL_H 94
#define COL_DX 82
#define ICON_R 23
#define MENU_CY 160

struct MenuItem {
  const char *label;
  uint8_t id;
  uint16_t color;
};
MenuItem items[15] = {
  {"Play", 1, 0xFD20}, {"Balance", 2, 0x064A}, {"Settings", 3, 0x2D9F},
  {"About", 4, 0x8017}, {"", 0, 0xF800}, {"", 0, 0x07FF},
  {"", 0, 0xFFE0}, {"", 0, 0xF81F}, {"", 0, 0xFD20},
  {"", 0, 0x064A}, {"", 0, 0x2D9F}, {"", 0, 0x8017},
  {"", 0, 0xF800}, {"", 0, 0x07FF}, {"", 0, 0xFFE0}
};
int itemCount = 15;
int scrollY = 0;
int maxScroll = 0;

void menuIcon(uint8_t id, int x, int y, uint16_t fg, uint16_t bg, float s) {
  lcd.setTextDatum(middle_center);
  int ts;
  switch (id) {
    case 1: {
      int a = (int)(12 * s), b = (int)(16 * s);
      lcd.fillTriangle(x - a, y - b, x - a, y + b, x + b, y, fg);
    } break;
    case 2:
      ts = (int)(4 * s);
      if (ts < 1) ts = 1;
      lcd.setTextSize(ts);
      lcd.setTextColor(fg, bg);
      lcd.drawString("$", x, y);
      break;
    case 3: {
      int r1 = (int)(11 * s), r2 = (int)(4 * s), r3 = (int)(16 * s);
      if (r2 < 1) r2 = 1;
      lcd.drawCircle(x, y, r1, fg);
      lcd.drawCircle(x, y, r2, fg);
      for (int a = 0; a < 360; a += 45) {
        lcd.drawLine(x + cosf(a * DEG2RAD) * r1, y + sinf(a * DEG2RAD) * r1,
                     x + cosf(a * DEG2RAD) * r3, y + sinf(a * DEG2RAD) * r3, fg);
      }
    } break;
    case 4:
      ts = (int)(3 * s);
      if (ts < 1) ts = 1;
      lcd.drawCircle(x, y, (int)(15 * s), fg);
      lcd.setTextSize(ts);
      lcd.setTextColor(fg, bg);
      lcd.drawString("i", x, y - 1);
      break;
  }
}

uint16_t shade(uint16_t c, float f) {
  int r = (c >> 11) & 0x1F;
  int g = (c >> 5) & 0x3F;
  int b = c & 0x1F;
  if (f >= 0) {
    r = r + (int)((31 - r) * f);
    g = g + (int)((63 - g) * f);
    b = b + (int)((31 - b) * f);
  } else {
    r = (int)(r * (1 + f));
    g = (int)(g * (1 + f));
    b = (int)(b * (1 + f));
  }
  if (r < 0) r = 0; if (r > 31) r = 31;
  if (g < 0) g = 0; if (g > 63) g = 63;
  if (b < 0) b = 0; if (b > 31) b = 31;
  return (uint16_t)((r << 11) | (g << 5) | b);
}

void gradCircle(int x, int y, int r, uint16_t edge, uint16_t center) {
  const int steps = 10;
  for (int i = steps; i >= 0; i--) {
    int rr = r * i / steps;
    if (rr < 1) rr = 1;
    float t = (float)i / steps;
    int er = (edge >> 11) & 0x1F, eg = (edge >> 5) & 0x3F, eb = edge & 0x1F;
    int cr = (center >> 11) & 0x1F, cg = (center >> 5) & 0x3F, cb = center & 0x1F;
    int mr = cr + (int)((er - cr) * t);
    int mg = cg + (int)((eg - cg) * t);
    int mb = cb + (int)((eb - cb) * t);
    lcd.fillCircle(x, y, rr, (uint16_t)((mr << 11) | (mg << 5) | mb));
  }
}

void clampScroll() {
  int rows = (itemCount + COLS - 1) / COLS;
  int contentH = MENU_CY + rows * CELL_H + CELL_H / 2 + 40;
  maxScroll = contentH > 320 ? contentH - 320 : 0;
  if (scrollY < 0) scrollY = 0;
  if (scrollY > maxScroll) scrollY = maxScroll;
}

void iconCenter(int i, int &x, int &y) {
  int c = i % COLS;
  int r = i / COLS;
  x = 120 + (c - 1) * COL_DX;
  y = MENU_CY + r * CELL_H + ((c == 1) ? 0 : CELL_H / 2) - scrollY;
}

float scaleFor(int y) {
  float t = fabsf((float)(y - MENU_CY));
  float s = 1.5f - 1.0f * (t / (2.0f * CELL_H));
  if (s < 0.4f) s = 0.4f;
  if (s > 1.5f) s = 1.5f;
  return s;
}

int iconAt(int32_t tx, int32_t ty) {
  int best = -1, bestD = 1 << 30;
  for (int i = 0; i < itemCount; i++) {
    int x, y;
    iconCenter(i, x, y);
    int dx = tx - x, dy = ty - y;
    int d = dx * dx + dy * dy;
    if (d <= 36 * 36 && d < bestD) {
      bestD = d;
      best = i;
    }
  }
  return best;
}

const char *homeLabels[] = {"SD File", "Music", "GPIO", "DeepSeek", "Settings", "Words"};
const uint8_t homeIds[]  = {1, 7, 5, 2, 3, 11};
#define HOME_ITEMS 6
#define HOME_ROWS 6
int homePage = 0;
bool homeUnlocked = false;   // 开机后是否已通过两段按键解锁 Words -> Home
#define ROW_H 38
#define ROW_TOP 48

#define MUSIC_MAX 40
#define LIST_ROWS 5
#define LIST_TOP 48
#define LIST_PITCH (CARD_H + CARD_GAP)
String musicNames[MUSIC_MAX];
String musicPaths[MUSIC_MAX];
uint32_t musicSizes[MUSIC_MAX];
int musicCount = 0;
int musicPage = 0;

void scanMusicDir(const String &dir, int depth) {
  if (musicCount >= MUSIC_MAX || depth > 4) return;
  File d = SD.open(dir);
  if (!d || !d.isDirectory()) { if (d) d.close(); return; }
  File f = d.openNextFile();
  while (f && musicCount < MUSIC_MAX) {
    String n = f.name();
    int sl = n.lastIndexOf('/');
    if (sl >= 0) n = n.substring(sl + 1);
    if (f.isDirectory()) {
      f.close();
      // 跳过词库目录：里面的 mp3 是单词发音，不属于音乐
      String full = joinDir(dir, n);
      String nl = n;
      nl.toLowerCase();
      bool isWordlist = (nl == "wordlists") || full.startsWith(String(WORDS_DIR));
      if (!isWordlist) scanMusicDir(full, depth + 1);
      else Serial.println("skip music dir: " + full);
    } else {
      String t = n; t.toLowerCase();
      if (t.endsWith(".mp3") || t.endsWith(".wav")) {
        musicNames[musicCount] = n;
        musicPaths[musicCount] = joinDir(dir, n);
        musicSizes[musicCount] = f.size();
        musicCount++;
      }
      f.close();
    }
    f = d.openNextFile();
  }
  if (f) f.close();
  d.close();
}

void scanMusic() {
  musicCount = 0;
  scanMusicDir("/", 0);
  Serial.print("mp3 files: "); Serial.println(musicCount);
}

void sdRemount() {
  SD.end();
  delay(150);
  initSd(true);
  if (sdOk) {
    filePage = 0;
    fileSelMode = false;
    clipPath = "";
    memset(selItem, 0, sizeof(selItem));
    scanMusic();
  }
  Serial.println(sdOk ? "SD remount OK" : "SD remount FAILED");
}

#define PL_MAX 40
String playlist[PL_MAX];
int plCount = 0;
int plPage = 0;

// 播放队列中第 i 项的实际文件路径（playlist 里可能只存文件名）
String mp3QueuePathAt(int i) {
  if (mp3Queue == nullptr || i < 0 || i >= mp3QueueCount) return "";
  String s = mp3Queue[i];
  if (mp3QueueIsMusic) return s;
  return s.startsWith("/") ? s : (String(MEDIA_DIR) + "/" + s);
}

// 下一首路径：队列有下一项就用它；"all" 模式回绕到第一首；"one" 模式就是自己
static int mp3BtnState() {
  bool a = (digitalRead(22) == HIGH);
  bool b = (digitalRead(27) == HIGH);
  bool c = (digitalRead(35) == HIGH);
  if (c) return 3;
  if (a) return 1;
  if (b) return 2;
  return 0;
}

void mp3PollButtons() {
  static uint32_t last = 0;
  static int prev = 0;
  if (millis() - last < 25) return;
  last = millis();
  int st = mp3BtnState();
  if (st != 0 && st != prev) {
    // GPIO22(原下一曲) 与 GPIO35 都作为播放/暂停；上一曲/下一曲功能已删除
    mp3TogglePause = true;
  }
  prev = st;
}

String mp3NextPath() {
  if (mp3Queue == nullptr || mp3QueuePos < 0 || mp3QueueCount <= 0) return "";
  if (mp3LoopMode == 1) return mp3QueuePathAt(mp3QueuePos);
  if (mp3QueuePos + 1 < mp3QueueCount) return mp3QueuePathAt(mp3QueuePos + 1);
  if (mp3LoopMode == 2) return mp3QueuePathAt(0);
  return "";
}

void loadPlaylist() {
  plCount = 0;
  if (!sdOk) return;
  File f = SD.open(PLAYLIST_FILE, FILE_READ);
  if (!f) return;
  while (f.available() && plCount < PL_MAX) {
    String n = f.readStringUntil('\n');
    n.trim();
    if (n.length()) playlist[plCount++] = n;
  }
  f.close();
  Serial.print("playlist entries: ");
  Serial.println(plCount);
}

void savePlaylist() {
  if (!sdOk) return;
  File f = SD.open(PLAYLIST_FILE, FILE_WRITE);
  if (!f) return;
  for (int i = 0; i < plCount; i++) f.println(playlist[i]);
  f.close();
}

// 开机清理：playlist / mp3pos 里文件已不存在的记录
bool mediaFileExists(const String &name) {
  if (!name.length()) return false;
  String p = name.startsWith("/") ? name : (String(MEDIA_DIR) + "/" + name);
  return SD.exists(p);
}

void pruneMediaLists() {
  if (!sdOk) return;
  int w = 0;
  bool changed = false;
  for (int i = 0; i < posCount; i++) {
    if (mediaFileExists(posNames[i])) { posNames[w] = posNames[i]; posMs[w] = posMs[i]; w++; }
    else changed = true;
  }
  posCount = w;
  if (changed) { savePos(); Serial.printf("mp3pos pruned -> %d\n", posCount); }

  w = 0; changed = false;
  for (int i = 0; i < plCount; i++) {
    if (mediaFileExists(playlist[i])) { playlist[w] = playlist[i]; w++; }
    else changed = true;
  }
  plCount = w;
  if (changed) { savePlaylist(); Serial.printf("playlist pruned -> %d\n", plCount); }
}

void plAdd(const String &name) {
  for (int i = 0; i < plCount; i++) if (playlist[i] == name) return;
  if (plCount < PL_MAX) {
    playlist[plCount++] = name;
    savePlaylist();
    Serial.println("playlist add: " + name);
  }
}

void powerOffNow() {
  Serial.println("power off");
  lcd.setBrightness(0);
  delay(300);
  esp_sleep_enable_ext0_wakeup(GPIO_NUM_0, 0);
  esp_deep_sleep_start();
}

void drawPageArrows(int page, int pages) {
  if (pages < 1) pages = 1;
  int py = 278;
  lcd.fillRoundRect(12, py, 60, 32, 6, page > 0 ? GH_CARD : GH_BG);
  lcd.fillRoundRect(168, py, 60, 32, 6, page < pages - 1 ? GH_CARD : GH_BG);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(GH_TEXT, GH_CARD);
  lcd.drawString("<", 42, py + 16);
  lcd.drawString(">", 198, py + 16);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_MUTED, GH_BG);
  char pb[10]; snprintf(pb, sizeof(pb), "%d/%d", page + 1, pages);
  lcd.drawString(pb, 120, py + 16);
}

int homeRowAt(int32_t ty) {
  if (ty < ROW_TOP) return -1;
  int i = (ty - ROW_TOP) / ROW_H;
  if (i < 0 || i >= HOME_ROWS) return -1;
  int idx = homePage * HOME_ROWS + i;
  if (idx >= HOME_ITEMS) return -1;
  return idx;
}

void drawMenuGrid() {
  lcd.fillScreen(GH_BG);
  lcd.fillRect(0, 0, 240, 44, GH_BG);
  lcd.setTextDatum(middle_left);
  lcd.setTextColor(GH_TEXT, GH_BG);
  lcd.setTextSize(2);
  lcd.drawString("CYD", 16, 22);
  lcd.setTextDatum(middle_right);
  lcd.setTextColor(GH_MUTED, GH_BG);
  lcd.setTextSize(1);
  lcd.drawString("main", 226, 24);
  lcd.fillRect(0, 44, 240, 1, GH_BORDER);
  lcd.fillCircle(8, 22, 3, GH_GREEN);

  int pages = (HOME_ITEMS + HOME_ROWS - 1) / HOME_ROWS;
  if (homePage >= pages) homePage = pages - 1;
  for (int r = 0; r < HOME_ROWS; r++) {
    int idx = homePage * HOME_ROWS + r;
    if (idx >= HOME_ITEMS) break;
    int y = ROW_TOP + r * ROW_H;
    lcd.setTextDatum(middle_left);
    lcd.setTextColor(GH_BLUE, GH_BG);
    lcd.setTextSize(2);
    lcd.drawString(homeLabels[idx], 20, y + ROW_H / 2);
    lcd.setTextDatum(middle_right);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.drawString(">", 226, y + ROW_H / 2);
    lcd.fillRect(0, y + ROW_H - 1, 240, 1, GH_BORDER);
  }

  drawPageArrows(homePage, pages);

  lcd.setTextDatum(bottom_left);
  lcd.setTextSize(1);
  lcd.setTextColor(GH_MUTED, GH_BG);
  lcd.drawString(WiFi.SSID() + "  " + String(WiFi.RSSI()) + "dBm", 16, 316);
  lcd.setTextDatum(bottom_right);
  char tbuf[16] = "--:--:--";
  struct tm ti;
  if (getLocalTime(&ti, 0)) strftime(tbuf, sizeof(tbuf), "%H:%M:%S", &ti);
  lcd.drawString(tbuf, 226, 316);
}

void snapScroll() {
  int r = (scrollY + CELL_H / 2) / CELL_H;
  scrollY = r * CELL_H;
  clampScroll();
}

void drawSliderEx(int y, int val, int maxv, const char *label, const char *valStr) {
  lcd.setTextDatum(middle_left);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(GH_MUTED, GH_BG);
  lcd.drawString(label, 14, y - 24);
  lcd.setTextDatum(middle_right);
  lcd.setTextColor(GH_BLUE, GH_BG);
  lcd.drawString(valStr, 226, y - 24);
  int x0 = 20, w = 200;
  lcd.fillRect(x0, y, w, 8, GH_CARD);
  int fill = maxv ? (int)((int64_t)val * w / maxv) : 0;
  if (fill > w) fill = w;
  lcd.fillRect(x0, y, fill, 8, GH_BLUE);
  lcd.fillCircle(x0 + fill, y + 4, 8, GH_BLUE);
}

void drawSlider(int y, int val, int maxv, const char *label) {
  char b[8];
  snprintf(b, sizeof(b), "%d", val);
  drawSliderEx(y, val, maxv, label, b);
}

void drawSettingsPage0() {
  lcd.fillScreen(GH_BG);
  drawHeader("General");
  drawSlider(104, brightness, 255, "Brightness");
  char sb[16];
  if (sleepOpts[sleepIdx] == 0) snprintf(sb, sizeof(sb), "Off");
  else snprintf(sb, sizeof(sb), "%u min", (unsigned)sleepOpts[sleepIdx]);
  drawSliderEx(176, sleepIdx, 4, "PowerOff", sb);
  char sb2[16];
  if (screenOpts[screenIdx] == 0) snprintf(sb2, sizeof(sb2), "Off");
  else snprintf(sb2, sizeof(sb2), "%u min", (unsigned)screenOpts[screenIdx]);
  drawSliderEx(248, screenIdx, 4, "AutoOff", sb2);
  drawSettingsPager();
}

void drawWifiIcon(int cx, int cy, bool on) {
  uint16_t col = on ? GH_GREEN : GH_MUTED;
  int by = cy + 9;
  lcd.fillCircle(cx, by, 4, col);
  lcd.fillArc(cx, by, 8, 11, 215, 325, col);
  lcd.fillArc(cx, by, 14, 17, 215, 325, col);
  lcd.fillArc(cx, by, 20, 23, 215, 325, col);
}

void drawHotspotIcon(int cx, int cy, bool on) {
  uint16_t col = on ? GH_GREEN : GH_MUTED;
  const int segs[8] = {135, 180, 180, 270, 270, 360, 0, 45};
  int rr[3] = {19, 13, 7};
  for (int k = 0; k < 3; k++) {
    for (int s = 0; s < 4; s++) {
      lcd.fillArc(cx, cy, rr[k] - 3, rr[k], segs[s * 2], segs[s * 2 + 1], col);
    }
  }
  lcd.fillCircle(cx, cy, 4, col);
}

void drawSettingsPage1() {
  lcd.fillScreen(GH_BG);
  drawHeader("Network");

  lcd.fillRoundRect(10, 60, 220, 64, 10, GH_CARD);
  drawWifiIcon(44, 92, wifiOn);
  lcd.setTextDatum(middle_left);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_MUTED, GH_CARD);
  lcd.drawString("WiFi", 74, 78);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(GH_TEXT, GH_CARD);
  String cur = !wifiOn ? String("off") : ((WiFi.status() == WL_CONNECTED) ? WiFi.SSID() : String("not connected"));
  lcd.drawString(cutUtf8(cur, 9), 74, 100);
  lcd.fillRoundRect(194, 74, 32, 36, 6, GH_DARK);
  lcd.setTextDatum(middle_center);
  lcd.setTextColor(GH_BLUE, GH_DARK);
  lcd.drawString(">", 210, 92);

  lcd.fillRoundRect(10, 136, 220, 64, 10, GH_CARD);
  drawHotspotIcon(44, 168, apEnabled);
  lcd.setTextDatum(middle_left);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_MUTED, GH_CARD);
  lcd.drawString("Hotspot", 74, 154);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(apEnabled ? GH_GREEN : GH_TEXT, GH_CARD);
  lcd.drawString(apEnabled ? "ON" : "OFF", 74, 176);
  lcd.fillRoundRect(194, 150, 32, 36, 6, GH_DARK);
  lcd.setTextDatum(middle_center);
  lcd.setTextColor(GH_BLUE, GH_DARK);
  lcd.drawString(">", 210, 168);

  lcd.fillRoundRect(10, 214, 220, 48, 10, GH_CARD);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(GH_TEXT, GH_CARD);
  lcd.drawString("Screen off", 120, 238);
  drawSettingsPager();
}

void drawApHotspot() {
  lcd.fillScreen(GH_BG);
  drawHeader("Hotspot");
  drawBackButton();
  lcd.fillRoundRect(60, 56, 120, 40, 20, apEnabled ? GH_GREEN : GH_CARD);
  lcd.fillCircle(apEnabled ? 160 : 80, 76, 16, TFT_WHITE);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(apEnabled ? GH_BG : GH_MUTED, apEnabled ? GH_GREEN : GH_CARD);
  lcd.drawString(apEnabled ? "ON" : "OFF", apEnabled ? 96 : 136, 76);

  lcd.fillRoundRect(10, 108, 220, 150, 10, GH_CARD);
  lcd.setTextDatum(top_left);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_MUTED, GH_CARD);
  lcd.drawString("SSID", 20, 118);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(GH_TEXT, GH_CARD);
  lcd.drawString(AP_SSID, 20, 138);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_MUTED, GH_CARD);
  lcd.drawString("Password", 20, 166);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(GH_TEXT, GH_CARD);
  lcd.drawString(AP_PASS, 20, 186);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_MUTED, GH_CARD);
  lcd.drawString("AP IP", 20, 214);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(GH_BLUE, GH_CARD);
  lcd.drawString(apEnabled ? WiFi.softAPIP().toString() : "off", 20, 234);
}

void drawSettingsPager() {
  drawPageArrows(setPage, 3);
}


void drawSettingsPage2() {
  lcd.fillScreen(GH_BG);
  drawHeader("About");
  drawAboutBody();
  drawPageArrows(setPage, 3);
}

void drawSettingsPage() {
  if (setPage == 0) drawSettingsPage0();
  else if (setPage == 1) drawSettingsPage1();
  else drawSettingsPage2();
}

void drawAboutPage() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("About");
  drawAboutBody();
}

void drawAboutBody() {
  lcd.pushImage((240 - DS_LOGO_W) / 2, 58, DS_LOGO_W, DS_LOGO_H, DS_LOGO_BLUE);

  lcd.setTextDatum(top_center);
  lcd.setTextColor(GH_TEXT, GH_BG);
  lcd.setTextSize(F_MAIN);
  lcd.drawString("DeepSeek CYD", 120, 186);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_MUTED, GH_BG);
  lcd.drawString("ESP32-2432S028R", 120, 212);
  lcd.drawString("balance + SD video player", 120, 228);

  char u[40];
  snprintf(u, sizeof(u), "uptime %lus", (unsigned long)(millis() / 1000));
  lcd.drawString(u, 120, 244);
}

const int gpioPins[] = {22, 27, 35};
const char *gpioNames[] = {"IO22", "IO27", "IO35"};
#define GPIO_COUNT 3
uint8_t gpioMode[GPIO_COUNT] = {0, 0, 1};   // 0 = OUT, 1 = IN
uint8_t gpioState[GPIO_COUNT] = {0, 0, 0};
bool gpioInputOnly(int i) { return gpioPins[i] == 34 || gpioPins[i] == 35; }

const int rgbPins[3] = {4, 16, 17};
uint8_t rgbLevel[3] = {0, 0, 0};

void drawColorSlider(int y, const char *label, uint8_t val, uint16_t col) {
  lcd.setTextDatum(middle_left);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(GH_MUTED, GH_BG);
  lcd.drawString(label, 14, y - 22);
  lcd.setTextDatum(middle_right);
  lcd.setTextColor(col, GH_BG);
  char b[8];
  snprintf(b, sizeof(b), "%u", val);
  lcd.drawString(b, 226, y - 22);
  int x0 = 20, w = 200;
  lcd.fillRect(x0, y, w, 10, GH_CARD);
  int fill = (int)val * w / 255;
  lcd.fillRect(x0, y, fill, 10, col);
  lcd.fillCircle(x0 + fill, y + 5, 9, col);
}

void drawGpioPage() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("GPIO");
  const int pitch = 34;
  for (int i = 0; i < GPIO_COUNT; i++) {
    int y = 46 + i * pitch;
    lcd.setTextDatum(middle_left);
    lcd.setTextSize(F_MAIN);
    lcd.setTextColor(GH_TEXT, GH_BG);
    lcd.drawString(gpioNames[i], 10, y + 15);

    lcd.fillRoundRect(78, y, 44, 30, 6, GH_CARD);
    lcd.setTextDatum(middle_center);
    lcd.setTextSize(F_SMALL);
    lcd.setTextColor(GH_TEXT, GH_CARD);
    lcd.drawString(gpioMode[i] ? "IN" : "OUT", 100, y + 15);

    bool hi = gpioMode[i] ? (digitalRead(gpioPins[i]) == HIGH) : gpioState[i];
    uint16_t bg = hi ? GH_GREEN : 0x0841;
    lcd.fillRoundRect(126, y, 106, 30, 6, bg);
    lcd.setTextColor(hi ? GH_BG : GH_MUTED, bg);
    lcd.drawString(hi ? "HIGH  1" : "LOW  0", 179, y + 15);
  }

  lcd.fillRoundRect(14, 200, 212, 40, 8, GH_CARD);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(GH_BLUE, GH_CARD);
  lcd.drawString("RGB LED  >", 120, 220);

  lcd.fillRoundRect(14, 252, 212, 40, 8, GH_CARD);
  lcd.setTextColor(GH_GREEN, GH_CARD);
  lcd.drawString("Signal  >", 120, 272);

  lcd.setTextDatum(bottom_center);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_MUTED, GH_BG);
  lcd.drawString("tap MODE / level", 120, 316);
}

float rgbH = 0, rgbS = 1.0f, rgbV = 1.0f;
#define RWHEEL_CX 120
#define RWHEEL_CY 134
#define RWHEEL_R 54

void hsv2rgb(float h, float s, float v, float &r, float &g, float &b) {
  float hh = h * 6.0f;
  int i = (int)hh;
  float f = hh - i;
  float p = v * (1 - s);
  float q = v * (1 - s * f);
  float t = v * (1 - s * (1 - f));
  switch (i % 6) {
    case 0: r = v; g = t; b = p; break;
    case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break;
    case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break;
    default: r = v; g = p; b = q; break;
  }
}

void applyRgb() {
  float r, g, b;
  hsv2rgb(rgbH, rgbS, rgbV, r, g, b);
  rgbLevel[0] = (uint8_t)(r * 255.0f);
  rgbLevel[1] = (uint8_t)(g * 255.0f);
  rgbLevel[2] = (uint8_t)(b * 255.0f);
  for (int k = 0; k < 3; k++) ledcWrite(k, 255 - rgbLevel[k]);
}

void drawColorWheel() {
  for (int dy = -RWHEEL_R; dy <= RWHEEL_R; dy++) {
    for (int dx = -RWHEEL_R; dx <= RWHEEL_R; dx++) {
      int d2 = dx * dx + dy * dy;
      if (d2 > RWHEEL_R * RWHEEL_R) continue;
      float d = sqrtf((float)d2) / (float)RWHEEL_R;
      float a = atan2f((float)dy, (float)dx);
      float h = (a + PI) / (2.0f * PI);
      float r, g, b;
      hsv2rgb(h, d, 1.0f, r, g, b);
      lcd.drawPixel(RWHEEL_CX + dx, RWHEEL_CY + dy,
                    lcd.color565((int)(r * 255), (int)(g * 255), (int)(b * 255)));
    }
  }
}

void drawRgbPage() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("RGB");
  drawColorWheel();

  {
    float ang = rgbH * 2.0f * PI - PI;
    int px = RWHEEL_CX + (int)(cosf(ang) * rgbS * RWHEEL_R);
    int py = RWHEEL_CY + (int)(sinf(ang) * rgbS * RWHEEL_R);
    lcd.drawCircle(px, py, 7, TFT_BLACK);
    lcd.drawCircle(px, py, 6, TFT_WHITE);
    lcd.drawLine(px - 10, py, px - 3, py, TFT_BLACK);
    lcd.drawLine(px - 10, py, px - 3, py, TFT_WHITE);
    lcd.drawLine(px + 3, py, px + 10, py, TFT_WHITE);
    lcd.drawLine(px, py - 10, px, py - 3, TFT_WHITE);
    lcd.drawLine(px, py + 3, px, py + 10, TFT_WHITE);
  }

  // value slider
  lcd.setTextDatum(middle_left);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_MUTED, GH_BG);
  lcd.drawString("V", 12, 199);
  int x0 = 26, w = 190;
  lcd.fillRect(x0, 194, w, 10, GH_CARD);
  int fill = (int)(rgbV * w);
  lcd.fillRect(x0, 194, fill, 10, GH_BLUE);
  lcd.fillCircle(x0 + fill, 199, 8, GH_BLUE);

  // presets
  const uint16_t cols[6] = {0xF800, 0xFFE0, 0x07E0, 0x07FF, 0x001F, 0xF81F};
  for (int k = 0; k < 6; k++) {
    int x = 14 + k * 36;
    lcd.fillRoundRect(x, 214, 30, 30, 5, cols[k]);
    lcd.drawRoundRect(x, 214, 30, 30, 5, GH_BORDER);
  }

  // off button
  lcd.fillRoundRect(20, 254, 200, 34, 8, GH_CARD);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(GH_TEXT, GH_CARD);
  lcd.drawString("All off", 120, 271);

  // current color swatch
  float r, g, b;
  hsv2rgb(rgbH, rgbS, rgbV, r, g, b);
  lcd.fillRoundRect(20, 294, 200, 20, 5,
                    lcd.color565((int)(r * 255), (int)(g * 255), (int)(b * 255)));
}

#define WAVE_IN 35
#define WAVE_OUT 22
const int wavePins[] = {34, 35, 27, 22};
#define WAVEPIN_COUNT 4
int wavePinIdx = 1;
const int waveOutPins[] = {22, 27};
#define WAVEOUT_COUNT 2
int waveOutIdx = 0;
int waveDuty = 512;
int waveMode = 0;
float waveFreq = 1000.0f;
bool waveOutOn = false;
bool wavePinPick = false;
uint8_t waveBuf[200];
int waveN = 0;

void sampleWave() {
  waveN = 0;
  int pin = wavePins[wavePinIdx];
  for (int i = 0; i < 200; i++) {
    int v = analogRead(pin);
    waveBuf[waveN++] = (uint8_t)(v >> 4);
    delayMicroseconds(1500);
  }
  Serial.println("wave sampled");
}

void waveOutputStart() {
  ledcSetup(3, (uint32_t)waveFreq, 10);
  ledcAttachPin(waveOutPins[waveOutIdx], 3);
  ledcWriteTone(3, (uint32_t)waveFreq);
  ledcWrite(3, waveDuty);
}

int pinPickY = 100;

void drawPinPick() {
  int n = waveMode == 0 ? WAVEPIN_COUNT : WAVEOUT_COUNT;
  int h = 34 + n * 22;
  int y0 = 160 - h / 2;
  pinPickY = y0;
  lcd.fillRoundRect(40, y0, 160, h, 10, GH_CARD);
  lcd.drawRoundRect(40, y0, 160, h, 10, GH_BORDER);
  lcd.setTextDatum(top_center);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_MUTED, GH_CARD);
  lcd.drawString("select pin", 120, y0 + 8);
  const int *arr = waveMode == 0 ? wavePins : waveOutPins;
  for (int i = 0; i < n; i++) {
    int y = y0 + 28 + i * 22;
    char b[12];
    snprintf(b, sizeof(b), "IO%d", arr[i]);
    lcd.fillRoundRect(60, y, 120, 20, 5, GH_BG);
    lcd.setTextDatum(middle_center);
    lcd.setTextSize(F_SMALL);
    lcd.setTextColor(GH_TEXT, GH_BG);
    lcd.drawString(b, 120, y + 10);
  }
}

void drawWavePage() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("Signal");

  lcd.fillRoundRect(14, 44, 100, 22, 6, waveMode == 0 ? GH_BLUE : GH_CARD);
  lcd.fillRoundRect(126, 44, 100, 22, 6, waveMode == 1 ? GH_BLUE : GH_CARD);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(waveMode == 0 ? GH_BG : GH_TEXT, waveMode == 0 ? GH_BLUE : GH_CARD);
  lcd.drawString("INPUT", 64, 55);
  lcd.setTextColor(waveMode == 1 ? GH_BG : GH_TEXT, waveMode == 1 ? GH_BLUE : GH_CARD);
  lcd.drawString("OUTPUT", 176, 55);

  if (waveMode == 0) {
    char pb[24];
    snprintf(pb, sizeof(pb), "Pin IO%d  v", wavePins[wavePinIdx]);
    lcd.fillRoundRect(8, 70, 224, 20, 5, GH_CARD);
    lcd.setTextDatum(middle_center);
    lcd.setTextSize(F_SMALL);
    lcd.setTextColor(GH_TEXT, GH_CARD);
    lcd.drawString(pb, 120, 80);

    lcd.fillRect(10, 96, 220, 116, 0x0000);
    lcd.drawRect(10, 96, 220, 116, GH_BORDER);
    for (int i = 1; i < waveN; i++) {
      int y0 = 96 + 116 - waveBuf[i - 1] * 116 / 255;
      int y1 = 96 + 116 - waveBuf[i] * 116 / 255;
      lcd.drawLine(10 + i - 1, y0, 10 + i, y1, GH_GREEN);
    }
    lcd.fillRoundRect(14, 258, 100, 48, 8, GH_CARD);
    lcd.fillRoundRect(126, 258, 100, 48, 8, GH_BLUE);
    lcd.setTextDatum(middle_center);
    lcd.setTextSize(F_MAIN);
    lcd.setTextColor(GH_TEXT, GH_CARD);
    lcd.drawString("Sample", 64, 282);
    lcd.setTextColor(GH_BG, GH_BLUE);
    lcd.drawString("Save txt", 176, 282);
  } else {
    char ob[24];
    snprintf(ob, sizeof(ob), "Pin IO%d  v", waveOutPins[waveOutIdx]);
    lcd.fillRoundRect(8, 70, 224, 20, 5, GH_CARD);
    lcd.setTextDatum(middle_center);
    lcd.setTextSize(F_SMALL);
    lcd.setTextColor(GH_TEXT, GH_CARD);
    lcd.drawString(ob, 120, 80);

    lcd.setTextDatum(middle_center);
    lcd.setTextSize(2);
    lcd.setTextColor(GH_TEXT, GH_BG);
    char fb[24];
    snprintf(fb, sizeof(fb), "%d Hz", (int)waveFreq);
    lcd.drawString(fb, 120, 118);
    lcd.fillRoundRect(30, 138, 50, 44, 8, GH_CARD);
    lcd.fillRoundRect(160, 138, 50, 44, 8, GH_CARD);
    lcd.setTextDatum(middle_center);
    lcd.setTextSize(2);
    lcd.setTextColor(GH_TEXT, GH_CARD);
    lcd.drawString("-", 55, 160);
    lcd.drawString("+", 185, 160);

    char db[24];
    snprintf(db, sizeof(db), "duty %d / 1024", waveDuty);
    lcd.setTextDatum(middle_left);
    lcd.setTextSize(F_SMALL);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.drawString(db, 12, 196);
    int x0 = 12, w = 216;
    lcd.fillRect(x0, 206, w, 12, GH_CARD);
    int fill = (int)((int64_t)waveDuty * w / 1024);
    if (fill > w) fill = w;
    lcd.fillRect(x0, 206, fill, 12, GH_GREEN);

    lcd.fillRoundRect(70, 244, 100, 60, 8, waveOutOn ? TFT_RED : GH_BLUE);
    lcd.setTextDatum(middle_center);
    lcd.setTextSize(F_MAIN);
    lcd.setTextColor(GH_BG, waveOutOn ? TFT_RED : GH_BLUE);
    lcd.drawString(waveOutOn ? "STOP" : "START", 120, 274);
  }
}

void drawMusicPage() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("Music");
  int total = musicCount + 1;
  int pages = (total + LIST_ROWS - 1) / LIST_ROWS;
  if (pages < 1) pages = 1;
  if (musicPage >= pages) musicPage = pages - 1;
  if (musicCount == 0) {
    lcd.setTextDatum(top_left);
    lcd.setTextSize(F_SMALL);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.drawString("(no mp3)", 14, 60);
  }
  for (int r = 0; r < LIST_ROWS; r++) {
    int idx = musicPage * LIST_ROWS + r;
    if (idx >= total) break;
    int y = LIST_TOP + r * LIST_PITCH;
    if (idx == 0) {
      // Playlist entry at top
      lcd.fillRoundRect(8, y, 224, CARD_H, 8, GH_CARD);
      lcd.drawRoundRect(8, y, 224, CARD_H, 8, GH_BORDER);
      int cx = 28, cy = y + CARD_H / 2;
      lcd.fillCircle(cx, cy, 14, GH_BLUE);
      lcd.fillTriangle(cx - 4, cy - 7, cx - 4, cy + 7, cx + 6, cy, GH_BG);
      lcd.setTextDatum(middle_left);
      lcd.setTextColor(GH_TEXT, GH_CARD);
      lcd.setFont(&fonts::efontCN_16);
      lcd.setTextSize(1);
      lcd.drawString("Playlist  >", 50, y + 14);
      lcd.setFont(&fonts::Font0);
    } else {
      drawMediaCard(y, musicNames[idx - 1], 1, musicSizes[idx - 1]);
    }
  }
  drawPageArrows(musicPage, pages);
}

void powerOffNow();

void playListFrom(int start) {
  if (start < 0 || start >= plCount) return;
  mp3Chain = true;
  bool stopped = false;
  int i = start;
  while (i < plCount) {
    Serial.printf("playlist %d/%d: %s\n", i + 1, plCount, playlist[i].c_str());
    lcd.setRotation(rot);
    lcd.fillScreen(GH_BG);
    drawHeader("Music");
    lcd.setTextDatum(top_left);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.setTextSize(F_SMALL);
    char sb[40];
    snprintf(sb, sizeof(sb), "%d/%d", i + 1, plCount);
    lcd.drawString(sb, 14, 60);
    lcd.drawString(baseName(playlist[i]), 14, 80);
    delay(400);
    mp3StopChain = false;
    mp3Queue = playlist;
    mp3QueueCount = plCount;
    mp3QueuePos = i;
    mp3QueueIsMusic = false;
    mp3File(playlist[i].startsWith("/") ? playlist[i] : (String(MEDIA_DIR) + "/" + playlist[i]));
    if (mp3StopChain) { stopped = true; break; }
    i += mp3Step;
    mp3Step = 1;
    if (i < 0) i = (mp3LoopMode == 2) ? plCount - 1 : 0;
    if (i >= plCount && mp3LoopMode == 2) i = 0;
  }
  mp3Queue = nullptr;
  mp3QueueCount = 0;
  mp3QueuePos = -1;
  mp3Chain = false;
  if (stopped) {
    page = PAGE_PLAYLIST;
    drawPlaylistPage();
  } else {
    powerOffNow();
  }
}

void drawPlaylistPage() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("Playlist");
  int pages = (plCount + LIST_ROWS - 1) / LIST_ROWS;
  if (pages < 1) pages = 1;
  if (plPage >= pages) plPage = pages - 1;
  if (plCount == 0) {
    lcd.setTextDatum(top_left);
    lcd.setTextSize(F_SMALL);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.drawString("(empty) hold a song to add", 14, 60);
  }
  for (int r = 0; r < LIST_ROWS; r++) {
    int idx = plPage * LIST_ROWS + r;
    if (idx >= plCount) break;
    int y = LIST_TOP + r * LIST_PITCH;
      drawMediaCard(y, baseName(playlist[idx]), 1, 0);
  }
  drawPageArrows(plPage, pages);
}

String noteText = "";
String noteFile = NOTE_FILE;
int noteCaret = 0;

bool imeMode = false;
bool kbdHidden = false;
String nameBuf = "";
String passBuf = "";
String wifiTarget = "";
String imeBuf = "";
String imeCand = "";
int imePage = 0;

int pinyinLookup(const String &py, String &out) {
  out = "";
  if (py.length() == 0) return 0;
  String key = "\n" + py + "|";
  const char *m = strstr(PYDICT, key.c_str());
  const char *p = nullptr;
  if (m) p = m + key.length();
  else if (strncmp(PYDICT, py.c_str(), py.length()) == 0 && PYDICT[py.length()] == '|')
    p = PYDICT + py.length() + 1;
  else return 0;
  while (*p && *p != '\n') out += *p++;
  return (int)out.length() / 3;
}

void imeUpdate() {
  imePage = 0;
  pinyinLookup(imeBuf, imeCand);
}

void noteInsertStr(const String &s) {
  if (noteText.length() + s.length() > 400) return;
  noteText = noteText.substring(0, noteCaret) + s + noteText.substring(noteCaret);
  noteCaret += s.length();
}

void imePick(int k) {
  int n = (int)imeCand.length() / 3;
  if (k < 0 || k >= n) return;
  String ch = imeCand.substring(k * 3, k * 3 + 3);
  if (page == PAGE_NOTE) {
    noteInsertStr(ch);
  } else if (page == PAGE_NOTENAME || page == PAGE_FILENAME) {
    if ((int)nameBuf.length() + 3 <= 30) nameBuf += ch;
  } else if (page == PAGE_WIFIPASS) {
    if ((int)passBuf.length() + 3 <= 32) passBuf += ch;
  }
  imeBuf = "";
  imeCand = "";
}

// draw IME toggle + candidate bar (for name/filename pages)
void drawImeOverlay(int barY, int togY) {
  if (imeBuf.length() > 0 && imeMode) {
    lcd.fillRect(0, barY, 240, 30, GH_BG);
    lcd.fillRoundRect(2, barY + 1, 22, 26, 4, GH_CARD);
    lcd.fillRoundRect(216, barY + 1, 22, 26, 4, GH_CARD);
    lcd.setTextDatum(middle_center);
    lcd.setTextSize(F_SMALL);
    lcd.setTextColor(GH_TEXT, GH_CARD);
    lcd.drawString("<", 13, barY + 14);
    lcd.drawString(">", 227, barY + 14);
    int n = (int)imeCand.length() / 3;
    int st = imePage * 6;
    for (int k = 0; k < 6; k++) {
      int idx = st + k;
      if (idx >= n) break;
      int x = 28 + k * 30;
      lcd.fillRoundRect(x, barY + 1, 28, 26, 4, GH_CARD);
      lcd.setFont(&fonts::efontCN_16);
      lcd.setTextDatum(middle_center);
      lcd.setTextSize(1);
      lcd.setTextColor(GH_TEXT, GH_CARD);
      lcd.drawString(imeCand.substring(idx * 3, idx * 3 + 3), x + 14, barY + 14);
      lcd.setFont(&fonts::Font0);
    }
    lcd.setTextSize(F_SMALL);
  }
  lcd.fillRoundRect(6, togY, 58, 24, 6, imeMode ? GH_GREEN : GH_CARD);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(imeMode ? GH_BG : GH_TEXT, imeMode ? GH_GREEN : GH_CARD);
  lcd.drawString("IME", 35, togY + 12);
}
const char *kbdABC[4]   = {"qwertyuiop", "asdfghjkl", "zxcvbnm", ".,?!'\"-_"};
const char *kbdABC_U[4] = {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM", ".,?!'\"-_"};
const char *kbdSYM[4]   = {"1234567890", "-/:;()$&@\"", ".,?!'#%+=", "~`[]{}<>\\|"};
int kbdLayout = 0;   // 0 = abc, 1 = sym
bool kbdShift = false;
#define KBD_KY 168
#define KBD_KH 28
#define KBD_KW 24

const char *kbdRow(int r) {
  if (kbdLayout == 1) return kbdSYM[r];
  return kbdShift ? kbdABC_U[r] : kbdABC[r];
}

int kbdHit(int32_t tx, int32_t ty) {
  for (int r = 0; r < 4; r++) {
    const char *row = kbdRow(r);
    int len = strlen(row);
    int x0 = (240 - len * KBD_KW) / 2;
    int y = KBD_KY + r * (KBD_KH + 2);
    if (ty >= y && ty <= y + KBD_KH) {
      int c = (tx - x0) / KBD_KW;
      if (tx >= x0 && c >= 0 && c < len) return r * 10 + c;
      return -1;
    }
  }
  int by = KBD_KY + 4 * (KBD_KH + 2);
  if (ty >= by && ty <= by + 30) {
    if (tx <= 52) return 100;    // space
    if (tx <= 84) return 101;    // ret
    if (tx <= 120) return 102;   // del
    if (tx <= 158) return 104;   // layout
    if (tx <= 196) return 105;   // shift
    return 103;                  // save
  }
  return -1;
}

int kbdAction(int id, char *ch) {
  if (id >= 0 && id <= 39) { *ch = kbdRow(id / 10)[id % 10]; return 1; }
  if (id == 100) return 2;
  if (id == 101) return 3;
  if (id == 102) return 4;
  if (id == 103) return 5;
  if (id == 104) return 6;
  if (id == 105) return 7;
  return 0;
}

int kbdProcess(int32_t tx, int32_t ty, bool now, char *ch) {
  static bool down = false;
  static int curKey = -1;
  static uint32_t tDown = 0, tRepeat = 0;
  if (now && !down) {
    down = true;
    curKey = kbdHit(tx, ty);
    tDown = tRepeat = millis();
    return kbdAction(curKey, ch);
  }
  if (!now) {
    down = false;
    curKey = -1;
    return 0;
  }
  if (curKey >= 0 && curKey <= 39 && millis() - tDown > 450 && millis() - tRepeat > 90) {
    tRepeat = millis();
    return kbdAction(curKey, ch);
  }
  return 0;
}

void drawKeyboard() {
  for (int r = 0; r < 4; r++) {
    const char *row = kbdRow(r);
    int len = strlen(row);
    int x0 = (240 - len * KBD_KW) / 2;
    for (int c = 0; c < len; c++) {
      int x = x0 + c * KBD_KW;
      lcd.fillRoundRect(x + 1, KBD_KY + r * (KBD_KH + 2), KBD_KW - 2, KBD_KH, 4, GH_CARD);
      lcd.setTextDatum(middle_center);
      lcd.setTextColor(GH_TEXT, GH_CARD);
      lcd.setTextSize(1);
      char ch[2] = {row[c], 0};
      lcd.drawString(ch, x + KBD_KW / 2, KBD_KY + r * (KBD_KH + 2) + KBD_KH / 2);
    }
  }
  int by = KBD_KY + 4 * (KBD_KH + 2);
  lcd.fillRoundRect(8, by, 44, 30, 6, GH_CARD);
  lcd.fillRoundRect(54, by, 30, 30, 6, GH_CARD);
  lcd.fillRoundRect(86, by, 34, 30, 6, GH_CARD);
  lcd.fillRoundRect(122, by, 36, 30, 6, kbdLayout ? GH_BLUE : GH_CARD);
  lcd.fillRoundRect(160, by, 36, 30, 6, kbdShift ? GH_BLUE : GH_CARD);
  lcd.fillRoundRect(198, by, 34, 30, 6, GH_BLUE);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_TEXT, GH_CARD);
  lcd.drawString("space", 30, by + 15);
  lcd.drawString("ret", 69, by + 15);
  lcd.drawString("del", 103, by + 15);
  lcd.setTextColor(kbdLayout ? GH_BG : GH_TEXT, kbdLayout ? GH_BLUE : GH_CARD);
  lcd.drawString(kbdLayout ? "123" : "abc", 140, by + 15);
  lcd.setTextColor(kbdShift ? GH_BG : GH_TEXT, kbdShift ? GH_BLUE : GH_CARD);
  lcd.drawString("SH", 178, by + 15);
  lcd.setTextColor(GH_BG, GH_BLUE);
  lcd.drawString("SAVE", 215, by + 15);
}

void noteInsert(char c) {
  if (noteText.length() >= 400) return;
  noteText = noteText.substring(0, noteCaret) + c + noteText.substring(noteCaret);
  noteCaret++;
}

void noteBackspace() {
  if (noteCaret <= 0) return;
  int s = noteCaret - 1;
  while (s > 0 && ((unsigned char)noteText[s] & 0xC0) == 0x80) s--;
  noteText.remove(s, noteCaret - s);
  noteCaret = s;
}

void drawNotePage() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader(noteFile.c_str());
  lcd.fillRect(0, 46, 240, kbdHidden ? 268 : 118, GH_DARK);

  if (noteCaret < 0) noteCaret = 0;
  if (noteCaret > (int)noteText.length()) noteCaret = noteText.length();

  const int MAXL = kbdHidden ? 16 : 7;
  const int NW = 14;
  static String lines[220];
  int lc = 0;
  {
    String cur = "";
    int cnt = 0;
    for (int i = 0; i < (int)noteText.length(); i++) {
      char c = noteText[i];
      unsigned char uc = (unsigned char)c;
      bool lead = ((uc & 0xC0) != 0x80);
      if (c == '\n') { if (lc < 220) lines[lc++] = cur; cur = ""; cnt = 0; continue; }
      if (lead && cnt >= NW) { if (lc < 220) lines[lc++] = cur; cur = ""; cnt = 0; }
      cur += c;
      if (lead) cnt++;
    }
    if (lc < 220) lines[lc++] = cur;
  }

  int caretLine = 0, caretCol = 0;
  {
    int line = 0, col = 0;
    for (int i = 0; i < (int)noteText.length(); i++) {
      if (i == noteCaret) break;
      char c = noteText[i];
      unsigned char uc = (unsigned char)c;
      bool lead = ((uc & 0xC0) != 0x80);
      if (c == '\n') { line++; col = 0; continue; }
      if (lead) { col++; if (col >= NW) { line++; col = 0; } }
    }
    caretLine = line; caretCol = col;
  }

  int start = caretLine - (MAXL - 1);
  if (start < 0) start = 0;
  if (lc > 0 && start > lc - 1) start = lc - 1;

  lcd.setFont(&fonts::efontCN_16);
  lcd.setTextDatum(top_left);
  lcd.setTextSize(1);
  lcd.setTextColor(GH_TEXT, GH_DARK);
  int ty2 = 48;
  for (int i = 0; i < MAXL; i++) {
    int li = start + i;
    if (li >= lc) break;
    lcd.drawString(lines[li], 6, ty2);
    ty2 += 17;
  }
  if (caretLine >= start && caretLine < start + MAXL) {
    lcd.fillRect(6 + caretCol * 13, 48 + (caretLine - start) * 17, 2, 14, GH_BLUE);
  }
  lcd.setFont(&fonts::Font0);

  if (!kbdHidden) drawKeyboard();

  if (imeMode) {
    lcd.setTextDatum(middle_left);
    lcd.setTextSize(F_SMALL);
    lcd.setTextColor(GH_BLUE, GH_DARK);
    lcd.drawString("py:" + imeBuf, 6, 56);
    if (imeBuf.length() > 0) {
      int by = kbdHidden ? 284 : 132;
      lcd.fillRect(0, by, 240, 32, GH_BG);
      lcd.fillRoundRect(2, by + 3, 22, 26, 4, GH_CARD);
      lcd.fillRoundRect(216, by + 3, 22, 26, 4, GH_CARD);
      lcd.setTextDatum(middle_center);
      lcd.setTextSize(F_SMALL);
      lcd.setTextColor(GH_TEXT, GH_CARD);
      lcd.drawString("<", 13, by + 16);
      lcd.drawString(">", 227, by + 16);
      int n = (int)imeCand.length() / 3;
      int st = imePage * 6;
      for (int k = 0; k < 6; k++) {
        int idx = st + k;
        if (idx >= n) break;
        int x = 28 + k * 30;
        lcd.fillRoundRect(x, by + 3, 28, 26, 4, GH_CARD);
        lcd.setFont(&fonts::efontCN_16);
        lcd.setTextDatum(middle_center);
        lcd.setTextSize(1);
        lcd.setTextColor(GH_TEXT, GH_CARD);
        lcd.drawString(imeCand.substring(idx * 3, idx * 3 + 3), x + 14, by + 16);
        lcd.setFont(&fonts::Font0);
      }
      lcd.setTextSize(F_SMALL);
    }
  }

  lcd.fillRoundRect(86, 6, 40, 32, 6, kbdHidden ? GH_BLUE : GH_CARD);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(kbdHidden ? GH_BG : GH_TEXT, kbdHidden ? GH_BLUE : GH_CARD);
  lcd.drawString(kbdHidden ? "^" : "v", 106, 22);

  lcd.fillRoundRect(132, 6, 42, 32, 6, imeMode ? GH_GREEN : GH_CARD);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(imeMode ? GH_BG : GH_TEXT, imeMode ? GH_GREEN : GH_CARD);
  lcd.drawString("IME", 153, 22);

  lcd.fillRoundRect(176, 6, 30, 32, 6, GH_BLUE);
  lcd.fillRoundRect(208, 6, 28, 32, 6, GH_BLUE);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(GH_BG, GH_BLUE);
  lcd.drawString("<", 191, 22);
  lcd.drawString(">", 222, 22);
}

String calcExprStr = "";
bool calcErr = false;

double calcParseNum(const String &s, int &i) {
  while (i < (int)s.length() && s[i] == ' ') i++;
  bool neg = false;
  if (i < (int)s.length() && (s[i] == '-' || s[i] == '+')) { neg = (s[i] == '-'); i++; }
  int d0 = i;
  while (i < (int)s.length() && (isdigit((unsigned char)s[i]) || s[i] == '.')) i++;
  if (i == d0) { calcErr = true; return 0; }
  double v = s.substring(d0, i).toDouble();
  return neg ? -v : v;
}

double calcParseExpr(const String &s, int &i);

double calcParsePrimary(const String &s, int &i) {
  while (i < (int)s.length() && s[i] == ' ') i++;
  if (i < (int)s.length() && s[i] == '(') {
    i++;
    double v = calcParseExpr(s, i);
    while (i < (int)s.length() && s[i] == ' ') i++;
    if (i < (int)s.length() && s[i] == ')') i++; else calcErr = true;
    return v;
  }
  return calcParseNum(s, i);
}

double calcParseTerm(const String &s, int &i) {
  double v = calcParsePrimary(s, i);
  while (true) {
    while (i < (int)s.length() && s[i] == ' ') i++;
    if (i < (int)s.length() && (s[i] == '*' || s[i] == '/')) {
      char op = s[i++];
      double r = calcParsePrimary(s, i);
      if (op == '*') v *= r;
      else { if (r == 0) { calcErr = true; return 0; } v /= r; }
    } else break;
  }
  return v;
}

double calcParseExpr(const String &s, int &i) {
  double v = calcParseTerm(s, i);
  while (true) {
    while (i < (int)s.length() && s[i] == ' ') i++;
    if (i < (int)s.length() && (s[i] == '+' || s[i] == '-')) {
      char op = s[i++];
      double r = calcParseTerm(s, i);
      if (op == '+') v += r; else v -= r;
    } else break;
  }
  return v;
}

bool calcEval(const String &s, double &out) {
  calcErr = false;
  int i = 0;
  out = calcParseExpr(s, i);
  while (i < (int)s.length() && s[i] == ' ') i++;
  if (i != (int)s.length()) calcErr = true;
  return !calcErr;
}

const char *calcKeys[5][4] = {
  {"C", "del", "/", "*"},
  {"7", "8", "9", "-"},
  {"4", "5", "6", "+"},
  {"1", "2", "3", "="},
  {"0", ".", "(", ")"}
};

void drawCalcPage() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("Calc");

  lcd.fillRoundRect(8, 48, 224, 56, 8, GH_CARD);
  lcd.drawRoundRect(8, 48, 224, 56, 8, GH_BORDER);
  lcd.fillRoundRect(166, 5, 68, 34, 8, GH_BLUE);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_BG, GH_BLUE);
  lcd.drawString("y=f(x)", 200, 22);
  lcd.setTextDatum(bottom_right);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(GH_TEXT, GH_CARD);
  lcd.drawString(calcExprStr.length() ? calcExprStr : "0", 224, 78);

  double v = 0;
  if (calcExprStr.length() && calcEval(calcExprStr, v)) {
    char rb[24];
    snprintf(rb, sizeof(rb), "= %g", v);
    lcd.setTextDatum(bottom_right);
    lcd.setTextSize(F_SMALL);
    lcd.setTextColor(GH_BLUE, GH_CARD);
    lcd.drawString(rb, 224, 98);
  }

  for (int r = 0; r < 5; r++) {
    for (int c = 0; c < 4; c++) {
      int x = c * 60, y = 110 + r * 41;
      bool eq = (strcmp(calcKeys[r][c], "=") == 0);
      lcd.fillRoundRect(x + 3, y, 54, 37, 6, eq ? GH_BLUE : GH_CARD);
      lcd.setTextDatum(middle_center);
      lcd.setTextSize(F_MAIN);
      lcd.setTextColor(eq ? GH_BG : GH_TEXT, eq ? GH_BLUE : GH_CARD);
      const char *lbl = strcmp(calcKeys[r][c], "del") == 0 ? "<" : calcKeys[r][c];
      lcd.drawString(lbl, x + 30, y + 18);
    }
  }
}

int fnType[2] = {1, 0};   // 0 line,1 quad,2 sin,3 cos,4 tan,5 manual
float fc[2][3] = {{1, 0, 0}, {0, 1, 0}};
String fexpr[2] = {"x", "x"};
int gEdit = 0;
float gcx = 0, gcy = 0, gz = 1.0f;
String interText = "";
String fnInputBuf = "";
#define GX0 8
#define GY0 66
#define GW 224
#define GH 100

float fExprX = 0;
const char *pe;
int pi;
bool perr;
float peExpr();

void peSkip() { while (pe[pi] == ' ') pi++; }

float pePrimary() {
  peSkip();
  char c = pe[pi];
  if (c == '(') { pi++; float v = peExpr(); peSkip(); if (pe[pi] == ')') pi++; return v; }
  if (c == 'x' || c == 'X') { pi++; return fExprX; }
  if (!strncmp(pe + pi, "sin", 3)) { pi += 3; return sinf(pePrimary()); }
  if (!strncmp(pe + pi, "cos", 3)) { pi += 3; return cosf(pePrimary()); }
  if (!strncmp(pe + pi, "tan", 3)) { pi += 3; return tanf(pePrimary()); }
  if (!strncmp(pe + pi, "pi", 2)) { pi += 2; return 3.14159265358979f; }
  if (c == '-') { pi++; return -pePrimary(); }
  if (c == '+') { pi++; return pePrimary(); }
  int s = pi;
  while (isdigit((unsigned char)pe[pi]) || pe[pi] == '.') pi++;
  if (pi == s) { perr = true; return 0; }
  return atof(String(pe).substring(s, pi).c_str());
}

float pePow() {
  float v = pePrimary();
  peSkip();
  if (pe[pi] == '^') { pi++; v = powf(v, pePow()); }
  return v;
}

float peTerm() {
  float v = pePow();
  while (true) {
    peSkip();
    char c = pe[pi];
    if (c == '*') { pi++; v *= pePow(); }
    else if (c == '/') { pi++; float d = pePow(); v = (d == 0) ? 0 : v / d; }
    else break;
  }
  return v;
}

float peExpr() {
  float v = peTerm();
  while (true) {
    peSkip();
    char c = pe[pi];
    if (c == '+') { pi++; v += peTerm(); }
    else if (c == '-') { pi++; v -= peTerm(); }
    else break;
  }
  return v;
}

float evalExprX(const String &s, float x) {
  fExprX = x;
  pe = s.c_str();
  pi = 0;
  perr = false;
  float v = peExpr();
  return perr ? 0 : v;
}

float evalF(int i, float x) {
  const float *c = fc[i];
  switch (fnType[i]) {
    case 0: return c[0] * x + c[1];
    case 1: return c[0] * x * x + c[1] * x + c[2];
    case 2: return c[0] * sinf(c[1] * x + c[2]);
    case 3: return c[0] * cosf(c[1] * x + c[2]);
    case 4: return c[0] * tanf(c[1] * x + c[2]);
    case 5: return evalExprX(fexpr[i], x);
  }
  return 0;
}

const char *fnTypeName(int t) {
  static const char *n[6] = {"line", "quad", "sin", "cos", "tan", "manual"};
  return n[t];
}

const char *fnLabel(int t, int k) {
  static const char *L[3] = {"a", "b", "c"};
  static const char *K[3] = {"k", "b", "c"};
  static const char *T[3] = {"A", "B", "C"};
  if (t == 0) return K[k];
  if (t >= 2 && t <= 4) return T[k];
  return L[k];
}

String fmtNum(float v) {
  char b[28];
  if (fabsf(v - roundf(v)) < 0.01f) {
    snprintf(b, sizeof(b), "%d", (int)roundf(v));
    return String(b);
  }
  float r = v / PI;
  for (int q = 1; q <= 4; q++) {
    float pq = r * q;
    if (fabsf(pq - roundf(pq)) < 0.02f) {
      int p = (int)roundf(pq);
      if (q == 1) snprintf(b, sizeof(b), "%d\xCF\x80", p);
      else snprintf(b, sizeof(b), "%d\xCF\x80/%d", p, q);
      return String(b);
    }
  }
  for (int q = 2; q <= 8; q++) {
    float pq = v * q;
    if (fabsf(pq - roundf(pq)) < 0.01f) {
      snprintf(b, sizeof(b), "%d/%d", (int)roundf(pq), q);
      return String(b);
    }
  }
  snprintf(b, sizeof(b), "%+.2f", v);
  return String(b);
}

int fnNCoef(int t) {
  if (t == 0) return 2;
  if (t <= 4) return 3;
  return 0;
}

void graphMap(float x, float y, int &px, int &py) {
  float span = 20.0f / gz;
  float xmin = gcx - span * 0.5f;
  float ymax = gcy + span * 0.5f;
  px = GX0 + (int)((x - xmin) / span * GW);
  py = GY0 + (int)((ymax - y) / span * GH);
}

void findIntersections() {
  interText = "";
  int found = 0;
  char buf[40];
  float prevx = -10.0f, prevd = evalF(0, -10.0f) - evalF(1, -10.0f);
  for (float x = -9.9f; x <= 10.01f && found < 4; x += 0.1f) {
    float d = evalF(0, x) - evalF(1, x);
    if ((prevd < 0 && d > 0) || (prevd > 0 && d < 0)) {
      float a = prevx, b = x;
      float fa = evalF(0, a) - evalF(1, a);
      for (int it = 0; it < 30; it++) {
        float m = (a + b) * 0.5f;
        float dm = evalF(0, m) - evalF(1, m);
        if (fa * dm <= 0) b = m; else { a = m; fa = dm; }
      }
      float xm = (a + b) * 0.5f;
      float ym = evalF(0, xm);
      if (interText.length() < 60) {
        snprintf(buf, sizeof(buf), "(%+.2f,%+.2f) ", xm, ym);
        interText += buf;
      }
      found++;
    }
    prevx = x;
    prevd = d;
  }
  if (found == 0) interText = "no intersection";
}

void drawGraphPage() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("Graph");

  lcd.fillRoundRect(6, 44, 64, 20, 5, gEdit == 0 ? GH_BLUE : GH_CARD);
  lcd.fillRoundRect(74, 44, 64, 20, 5, gEdit == 1 ? TFT_ORANGE : GH_CARD);
  lcd.fillRoundRect(142, 44, 92, 20, 5, GH_CARD);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(gEdit == 0 ? GH_BG : GH_TEXT, gEdit == 0 ? GH_BLUE : GH_CARD);
  lcd.drawString("f(x)", 38, 54);
  lcd.setTextColor(gEdit == 1 ? GH_BG : GH_TEXT, gEdit == 1 ? TFT_ORANGE : GH_CARD);
  lcd.drawString("g(x)", 106, 54);
  lcd.setTextColor(GH_GREEN, GH_CARD);
  lcd.drawString(fnTypeName(fnType[gEdit]), 188, 54);

  lcd.fillRect(GX0, GY0, GW, GH, 0x0000);
  lcd.drawRect(GX0, GY0, GW, GH, GH_BORDER);
  float span = 20.0f / gz;
  float step = span / 10.0f;
  float xmin = gcx - span * 0.5f, xmax = gcx + span * 0.5f;
  float ymin = gcy - span * 0.5f, ymax = gcy + span * 0.5f;
  for (float gx = ceilf(xmin / step) * step; gx <= xmax; gx += step) {
    int px, py;
    graphMap(gx, 0, px, py);
    if (px >= GX0 && px <= GX0 + GW) lcd.drawLine(px, GY0, px, GY0 + GH, 0x18E3);
  }
  for (float gy = ceilf(ymin / step) * step; gy <= ymax; gy += step) {
    int px, py;
    graphMap(0, gy, px, py);
    if (py >= GY0 && py <= GY0 + GH) lcd.drawLine(GX0, py, GX0 + GW, py, 0x18E3);
  }
  if (0 >= ymin && 0 <= ymax) {
    int px, py;
    graphMap(0, 0, px, py);
    lcd.drawLine(GX0, py, GX0 + GW, py, GH_MUTED);
  }
  if (0 >= xmin && 0 <= xmax) {
    int px, py;
    graphMap(0, 0, px, py);
    lcd.drawLine(px, GY0, px, GY0 + GH, GH_MUTED);
  }

  for (int pass = 0; pass < 2; pass++) {
    uint16_t col = pass == 0 ? GH_BLUE : TFT_ORANGE;
    int prevX = 0, prevY = 0;
    bool first = true;
    for (int px = 0; px <= GW; px++) {
      float x = xmin + (float)px / GW * span;
      float y = evalF(pass, x);
      int sx, sy;
      graphMap(x, y, sx, sy);
      if (sy < GY0) sy = GY0;
      if (sy > GY0 + GH) sy = GY0 + GH;
      if (!first) lcd.drawLine(prevX, prevY, sx, sy, col);
      prevX = sx; prevY = sy; first = false;
    }
  }

  const char *ctl[6] = {"<", ">", "^", "v", "+", "-"};
  for (int k = 0; k < 6; k++) {
    int x = 6 + k * 38;
    lcd.fillRoundRect(x, 170, 36, 22, 5, GH_CARD);
    lcd.setTextDatum(middle_center);
    lcd.setTextSize(F_SMALL);
    lcd.setTextColor(GH_TEXT, GH_CARD);
    lcd.drawString(ctl[k], x + 18, 181);
  }

  if (fnType[gEdit] == 5) {
    lcd.fillRoundRect(8, 196, 224, 30, 6, GH_DARK);
    lcd.setTextDatum(middle_left);
    lcd.setTextSize(F_SMALL);
    lcd.setTextColor(GH_TEXT, GH_DARK);
    lcd.drawString("y=" + fexpr[gEdit], 14, 211);
  } else {
    const char *cl[3] = {"a", "b", "c"};
    (void)cl;
    int nc = fnNCoef(fnType[gEdit]);
    for (int k = 0; k < 3; k++) {
      int y = 200 + k * 26;
      lcd.setTextDatum(middle_left);
      lcd.setTextSize(F_MAIN);
      lcd.setTextColor(k < nc ? GH_MUTED : GH_BORDER, GH_BG);
      lcd.drawString(fnLabel(fnType[gEdit], k), 12, y);
      lcd.fillRoundRect(28, y - 12, 40, 24, 5, GH_CARD);
      lcd.fillRoundRect(172, y - 12, 40, 24, 5, GH_CARD);
      lcd.setTextDatum(middle_center);
      lcd.setTextColor(GH_TEXT, GH_CARD);
      lcd.drawString("-", 48, y);
      lcd.drawString("+", 192, y);
      char vb[16];
      snprintf(vb, sizeof(vb), "%.1f", fc[gEdit][k]);
      lcd.setTextColor(k < nc ? GH_BLUE : GH_BORDER, GH_BG);
      lcd.drawString(vb, 120, y);
    }
  }

  lcd.setFont(&fonts::efontCN_16);
  lcd.setTextDatum(middle_left);
  lcd.setTextSize(1);
  lcd.setTextColor(GH_GREEN, GH_BG);
  lcd.drawString(interText.length() ? interText : "f=blue  g=orange", 10, 264);
  lcd.setFont(&fonts::Font0);

  lcd.fillRoundRect(8, 282, 108, 30, 6, GH_CARD);
  lcd.fillRoundRect(124, 282, 108, 30, 6, GH_CARD);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_TEXT, GH_CARD);
  lcd.drawString("Expr", 62, 297);
  lcd.setTextColor(GH_GREEN, GH_CARD);
  lcd.drawString("intersect", 178, 297);
}

const char *mathKeys[5][5] = {
  {"7", "8", "9", "(", ")"},
  {"4", "5", "6", "x", "^"},
  {"1", "2", "3", "*", "/"},
  {"0", ".", "+", "-", "pi"},
  {"sin", "cos", "tan", "del", "SAVE"}
};

int mathHit(int32_t tx, int32_t ty) {
  if (ty < 104) return -1;
  int r = (ty - 104) / 42;
  int c = tx / 48;
  if (r < 0 || r >= 5 || c < 0 || c >= 5) return -1;
  return r * 5 + c;
}

void mathAct(int k) {
  if (k < 0) return;
  const char *tk = mathKeys[k / 5][k % 5];
  if (!strcmp(tk, "del")) {
    if (fnInputBuf.length() > 0) fnInputBuf.remove(fnInputBuf.length() - 1);
    return;
  }
  if (!strcmp(tk, "SAVE")) {
    if (fnInputBuf.length() > 0) { fexpr[gEdit] = fnInputBuf; fnType[gEdit] = 5; }
    page = PAGE_GRAPH;
    drawGraphPage();
    return;
  }
  if (fnInputBuf.length() >= 28) return;
  if (!strcmp(tk, "sin")) fnInputBuf += "sin(";
  else if (!strcmp(tk, "cos")) fnInputBuf += "cos(";
  else if (!strcmp(tk, "tan")) fnInputBuf += "tan(";
  else fnInputBuf += tk;
}

void drawFuncInputPage() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("f(x)=");
  lcd.fillRoundRect(8, 48, 224, 48, 8, GH_DARK);
  lcd.setTextDatum(top_left);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(GH_TEXT, GH_DARK);
  lcd.drawString(fnInputBuf.length() ? fnInputBuf : "2x^2+3x-1", 14, 56);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_MUTED, GH_DARK);
  lcd.drawString("x + - * / ^ ( ) sin cos tan", 14, 82);

  for (int r = 0; r < 5; r++) {
    for (int c = 0; c < 5; c++) {
      int x = c * 48, y = 104 + r * 42;
      const char *tk = mathKeys[r][c];
      bool save = !strcmp(tk, "SAVE");
      lcd.fillRoundRect(x + 2, y, 44, 40, 6, save ? GH_BLUE : GH_CARD);
      lcd.setTextDatum(middle_center);
      lcd.setTextSize(strlen(tk) > 1 ? F_SMALL : F_MAIN);
      lcd.setTextColor(save ? GH_BG : GH_TEXT, save ? GH_BLUE : GH_CARD);
      lcd.drawString(tk, x + 24, y + 20);
    }
  }
}

void loadNote(const String &path) {
  noteFile = path;
  noteText = "";
  if (sdOk) {
    File f = SD.open(path, FILE_READ);
    if (f) {
      while (f.available() && noteText.length() < 400) {
        int ci = f.read();
        if (ci < 0) break;
        char c = (char)ci;
        if (c == '\r') continue;
        noteText += c;
      }
      f.close();
      Serial.print("note loaded chars: ");
      Serial.println(noteText.length());
    }
  }
  noteCaret = noteText.length();
  page = PAGE_NOTE;
  drawNotePage();
}

String noteFiles[30];
int noteCount = 0;
int notePage = 0;

void scanNotes() {
  noteCount = 0;
  File root = SD.open("/");
  if (!root || !root.isDirectory()) { if (root) root.close(); return; }
  File f = root.openNextFile();
  while (f && noteCount < 30) {
    if (!f.isDirectory()) {
      String n = f.name();
      if (n.startsWith("/")) n = n.substring(1);
      String t = n; t.toLowerCase();
      if (t.endsWith(".txt")) noteFiles[noteCount++] = n;
    }
    f.close();
    f = root.openNextFile();
  }
  if (f) f.close();
  root.close();
  Serial.print("txt files: ");
  Serial.println(noteCount);
}

void drawNoteListPage() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("Notes");
  int total = noteCount + 1;
  int pages = (total + LIST_ROWS - 1) / LIST_ROWS;
  if (pages < 1) pages = 1;
  if (notePage >= pages) notePage = pages - 1;
  for (int r = 0; r < LIST_ROWS; r++) {
    int idx = notePage * LIST_ROWS + r;
    if (idx >= total) break;
    int y = LIST_TOP + r * LIST_PITCH;
    if (idx == noteCount) {
      lcd.fillRoundRect(8, y, 224, CARD_H, 8, GH_CARD);
      lcd.drawRoundRect(8, y, 224, CARD_H, 8, GH_BORDER);
      int cx = 28, cy = y + CARD_H / 2;
      lcd.fillCircle(cx, cy, 14, GH_BLUE);
      lcd.fillRect(cx - 7, cy - 1, 14, 3, GH_BG);
      lcd.fillRect(cx - 2, cy - 6, 3, 14, GH_BG);
      lcd.setTextDatum(middle_left);
      lcd.setTextColor(GH_TEXT, GH_CARD);
      lcd.setTextSize(F_SMALL);
      lcd.drawString("new note...", 50, y + 12);
    } else {
      drawMediaCard(y, noteFiles[idx], 3, 0);
    }
  }
  drawPageArrows(notePage, pages);
}

int noteIndexAt(int32_t ty) {
  if (ty < LIST_TOP) return -1;
  int r = (ty - LIST_TOP) / LIST_PITCH;
  if (r < 0 || r >= LIST_ROWS) return -1;
  return notePage * LIST_ROWS + r;
}

int popupIdx = -1;
bool popupShow = false;
String renameOld = "";

void drawNotePopup() {
  if (popupIdx < 0 || popupIdx >= noteCount) return;
  lcd.fillRoundRect(20, 96, 200, 206, 10, GH_CARD);
  lcd.drawRoundRect(20, 96, 200, 206, 10, GH_BORDER);
  lcd.setTextDatum(top_center);
  lcd.setTextColor(GH_TEXT, GH_CARD);
  lcd.setTextSize(F_SMALL);
  String nm = noteFiles[popupIdx];
  if (nm.length() > 20) nm = nm.substring(0, 19) + "~";
  lcd.drawString(nm, 120, 108);

  lcd.fillRoundRect(26, 150, 188, 42, 8, GH_BLUE);
  lcd.fillRoundRect(26, 200, 188, 42, 8, TFT_RED);
  lcd.fillRoundRect(26, 250, 188, 42, 8, GH_BG);
  lcd.drawRoundRect(26, 250, 188, 42, 8, GH_BORDER);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(GH_BG, GH_BLUE);
  lcd.drawString("Rename", 120, 171);
  lcd.setTextColor(TFT_WHITE, TFT_RED);
  lcd.drawString("Delete", 120, 221);
  lcd.setTextColor(GH_TEXT, GH_BG);
  lcd.drawString("Cancel", 120, 271);
}

int filePopupIdx = -1;
bool filePopupShow = false;

void pasteFile() {
  if (!sdOk || clipPath.length() == 0) return;
  String srcName = clipPath;
  int sl = srcName.lastIndexOf('/');
  if (sl >= 0) srcName = srcName.substring(sl + 1);
  File s = SD.open(clipPath, FILE_READ);
  if (!s || s.isDirectory()) { if (s) s.close(); return; }
  String dstName = srcName;
  String dstPath = joinDir(curDir, dstName);
  if (clipCut && dstPath == clipPath) { s.close(); return; }
  if (SD.exists(dstPath)) {
    int d = dstName.lastIndexOf('.');
    String base = (d > 0) ? dstName.substring(0, d) : dstName;
    String ext = (d > 0) ? dstName.substring(d) : "";
    int n = 1;
    do {
      char sb[8];
      snprintf(sb, sizeof(sb), "_%d", n++);
      dstName = base + sb + ext;
      dstPath = joinDir(curDir, dstName);
    } while (SD.exists(dstPath) && n < 99);
  }
  File t = SD.open(dstPath, FILE_WRITE);
  if (!t) { s.close(); return; }
  uint8_t buf[1024];
  while (s.available()) {
    size_t n = s.read(buf, sizeof(buf));
    if (n == 0) break;
    t.write(buf, n);
  }
  t.close();
  s.close();
  Serial.println("pasted -> " + dstPath);
  if (clipCut) {
    SD.remove(clipPath);
    clipCut = false;
  }
  clipPath = "";
  scanSd();
}

void startNewFolder() {
  newFolderMode = true;
  renameOld = "";
  nameBuf = "";
  page = PAGE_FILENAME;
  drawFileNamePage();
}

void filePopupAction(int k) {
  int idx = filePopupIdx;
  if (idx < 0 || idx >= fileCount) return;
  if (idx == newFolderIdx) return;
  String nm = files[idx].name;
  if (k == 0) {
    clipPath = joinDir(curDir, nm); clipCut = false;
    Serial.println("copy: " + clipPath);
  } else if (k == 1) {
    clipPath = joinDir(curDir, nm); clipCut = true;
    Serial.println("cut: " + clipPath);
  } else if (k == 2) {
    pasteFile();
  } else if (k == 3) {
    renameOld = joinDir(curDir, nm);
    String b = nm;
    int d = b.lastIndexOf('.');
    nameBuf = (d > 0) ? b.substring(0, d) : b;
    page = PAGE_FILENAME;
    drawFileNamePage();
    return;
  } else if (k == 4) {
    if (isText(nm)) { loadNote("/" + nm); return; }
  } else if (k == 5) {
    if (sdOk && !(files[idx].isDir && nm.equalsIgnoreCase("Media"))) {
      String path = joinDir(curDir, nm);
      if (!files[idx].isDir) removePos(path);
      SD.remove(path);
    }
    scanSd();
  }
  drawFilesPage();
}

void drawFilePopup() {
  if (filePopupIdx < 0 || filePopupIdx >= fileCount) return;
  lcd.fillRoundRect(20, 88, 200, 214, 10, GH_CARD);
  lcd.drawRoundRect(20, 88, 200, 214, 10, GH_BORDER);
  lcd.setTextDatum(top_center);
  lcd.setTextColor(GH_TEXT, GH_CARD);
  lcd.setTextSize(F_SMALL);
  String nm = files[filePopupIdx].name;
  if (nm.length() > 20) nm = nm.substring(0, 19) + "~";
  lcd.drawString(nm, 120, 98);

  const char *labels[6] = {"Copy", "Cut", "Paste", "Rename", "Edit", "Delete"};
  for (int k = 0; k < 6; k++) {
    int col = k % 2, row = k / 2;
    int x = 26 + col * 96;
    int y = 118 + row * 42;
    bool isDel = (k == 5);
    bool dis = (k == 2 && clipPath.length() == 0) ||
               (k == 4 && !isText(files[filePopupIdx].name)) ||
               (k != 4 && files[filePopupIdx].isDir);
    uint16_t bg = isDel ? TFT_RED : GH_BG;
    lcd.fillRoundRect(x, y, 90, 36, 6, bg);
    if (!isDel) lcd.drawRoundRect(x, y, 90, 36, 6, GH_BORDER);
    lcd.setTextDatum(middle_center);
    lcd.setTextSize(F_MAIN);
    lcd.setTextColor(isDel ? TFT_WHITE : (dis ? GH_MUTED : GH_TEXT), bg);
    lcd.drawString(labels[k], x + 45, y + 18);
  }
  lcd.fillRoundRect(26, 250, 186, 36, 6, GH_BG);
  lcd.drawRoundRect(26, 250, 186, 36, 6, GH_BORDER);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(GH_TEXT, GH_BG);
  lcd.drawString("Cancel", 119, 268);
}

void drawFileNamePage() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader(newFolderMode ? "New Folder" : "Rename");
  lcd.setTextDatum(middle_left);
  lcd.setTextColor(GH_MUTED, GH_BG);
  lcd.setTextSize(F_SMALL);
  lcd.drawString("new name:", 14, 54);
  lcd.fillRoundRect(8, 64, 224, 36, 8, GH_DARK);
  lcd.setTextDatum(middle_left);
  lcd.setTextColor(GH_TEXT, GH_DARK);
  String s = nameBuf.length() ? nameBuf : "name...";
  lcd.setFont(&fonts::efontCN_16);
  lcd.setTextSize(1);
  lcd.drawString(cutUtf8(s, 16), 14, 82);
  lcd.setFont(&fonts::Font0);
  drawKeyboard();
  drawImeOverlay(132, 104);
}

void drawNoteNamePage() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("New note");
  lcd.setTextDatum(middle_left);
  lcd.setTextColor(GH_MUTED, GH_BG);
  lcd.setTextSize(F_SMALL);
  lcd.drawString("name (auto .txt):", 14, 54);
  lcd.fillRoundRect(8, 64, 224, 36, 8, GH_DARK);
  lcd.setTextDatum(middle_left);
  lcd.setTextColor(GH_TEXT, GH_DARK);
  String s = nameBuf.length() ? nameBuf : "name...";
  lcd.setFont(&fonts::efontCN_16);
  lcd.setTextSize(1);
  lcd.drawString(cutUtf8(s, 16), 14, 82);
  lcd.setFont(&fonts::Font0);
  drawKeyboard();
  drawImeOverlay(132, 104);
}

void drawWifiPassPage() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("Password");
  lcd.setTextDatum(middle_left);
  lcd.setTextColor(GH_MUTED, GH_BG);
  lcd.setTextSize(F_SMALL);
  lcd.drawString("for: " + wifiTarget, 14, 54);
  lcd.fillRoundRect(8, 64, 224, 36, 8, GH_DARK);
  lcd.setTextDatum(middle_left);
  lcd.setTextColor(GH_TEXT, GH_DARK);
  lcd.setTextSize(F_MAIN);
  String s = "";
  for (int i = 0; i < (int)passBuf.length(); i++) s += '*';
  if (!s.length()) s = "pass...";
  lcd.drawString(s, 14, 82);
  drawKeyboard();
}

#define WIFI_MAX 20
String wifiSsid[WIFI_MAX];
int wifiRssi[WIFI_MAX];
bool wifiSec[WIFI_MAX];
int wifiCount = 0;
int wifiPage = 0;

void drawWifiPage() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("WiFi");
  int pages = (wifiCount + LIST_ROWS - 1) / LIST_ROWS;
  if (pages < 1) pages = 1;
  if (wifiPage >= pages) wifiPage = pages - 1;
  if (wifiCount == 0) {
    lcd.setTextDatum(middle_left);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.setTextSize(F_SMALL);
    lcd.drawString("(no networks)", 14, 56);
  }
  for (int r = 0; r < LIST_ROWS; r++) {
    int idx = wifiPage * LIST_ROWS + r;
    if (idx >= wifiCount) break;
    int y = LIST_TOP + r * LIST_PITCH;
    lcd.fillRoundRect(8, y, 224, CARD_H, 8, GH_CARD);
    lcd.drawRoundRect(8, y, 224, CARD_H, 8, GH_BORDER);
    lcd.setTextDatum(middle_left);
    lcd.setTextColor(GH_TEXT, GH_CARD);
    lcd.setFont(&fonts::efontCN_16);
    lcd.setTextSize(1);
    lcd.drawString(cutUtf8(wifiSsid[idx], 12), 14, y + 13);
    lcd.setFont(&fonts::Font0);
    lcd.setTextSize(F_SMALL);
    char b[28];
    snprintf(b, sizeof(b), "%d dBm  %s", wifiRssi[idx], wifiSec[idx] ? "locked" : "open");
    lcd.setTextColor(GH_MUTED, GH_CARD);
    lcd.drawString(b, 14, y + 28);
  }
  drawPageArrows(wifiPage, pages);
}

void scanWifi() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("WiFi");
  lcd.setTextDatum(middle_center);
  lcd.setTextColor(GH_MUTED, GH_BG);
  lcd.setTextSize(F_MAIN);
  lcd.drawString("scanning...", 120, 160);
  WiFi.mode(WIFI_AP_STA);
  WiFi.disconnect();
  delay(100);
  int n = WiFi.scanNetworks();
  wifiCount = 0;
  for (int i = 0; i < n && wifiCount < WIFI_MAX; i++) {
    wifiSsid[wifiCount] = WiFi.SSID(i);
    wifiRssi[wifiCount] = WiFi.RSSI(i);
    wifiSec[wifiCount] = (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
    wifiCount++;
  }
  WiFi.scanDelete();
  wifiPage = 0;
  Serial.print("wifi networks: ");
  Serial.println(wifiCount);
  drawWifiPage();
}

void syncTime() {
  configTime(8 * 3600, 0, "ntp.aliyun.com", "ntp.tencent.com", "cn.pool.ntp.org");
  Serial.println("ntp sync requested");
}

void connectTo(const String &ssid, const String &pass) {
  lcd.setRotation(rot);
  lcd.setTextDatum(middle_center);
  lcd.setTextColor(GH_BLUE, GH_BG);
  lcd.setTextSize(F_MAIN);
  lcd.drawString("connecting...", 120, 300);
  WiFi.disconnect();
  delay(100);
  WiFi.begin(ssid.c_str(), pass.c_str());
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 15000) { delay(200); }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("wifi connected: " + ssid);
    syncTime();
  } else {
    Serial.println("wifi failed: " + ssid);
  }
  page = PAGE_WIFI;
  drawWifiPage();
}

void redrawTextPage() {
  if (page == PAGE_NOTE) drawNotePage();
  else if (page == PAGE_NOTENAME) drawNoteNamePage();
  else if (page == PAGE_FILENAME) drawFileNamePage();
  else if (page == PAGE_WIFIPASS) drawWifiPassPage();
  else if (page == PAGE_WNEW) drawWordNewPage();
}

void noteSave() {
  bool ok = false;
  if (sdOk) {
    File f = SD.open(noteFile, FILE_WRITE);
    if (f) { f.print(noteText); f.flush(); f.close(); ok = true; }
  }
  Serial.println(ok ? "note saved" : "note save failed");
  lcd.setTextDatum(bottom_center);
  lcd.setTextColor(ok ? GH_GREEN : TFT_RED, GH_BG);
  lcd.setTextSize(F_SMALL);
  lcd.drawString(ok ? ("saved " + noteFile) : "save failed", 120, 306);
}

void textSave() {
  if (page == PAGE_NOTENAME) {
    if (nameBuf.length() == 0) return;
    String nm = nameBuf;
    String tl = nm; tl.toLowerCase();
    if (!tl.endsWith(".txt")) nm += ".txt";
    String path = "/" + nm;
    if (renameOld.length() > 0) {
      if (sdOk) SD.rename(renameOld, path);
      renameOld = "";
      loadNote(path);
    } else {
      if (sdOk) { File f = SD.open(path, FILE_WRITE); if (f) f.close(); }
      noteText = ""; noteCaret = 0; noteFile = path;
      page = PAGE_NOTE;
      drawNotePage();
    }
  } else if (page == PAGE_FILENAME) {
    if (newFolderMode) {
      if (nameBuf.length() > 0 && sdOk) SD.mkdir(joinDir(curDir, nameBuf));
      newFolderMode = false;
      scanSd();
      page = PAGE_FILES;
      drawFilesPage();
      return;
    }
    if (nameBuf.length() > 0 && renameOld.length() > 0) {
      String nm = nameBuf;
      int od = renameOld.lastIndexOf('.');
      String ext = (od > 0) ? renameOld.substring(od) : "";
      String tl = nm; tl.toLowerCase();
      String extL = ext; extL.toLowerCase();
      if (ext.length() && !tl.endsWith(extL)) nm += ext;
      if (sdOk) SD.rename(renameOld, joinDir(curDir, nm));
      renameOld = "";
    }
    scanSd();
    page = PAGE_FILES;
    drawFilesPage();
  } else if (page == PAGE_WIFIPASS) {
    connectTo(wifiTarget, passBuf);
  }
}

// ---------- USB 串口传文件（无需 WiFi/蓝牙） ----------
File serFile;
long serNeed = -1;
long serGot = 0;
uint32_t serLast = 0;
String serLine = "";
uint8_t serBuf[512];

void serialHandleLine(String line) {
  line.trim();
  if (line.length() == 0) return;
  if (line == "PING") { Serial.println("PONG"); return; }
  if (line.startsWith("BAUD ")) {
    long b = line.substring(5).toInt();
    if (b < 9600 || b > 2000000) { Serial.println("ERR"); return; }
    Serial.println("OK");
    Serial.flush();
    delay(80);
    Serial.end();
    Serial.setRxBufferSize(8192);
    Serial.begin((uint32_t)b);
    Serial.setTimeout(200);
    delay(80);
    Serial.println("BAUDOK");
    return;
  }
  if (line == "LS") {
    File d = SD.open(MEDIA_DIR);
    if (!d || !d.isDirectory()) { if (d) d.close(); Serial.println("ERR"); return; }
    File f = d.openNextFile();
    while (f) {
      if (!f.isDirectory()) {
        String n = f.name();
        int sl = n.lastIndexOf('/');
        if (sl >= 0) n = n.substring(sl + 1);
        Serial.println(n + "\t" + String((unsigned)f.size()));
      }
      f.close();
      f = d.openNextFile();
    }
    if (f) f.close();
    d.close();
    Serial.println("END");
    return;
  }
  if (line.startsWith("SFILE ")) {
    int sp = line.indexOf(' ', 6);
    if (sp < 0) { Serial.println("ERR"); return; }
    long size = line.substring(6, sp).toInt();
    String name = line.substring(sp + 1);
    name.trim();
    name.replace("/", "_");
    int sl = name.lastIndexOf('\\');
    if (sl >= 0) name = name.substring(sl + 1);
    if (name.length() == 0 || size < 0) { Serial.println("ERR"); return; }
    if (!SD.exists(MEDIA_DIR)) SD.mkdir(MEDIA_DIR);
    SD.remove(String(MEDIA_DIR) + "/" + name);
    serFile = SD.open(String(MEDIA_DIR) + "/" + name, FILE_WRITE);
    if (!serFile) { Serial.println("ERR"); return; }
    serNeed = size;
    serGot = 0;
    serLast = millis();
    lcd.setRotation(rot);
    lcd.fillScreen(GH_BG);
    drawHeader("USB Transfer");
    lcd.setTextDatum(top_center);
    lcd.setTextColor(GH_TEXT, GH_BG);
    lcd.setTextSize(F_MAIN);
    lcd.drawString(name, 120, 120);
    lcd.setTextSize(F_SMALL);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.drawString(String((unsigned)(size / 1024)) + " KB", 120, 150);
    Serial.println("READY");
    if (serNeed == 0) {
      if (serFile) serFile.close();
      serNeed = -1;
      Serial.println("OK");
      scanSd();
      scanMusic();
      page = PAGE_FILES;
      drawFilesPage();
    }
    return;
  }
  Serial.println("ERR");
}

void serialPoll() {
  if (serNeed >= 0) {
    while (Serial.available() && serGot < serNeed) {
      size_t want = sizeof(serBuf);
      long left = serNeed - serGot;
      if ((long)want > left) want = (size_t)left;
      int n = Serial.readBytes(serBuf, want);
      if (n <= 0) break;
      if (serFile) serFile.write(serBuf, n);
      serGot += n;
      serLast = millis();
    }
    if (serGot >= serNeed) {
      if (serFile) serFile.close();
      serNeed = -1;
      Serial.println("OK");
      scanSd();
      scanMusic();
      page = PAGE_FILES;
      drawFilesPage();
    }
    return;
  }
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n') { serialHandleLine(serLine); serLine = ""; }
    else if (c != '\r') serLine += c;
  }
}

// ---------- WiFi 单词同步 (HTTP) ----------
WebServer wordWs(80);
bool wordWsStarted = false;
bool wordBusy = false;
File wUpFile;

void drawSyncScreen(const char *msg) {
  lcd.fillScreen(GH_BG);
  lcd.setTextDatum(top_center);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(GH_TEXT, GH_BG);
  lcd.drawString("Sync", 120, 122);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_BLUE, GH_BG);
  lcd.drawString(msg, 120, 156);
  lcd.setTextColor(GH_MUTED, GH_BG);
  lcd.drawString("please wait...", 120, 178);
}

void wordRedraw() {
  if (page == PAGE_WORDS) drawWordsHome();
  else if (page == PAGE_WMODE) { drawWordHeader(); drawWordBody(); drawWordButtons(); }
  else redrawCurrentPage();
}
File mp3UpFile;
bool mp3UpOk = false;
File fsUpFile;
bool fsUpOk = false;
size_t mp3Expected = 0;
size_t mp3Written = 0;
bool mp3First = true;
size_t mp3RawWritten = 0;

void wordWsSetup() {
  wordWs.on("/words.txt", HTTP_GET, []() {
    wordBusy = true;
    drawSyncScreen("Sending words...");
    File f = SD.open(WORDS_FILE, FILE_READ);
    if (!f) { wordWs.send(404, "text/plain", "no file"); wordBusy = false; wordRedraw(); return; }
    wordWs.streamFile(f, "text/plain; charset=utf-8");
    f.close();
    wordBusy = false;
    wordRedraw();
  });
  wordWs.on("/upload", HTTP_POST, []() {
    wordBusy = true;
    drawSyncScreen("Receiving words...");
    String body = wordWs.arg("plain");
    bool ok = false;
    File f = SD.open(WORDS_FILE, FILE_WRITE);
    if (f) { f.print(body); f.close(); wordsSplitGroups(); wordsScanGroups(); wordsLoadGroup(0); wStarLoad(); ok = true; }
    wordWs.send(ok ? 200 : 500, "text/plain", ok ? "OK" : "write failed");
    wordBusy = false;
    wordRedraw();
  });
  wordWs.on("/setdate", HTTP_GET, []() {
    long d = wordWs.arg("d").toInt();
    if (d > 0) todayEpoch = d;
    wordWs.send(200, "text/plain", "OK");
  });
  wordWs.on("/status", HTTP_GET, []() {
    String s = "{\"words\":" + String(wordCount) + ",\"date\":" + String(todayEpoch) +
               ",\"cam\":" + String((unsigned)camFrameCount) + ",\"ready\":" + String(camReady ? 1 : 0) +
               ",\"len\":" + String((unsigned)camLen) + ",\"buf\":" + String(camBuf ? 1 : 0) +
               ",\"page\":" + String((int)page) + "}";
    wordWs.send(200, "application/json", s);
  });
  wordWs.on("/ping", HTTP_GET, []() { wordWs.send(200, "text/plain", "pong"); });
  wordWs.on("/ap", HTTP_GET, []() {
    if (wordWs.hasArg("on")) setHotspot(wordWs.arg("on") == "1");
    wordWs.send(200, "text/plain", apEnabled ? "AP ON" : "AP OFF");
  });
  wordWs.on("/time", HTTP_GET, []() {
    if (wordWs.hasArg("epoch")) {
      time_t t = (time_t)strtoull(wordWs.arg("epoch").c_str(), nullptr, 10);
      if (t > 1600000000) {
        setenv("TZ", "CST-8", 1);
        tzset();
        struct timeval tv = { t, 0 };
        settimeofday(&tv, nullptr);
        Serial.printf("time set %ld\n", (long)t);
      }
    }
    struct tm ti;
    char b[32] = "--";
    if (getLocalTime(&ti, 0)) strftime(b, sizeof(b), "%Y-%m-%d %H:%M:%S", &ti);
    wordWs.send(200, "text/plain", String(b));
  });
  wordWs.on("/mp3get", HTTP_GET, []() {
    String name = wordWs.arg("name");
    name.replace("/", "_");
    File f = SD.open(String(MEDIA_DIR) + "/" + name, FILE_READ);
    if (!f) { wordWs.send(404, "text/plain", "no file"); return; }
    wordBusy = true;
    drawSyncScreen("Sending MP3...");
    wordWs.streamFile(f, "audio/mpeg");
    f.close();
    wordBusy = false;
    wordRedraw();
  });
  wordWs.on("/mp3head", HTTP_GET, []() {
    String name = wordWs.arg("name");
    name.replace("/", "_");
    File f = SD.open(String(MEDIA_DIR) + "/" + name, FILE_READ);
    if (!f) { wordWs.send(404, "text/plain", "no file"); return; }
    uint8_t h[96];
    int n = f.read(h, sizeof(h));
    f.close();
    String s = "";
    char b[4];
    for (int i = 0; i < n; i++) { snprintf(b, sizeof(b), "%02X", h[i]); s += b; }
    wordWs.send(200, "text/plain", s);
  });
  wordWs.on("/media", HTTP_GET, []() {
    File d = SD.open(MEDIA_DIR);
    if (!d || !d.isDirectory()) { if (d) d.close(); wordWs.send(404, "text/plain", "no Media"); return; }
    String s = "";
    File f = d.openNextFile();
    while (f) {
      if (!f.isDirectory()) {
        String n = f.name();
        int sl = n.lastIndexOf('/');
        if (sl >= 0) n = n.substring(sl + 1);
        s += n + "\t" + String((unsigned)f.size()) + "\n";
      }
      f.close();
      f = d.openNextFile();
    }
    if (f) f.close();
    d.close();
    wordWs.send(200, "text/plain", s.length() ? s : "(empty)");
  });
  // MP3 上传：POST /mp3?name=xxx（multipart 文件）-> 写入 SD /mp3/xxx
  wordWs.on("/cam", HTTP_POST, []() {
    wordWs.send(200, "text/plain", "OK");
  }, []() {
    HTTPUpload &u = wordWs.upload();
    if (u.status == UPLOAD_FILE_START) {
      if (!camBuf) camBuf = (uint8_t *)malloc(CAM_MAX);
      camLen = 0;
      camFirstChunk = true;
    } else if (u.status == UPLOAD_FILE_WRITE) {
      if (camBuf) {
        size_t off = 0;
        if (camFirstChunk) {
          camFirstChunk = false;
          if (u.currentSize >= 2 && u.buf[0] == 0x0D && u.buf[1] == 0x0A) off = 2;
        }
        size_t n = u.currentSize - off;
        if (camLen + n <= CAM_MAX) {
          memcpy(camBuf + camLen, u.buf + off, n);
          camLen += n;
        }
      }
    } else if (u.status == UPLOAD_FILE_END) {
      camIp = wordWs.client().remoteIP().toString();
      camWaitStart = 0;
      if (camLen > 100) camReady = true;
      camFrameCount++;
      if (aviRec) aviAdd(camBuf, camLen);
    }
  });
  wordWs.on("/camrec", HTTP_GET, []() {
    if (wordWs.arg("on") == "1") {
      SD.mkdir(BASE_DIR "/Camera");
      SD.mkdir(BASE_DIR "/Camera/Video");
      String p = String(BASE_DIR "/Camera/Video/CAM_") + camStamp() + ".avi";
      bool ok = aviStart(p);
      Serial.println("camrec start: " + p);
      wordWs.send(ok ? 200 : 500, "text/plain", ok ? "REC" : "ERR");
    } else {
      uint32_t n = aviFrameCount;
      aviStop();
      Serial.printf("camrec stop: %u frames\n", (unsigned)n);
      wordWs.send(200, "text/plain", "STOP " + String(n));
    }
  });
  wordWs.on("/camphoto", HTTP_POST, []() {
    if (camPhotoFile) camPhotoFile.close();
    wordWs.send(camPhotoOk ? 200 : 500, "text/plain", camPhotoOk ? "OK" : "ERR");
    camPhotoOk = false;
  }, []() {
    HTTPUpload &u = wordWs.upload();
    if (u.status == UPLOAD_FILE_START) {
      camPhotoOk = false;
      if (camPhotoFile) camPhotoFile.close();
      SD.mkdir(BASE_DIR "/Camera");
      SD.mkdir(BASE_DIR "/Camera/Photo");
      String p = String(BASE_DIR "/Camera/Photo/IMG_") + camStamp() + ".jpg";
      camPhotoFile = SD.open(p, FILE_WRITE);
      camPhotoOk = (bool)camPhotoFile;
      Serial.println("photo <- " + p);
    } else if (u.status == UPLOAD_FILE_WRITE) {
      if (camPhotoFile) {
        if (u.currentSize >= 2 && u.buf[0] == 0x0D && u.buf[1] == 0x0A) camPhotoFile.write(u.buf + 2, u.currentSize - 2);
        else camPhotoFile.write(u.buf, u.currentSize);
      }
    } else if (u.status == UPLOAD_FILE_END) {
      if (camPhotoFile) {
        camPhotoFile.close();
        camPhotoOk = true;
      }
    }
  });
  wordWs.on("/ls", HTTP_GET, []() {
    String p = wordWs.arg("p");
    if (p.length() == 0) p = "/";
    File d = SD.open(p);
    if (!d || !d.isDirectory()) {
      if (d) d.close();
      wordWs.send(404, "text/plain", "no dir");
      return;
    }
    String s = "";
    File f = d.openNextFile();
    while (f) {
      s += f.isDirectory() ? "[D] " : "    ";
      s += f.name();
      if (!f.isDirectory()) {
        s += "\t";
        s += String((unsigned)f.size());
      }
      s += "\n";
      f.close();
      f = d.openNextFile();
    }
    d.close();
    wordWs.send(200, "text/plain; charset=utf-8", s);
  });
  // 递归删除文件或目录，供 /fsdel 使用
  wordWs.on("/fsdel", HTTP_GET, []() {
    String p = wordWs.arg("p");
    if (p.length() == 0 || p[0] != '/') {
      wordWs.send(400, "text/plain", "bad path");
      return;
    }
    if (!SD.exists(p)) {
      wordWs.send(404, "text/plain", "not found");
      return;
    }
    int removed = sdRemoveTree(p);
    Serial.printf("fsdel %s -> %d\n", p.c_str(), removed);
    // 动到词库目录时顺带刷新分组
    bool touched = p.startsWith(String(WORDS_DIR));
    if (touched) {
      wordsBoot();
      if (page == PAGE_WORDS) drawWordsHome();
    }
    wordWs.send(200, "text/plain", String("OK ") + removed);
  });
  wordWs.on("/fsput", HTTP_POST, []() {
    if (fsUpFile) fsUpFile.close();
    wordWs.send(fsUpOk ? 200 : 500, "text/plain", fsUpOk ? "OK" : "ERR");
    fsUpOk = false;
  }, []() {
    HTTPUpload &u = wordWs.upload();
    if (u.status == UPLOAD_FILE_START) {
      fsUpOk = false;
      if (fsUpFile) fsUpFile.close();
      String p = wordWs.arg("p");
      if (p.length() == 0 || p[0] != '/') return;
      int sl = p.lastIndexOf('/');
      if (sl > 0) {
        String dir = p.substring(0, sl);
        int pos = 1;
        while (pos < (int)dir.length()) {
          int nx = dir.indexOf('/', pos);
          if (nx < 0) nx = dir.length();
          String sub = dir.substring(0, nx);
          if (!SD.exists(sub)) SD.mkdir(sub);
          pos = nx + 1;
        }
      }
      SD.remove(p);
      fsUpFile = SD.open(p, FILE_WRITE);
      fsUpOk = (bool)fsUpFile;
      Serial.println("fsput <- " + p);
    } else if (u.status == UPLOAD_FILE_WRITE) {
      if (fsUpFile) {
        if (u.currentSize >= 2 && u.buf[0] == 0x0D && u.buf[1] == 0x0A) fsUpFile.write(u.buf + 2, u.currentSize - 2);
        else fsUpFile.write(u.buf, u.currentSize);
      }
    } else if (u.status == UPLOAD_FILE_END) {
      if (fsUpFile) {
        fsUpFile.close();
        fsUpOk = true;
      }
    }
  });
  wordWs.on("/mp3", HTTP_POST, []() {
    if (mp3UpFile) mp3UpFile.close();
    scanSd();
    scanMusic();
    wordWs.send(mp3UpOk ? 200 : 500, "text/plain", mp3UpOk ? "OK" : "ERR");
    wordBusy = false;
    wordRedraw();
  }, []() {
    HTTPUpload &u = wordWs.upload();
    if (u.status == UPLOAD_FILE_START) {
      wordBusy = true;
      drawSyncScreen("Receiving MP3...");
      String name = u.filename;
      if (name.length() == 0) name = wordWs.arg("name");
      name.replace("/", "_");
      int sl = name.lastIndexOf('\\');
      if (sl >= 0) name = name.substring(sl + 1);
      if (name.length() == 0) name = "upload.mp3";
      if (!SD.exists(MEDIA_DIR)) SD.mkdir(MEDIA_DIR);
      SD.remove(String(MEDIA_DIR) + "/" + name);
      mp3UpFile = SD.open(String(MEDIA_DIR) + "/" + name, FILE_WRITE);
      mp3UpOk = (bool)mp3UpFile;
      mp3Expected = u.totalSize;
      mp3Written = 0;
      mp3RawWritten = 0;
      mp3First = true;
      Serial.println("MP3 <- " + name);
    } else if (u.status == UPLOAD_FILE_WRITE) {
      mp3RawWritten += u.currentSize;
      if (mp3UpFile) {
        if (mp3First) {
          mp3First = false;
          // ESP32 WebServer 的 multipart 解析会把头部的 \r\n 算进首个分片，跳过
          if (u.currentSize >= 2 && u.buf[0] == 0x0D && u.buf[1] == 0x0A) {
            mp3UpFile.write(u.buf + 2, u.currentSize - 2);
          } else {
            mp3UpFile.write(u.buf, u.currentSize);
          }
        } else {
          mp3UpFile.write(u.buf, u.currentSize);
        }
      }
      mp3Written += u.currentSize;
    } else if (u.status == UPLOAD_FILE_END) {
      if (mp3UpFile) mp3UpFile.close();
      if (mp3Expected > 0 && mp3RawWritten < mp3Expected) mp3UpOk = false;
      Serial.println("MP3 done");
    }
  });
  wordWs.onNotFound([]() { wordWs.send(404, "text/plain", "not found"); });
  wordWs.begin();
  wordWsStarted = true;
  Serial.println("word HTTP server on :80");
}

// ---------- 单词记忆功能 ----------
int wordMode = 1;
const char *WORD_MODE_NAMES[4] = {"Recite", "Quiz", "Week Recite", "Week Quiz"};
int wordIdx = -1;
int wAddGroup = 0;
int wCand[WORD_MAX];
int wCandN = 0, wCandPos = 0;
int wSessionTotal = 0, wSessionPos = 1;
bool wordRevealed = false;
bool wDelConfirm = false;

String wNewBuf = "";

String epochToDate(long e) {
  int y = 1970;
  while (true) {
    int diy = (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)) ? 366 : 365;
    if (e < diy) break;
    e -= diy; y++;
  }
  int m = 1;
  for (; m <= 12; m++) {
    int dim = wDaysInMonth(y, m);
    if (e < dim) break;
    e -= dim;
  }
  int d = (int)e + 1;
  char b[12];
  snprintf(b, sizeof(b), "%04d-%02d-%02d", y, m, d);
  return String(b);
}

void addWordFromInput() {
  if (wNewBuf.length() == 0) return;
  if (wordCount >= WORD_MAX) return;
  Word &w = words[wordCount];
  w.en = wNewBuf;
  w.ph = "";
  w.cn = "";
  if (wGroupCount > 0 && wAddGroup >= 0 && wAddGroup < wGroupCount)
    w.date = String(wGroups[wAddGroup].week);
  else
    w.date = todayEpoch > 0 ? epochToDate(todayEpoch) : "";
  w.pass = 0;
  w.recent = 0;
  wordCount++;
  wordsSave();
  Serial.println("word added: " + wNewBuf + " -> W" + String(wGroupCount - wAddGroup));
  wNewBuf = "";
  page = PAGE_WORDS;
  drawWordsHome();
}

void drawWordNewPage() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("New word");
  lcd.fillRoundRect(8, 50, 224, 44, 8, GH_DARK);
  lcd.setTextDatum(middle_left);
  lcd.setFont(&fonts::efontCN_16);
  lcd.setTextSize(1);
  lcd.setTextColor(GH_TEXT, GH_DARK);
  lcd.drawString(wNewBuf.length() ? wNewBuf : "type english word", 14, 72);
  lcd.setFont(&fonts::Font0);
  drawKeyboard();
}

int utf8Decode(const uint8_t *&p) {
  uint8_t c = *p;
  if (c == 0) return -1;
  int cp;
  int n;
  if (c < 0x80) { cp = c; n = 1; }
  else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; n = 2; }
  else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; n = 3; }
  else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; n = 4; }
  else { p++; return -1; }
  p++;
  for (int i = 1; i < n; i++) {
    if ((*p & 0xC0) != 0x80) return cp;
    cp = (cp << 6) | (*p & 0x3F);
    p++;
  }
  return cp;
}

const IpaGlyph *ipaFind(int cp) {
  for (int i = 0; i < IPA_GLYPH_COUNT; i++) if (IPA_GLYPHS[i].cp == cp) return &IPA_GLYPHS[i];
  return nullptr;
}

int ipaWidth(const String &s) {
  int w = 0;
  const uint8_t *p = (const uint8_t *)s.c_str();
  while (*p) {
    int cp = utf8Decode(p);
    if (cp < 0) break;
    const IpaGlyph *g = ipaFind(cp);
    w += g ? g->adv : 6;
  }
  return w;
}

void drawIpa(const String &s, int x, int y, uint16_t color) {
  int cx = x;
  const uint8_t *p = (const uint8_t *)s.c_str();
  while (*p) {
    int cp = utf8Decode(p);
    if (cp < 0) break;
    const IpaGlyph *g = ipaFind(cp);
    if (!g) { cx += 6; continue; }
    if (g->w > 0) {
      int rb = (g->w + 7) / 8;
      for (int ry = 0; ry < g->h; ry++) {
        for (int rx = 0; rx < g->w; rx++) {
          uint8_t b = IPA_BITS[g->off + ry * rb + (rx >> 3)];
          if (b & (0x80 >> (rx & 7))) lcd.drawPixel(cx + g->ox + rx, y + g->oy + ry, color);
        }
      }
    }
    cx += g->adv;
  }
}

void drawWordHeader() {
  lcd.fillRect(0, 0, 240, 44, GH_BG);
  drawBackButton();
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(GH_BLUE, GH_BG);
  lcd.drawString(WORD_MODE_NAMES[wordMode - 1], 120, 14);
  char pb[32];
  if (wGroupCount > 0) snprintf(pb, sizeof(pb), "%d/%d  W%d/%d", wSessionPos, wSessionTotal, wGroupCount - wGroupCur, wGroupCount);
  else snprintf(pb, sizeof(pb), "%d / %d", wSessionPos, wSessionTotal);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_GREEN, GH_BG);
  lcd.drawString(pb, 120, 33);
  // 右上角：发音键（短按发音，长按切换自动播放）
  lcd.fillRoundRect(196, 6, 38, 32, 6, autoPron ? GH_GREEN : GH_CARD);
  bool hasA = (wordIdx >= 0 && wordIdx < wordCount) ? pronHasAudio(words[wordIdx]) : false;
  drawSpeakerIcon(211, 22, hasA);
  if (autoPron) lcd.fillCircle(228, 12, 3, GH_BG);
  lcd.fillRect(0, 44, 240, 1, GH_BORDER);
}

// ---------- 周列表 / 周浏览 ----------
#define WSTAR_FILE BASE_DIR "/weeks_star.txt"
#define WLIST_ROWS 5
#define WLIST_TOP 76
#define WLIST_PITCH 38

bool wStar[WGROUP_MAX];
int wlPage = 0;
int wvGroup = 0, wvIdx = 0;
bool wvTest = false;

void wStarLoad() {
  for (int i = 0; i < WGROUP_MAX; i++) wStar[i] = false;
  File f = SD.open(WSTAR_FILE, FILE_READ);
  if (!f) return;
  while (f.available()) {
    String l = f.readStringUntil('\n');
    l.trim();
    if (!l.length()) continue;
    for (int i = 0; i < wGroupCount; i++)
      if (l == wGroups[i].week) wStar[i] = true;
  }
  f.close();
}

void wStarSave() {
  File f = SD.open(WSTAR_FILE, FILE_WRITE);
  if (!f) return;
  for (int i = 0; i < wGroupCount; i++)
    if (wStar[i]) f.println(wGroups[i].week);
  f.close();
}

void drawStar(int cx, int cy, int r, bool filled, uint16_t col) {
  int32_t px[10], py[10];
  for (int i = 0; i < 10; i++) {
    float a = -1.5707963f + i * 0.6283185f;
    float rr = (i & 1) ? (r * 0.45f) : (float)r;
    px[i] = cx + (int32_t)(cosf(a) * rr);
    py[i] = cy + (int32_t)(sinf(a) * rr);
  }
  if (filled) {
    for (int i = 0; i < 10; i++) {
      int j = (i + 1) % 10;
      lcd.fillTriangle(cx, cy, px[i], py[i], px[j], py[j], col);
    }
  } else {
    for (int i = 0; i < 10; i++) {
      int j = (i + 1) % 10;
      lcd.drawLine(px[i], py[i], px[j], py[j], col);
    }
  }
}

void drawWeeksPage() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("Weeks");
  int pages = (wGroupCount + WLIST_ROWS - 1) / WLIST_ROWS;
  if (pages < 1) pages = 1;
  if (wlPage >= pages) wlPage = pages - 1;
  for (int r = 0; r < WLIST_ROWS; r++) {
    int gi = wGroupCount - 1 - (wlPage * WLIST_ROWS + r);
    if (gi < 0) break;
    int y = WLIST_TOP + r * WLIST_PITCH;
    lcd.fillRoundRect(6, y, 228, 34, 8, GH_CARD);
    lcd.setTextDatum(middle_left);
    lcd.setTextSize(F_SMALL);
    lcd.setTextColor(GH_TEXT, GH_CARD);
    char b[44];
    snprintf(b, sizeof(b), "W%d %s (%d)", wGroupCount - gi, wGroups[gi].week, wGroups[gi].count);
    lcd.drawString(b, 12, y + 17);
    drawStar(214, y + 17, 11, wStar[gi], wStar[gi] ? TFT_YELLOW : GH_MUTED);
  }
  if (wGroupCount == 0) {
    lcd.setTextDatum(top_left);
    lcd.setTextSize(F_SMALL);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.drawString("(no week files)", 14, 90);
  }
  drawPageArrows(wlPage, pages);
}


bool wvShown = false;

void drawWeekView() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawBackButton();
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_BLUE, GH_BG);
  char hb[40];
  if (wGroupCount > 0 && wvGroup < wGroupCount) snprintf(hb, sizeof(hb), "W%d %s", wGroupCount - wvGroup, wGroups[wvGroup].week);
  else snprintf(hb, sizeof(hb), "Weeks");
  lcd.drawString(hb, 120, 12);
  char pb[24];
  snprintf(pb, sizeof(pb), "%d/%d", wordCount ? wvIdx + 1 : 0, wordCount);
  lcd.setTextColor(GH_GREEN, GH_BG);
  lcd.drawString(pb, 120, 30);

  lcd.fillRoundRect(182, 4, 54, 28, 6, wvTest ? TFT_ORANGE : GH_CARD);
  lcd.setTextColor(wvTest ? TFT_BLACK : GH_TEXT, wvTest ? TFT_ORANGE : GH_CARD);
  lcd.drawString("CN", 209, 18);

  lcd.fillRect(0, 44, 240, 1, GH_BORDER);

  if (wordCount == 0) {
    lcd.setTextDatum(top_center);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.setTextSize(F_MAIN);
    lcd.drawString("(empty)", 120, 130);
    return;
  }
  if (wvIdx < 0) wvIdx = 0;
  if (wvIdx >= wordCount) wvIdx = wordCount - 1;
  Word &w = words[wvIdx];

  lcd.setFont(&fonts::FreeSansBold24pt7b);
  lcd.setTextDatum(top_center);
  lcd.setTextSize(1);
  lcd.setTextColor(GH_TEXT, GH_BG);
  int twv = lcd.textWidth(w.en.c_str());
  float sxv = (twv > 240) ? (240.0f / (float)twv) : 1.0f;
  lcd.setTextSize(sxv, 1.0f);
  lcd.drawString(w.en.c_str(), 120, 72);
  lcd.setTextSize(1.0f);
  lcd.setFont(&fonts::Font0);
  int pw = ipaWidth(w.ph);
  drawIpa(w.ph, 120 - pw / 2, 128, GH_BLUE);

  bool showCn = (!wvTest) || wvShown;
  if (showCn) {
    drawWrappedCN(w.cn, 120, 158, 14, 3, GH_TEXT);
  }

  if (wvTest) {
    lcd.fillRoundRect(64, 212, 112, 38, 8, wvShown ? GH_CARD : GH_BLUE);
    lcd.setTextDatum(middle_center);
    lcd.setTextSize(F_MAIN);
    lcd.setTextColor(wvShown ? GH_TEXT : GH_BG, wvShown ? GH_CARD : GH_BLUE);
    lcd.drawString(wvShown ? "Hide" : "Show", 120, 231);
  }

  lcd.fillRoundRect(8, 258, 72, 36, 8, GH_CARD);
  lcd.fillRoundRect(160, 258, 72, 36, 8, GH_CARD);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(GH_TEXT, GH_CARD);
  lcd.drawString("<", 44, 276);
  lcd.drawString(">", 196, 276);
  if (showCn) {
    lcd.setFont(&fonts::Font0);
    lcd.setTextDatum(middle_center);
    lcd.setTextSize(F_SMALL);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.drawString(w.date.c_str(), 120, 270);
    char pb2[16];
    snprintf(pb2, sizeof(pb2), "pass=%d", w.pass);
    lcd.drawString(pb2, 120, 286);
  }
  drawSpeakerIcon(210, 66, pronHasAudio(w));
}

int wrPage = 0, wrGroup = -1;
bool wrSel[6] = {true, true, true, true, true, true};
bool wrSelAll = true;
bool wqCountPass = true;
bool wSingleGroup = false;
bool wNoCount = false;


// 只重绘 Words 页左上角标题（手势确认闪烁用）
void drawWordsTitleFlash(bool on) {
  lcd.fillRect(0, 0, 140, 44, GH_BG);
  lcd.setTextDatum(middle_left);
  lcd.setTextColor(on ? GH_BLUE : GH_TEXT, GH_BG);
  lcd.setTextSize(F_MAIN);
  lcd.drawString("Words", 12, 22);
}

void drawWordsHome() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeaderNoBack("Words");
  // 标题右侧：自动发音开关
  lcd.fillRoundRect(150, 8, 82, 28, 8, autoPron ? GH_GREEN : GH_CARD);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(autoPron ? GH_BG : GH_TEXT, autoPron ? GH_GREEN : GH_CARD);
  lcd.drawString(autoPron ? "Auto ON" : "Auto OFF", 191, 22);
  const char *lbl[4] = {"Recite", "Quiz", "Word List", "+ Add"};
  for (int i = 0; i < 4; i++) {
    int y = 46 + i * 56;
    bool blue = (i >= 2);
    lcd.fillRoundRect(8, y, 224, 48, 10, blue ? GH_BLUE : GH_CARD);
    lcd.setTextDatum(middle_center);
    lcd.setTextSize(F_MAIN);
    lcd.setTextColor(blue ? GH_BG : GH_TEXT, blue ? GH_BLUE : GH_CARD);
    lcd.drawString(lbl[i], i < 2 ? 96 : 120, y + 24);
    if (i < 2) {
      lcd.fillRoundRect(184, y + 4, 42, 40, 8, GH_DARK);
      lcd.setTextColor(GH_BLUE, GH_DARK);
      lcd.drawString(">", 205, y + 24);
    }
  }

  lcd.setTextDatum(bottom_center);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_MUTED, GH_BG);
  String ip = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : (WiFi.softAPIP().toString() + " (AP)");
  lcd.drawString("sync: " + ip, 120, 292);
  char b[48];
  if (wGroupCount > 0)
    snprintf(b, sizeof(b), "W%d/%d %s %d", wGroupCount - wGroupCur, wGroupCount, wGroups[wGroupCur].week, wordCount);
  else
    snprintf(b, sizeof(b), "words: %d", wordCount);
  lcd.drawString(b, 120, 310);
}

void drawWeekRow(int y, int gi, bool arrow) {
  lcd.fillRoundRect(6, y, 228, 34, 8, GH_CARD);
  lcd.setTextDatum(middle_left);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(GH_TEXT, GH_CARD);
  char b[44];
  snprintf(b, sizeof(b), "W%d %s (%d)", wGroupCount - gi, wGroups[gi].week, wGroups[gi].count);
  lcd.drawString(b, 12, y + 17);
  if (arrow) {
    lcd.setTextDatum(middle_center);
    lcd.setTextColor(GH_BLUE, GH_CARD);
    lcd.drawString(">", 216, y + 17);
  }
}

void drawAddPick() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("Add to week");
  int pages = (wGroupCount + WLIST_ROWS - 1) / WLIST_ROWS;
  if (pages < 1) pages = 1;
  if (wrPage >= pages) wrPage = pages - 1;
  for (int r = 0; r < WLIST_ROWS; r++) {
    int gi = wGroupCount - 1 - (wrPage * WLIST_ROWS + r);
    if (gi < 0) break;
    drawWeekRow(WLIST_TOP + r * WLIST_PITCH, gi, true);
  }
  if (wGroupCount == 0) {
    lcd.setTextDatum(top_left);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.drawString("(sync words first)", 14, 90);
  }
  drawPageArrows(wrPage, pages);
}

void drawRecWeeks() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("Recite weeks");
  int pages = (wGroupCount + WLIST_ROWS - 1) / WLIST_ROWS;
  if (pages < 1) pages = 1;
  if (wrPage >= pages) wrPage = pages - 1;
  for (int r = 0; r < WLIST_ROWS; r++) {
    int gi = wGroupCount - 1 - (wrPage * WLIST_ROWS + r);
    if (gi < 0) break;
    drawWeekRow(WLIST_TOP + r * WLIST_PITCH, gi, true);
  }
  if (wGroupCount == 0) {
    lcd.setTextDatum(top_left);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.drawString("(no week files)", 14, 90);
  }
  drawPageArrows(wrPage, pages);
}

void drawQuizWeeks() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("Quiz weeks");
  lcd.fillRoundRect(60, 48, 120, 26, 8, wqCountPass ? GH_GREEN : GH_CARD);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_SMALL);
  lcd.setTextColor(wqCountPass ? GH_BG : GH_TEXT, wqCountPass ? GH_GREEN : GH_CARD);
  lcd.drawString(wqCountPass ? "count pass" : "no pass", 120, 61);
  int pages = (wGroupCount + 4) / 5;
  if (pages < 1) pages = 1;
  if (wrPage >= pages) wrPage = pages - 1;
  if (wrPage < 0) wrPage = 0;
  for (int r = 0; r < 5; r++) {
    int gi = wGroupCount - 1 - (wrPage * 5 + r);
    if (gi < 0) break;
    drawWeekRow(84 + r * 38, gi, true);
  }
  drawPageArrows(wrPage, pages);
  if (wGroupCount == 0) {
    lcd.setTextDatum(top_left);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.drawString("(no week files)", 14, 90);
  }
}


void drawPassFilter() {
  lcd.setRotation(rot);
  lcd.fillScreen(GH_BG);
  drawHeader("pass filter");
  for (int i = 0; i < 7; i++) {
    int c = i % 3, r = i / 3;
    int x = 6 + c * 78, y = 52 + r * 56;
    bool on = (i == 0) ? wrSelAll : (wrSel[i - 1] && !wrSelAll);
    lcd.fillRoundRect(x, y, 72, 46, 10, on ? GH_GREEN : GH_CARD);
    lcd.setTextDatum(middle_center);
    lcd.setTextSize(F_MAIN);
    lcd.setTextColor(on ? GH_BG : GH_TEXT, on ? GH_GREEN : GH_CARD);
    if (i == 0) lcd.drawString("All", x + 36, y + 23);
    else {
      char b[12];
      snprintf(b, sizeof(b), "=%d", i - 1);
      lcd.drawString(b, x + 36, y + 23);
    }
  }
  lcd.fillRoundRect(60, 240, 120, 44, 10, GH_BLUE);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_MAIN);
  lcd.setTextColor(GH_BG, GH_BLUE);
  lcd.drawString("Start", 120, 262);
}

void startWeekRecite(int gi) {
  if (!wordsLoadGroup(gi)) return;
  wordMode = 1;
  wSingleGroup = true;
  wNoCount = true;
  wCandN = 0;
  for (int i = 0; i < wordCount; i++) {
    int p = words[i].pass;
    if (p > 5) p = 5;
    if (wrSelAll || wrSel[p]) wCand[wCandN++] = i;
  }
  wCandPos = 0;
  wSessionTotal = wCandN;
  wSessionPos = wCandN ? 1 : 0;
  wordIdx = -1;
  page = PAGE_WMODE;
  wordNext();
  drawWordHeader();
  drawWordBody();
  drawWordButtons();
}








void startWeekQuiz(int gi, bool countPass) {
  if (!wordsLoadGroup(gi)) return;
  wordMode = 2;
  wSingleGroup = true;
  wNoCount = !countPass;
  wSeenReset();
  wCandN = 0;
  for (int i = 0; i < wordCount; i++) wCand[wCandN++] = i;
  wCandPos = 0;
  wSessionTotal = wCandN;
  wSessionPos = 0;
  wordIdx = -1;
  page = PAGE_WMODE;
  wordNext();
  drawWordHeader();
  drawWordBody();
  drawWordButtons();
}

void drawWrappedCN(const String &s, int cx, int y, int maxChars, int maxLines, uint16_t color) {
  lcd.setFont(&fonts::efontCN_16);
  lcd.setTextDatum(top_center);
  lcd.setTextSize(1);
  lcd.setTextColor(color, GH_BG);
  int lineIdx = 0;
  String cur = "";
  int chars = 0;
  for (int i = 0; i < (int)s.length() && lineIdx < maxLines; i++) {
    unsigned char uc = (unsigned char)s[i];
    bool lead = ((uc & 0xC0) != 0x80);
    if (lead && chars >= maxChars) {
      lcd.drawString(cur.c_str(), cx, y + lineIdx * 18);
      lineIdx++;
      cur = "";
      chars = 0;
      if (lineIdx >= maxLines) break;
    }
    cur += s[i];
    if (lead) chars++;
  }
  if (cur.length() && lineIdx < maxLines) lcd.drawString(cur.c_str(), cx, y + lineIdx * 18);
  lcd.setFont(&fonts::Font0);
}

// 单词发音文件是否存在：/ZhiXia/wordlists/<周一>/<word>.mp3
bool pronHasAudio(const Word &w) {
  if (w.en.length() == 0) return false;
  String mon = wMondayOfDate(w.date);
  if (mon.length() == 0) return false;
  char path[80];
  wWordAudioPath(path, sizeof(path), mon.c_str(), w.en);
  return SD.exists(path);
}

// 播放单词发音（阻塞到播完，最长 5 秒）
bool pronPlayWord(const Word &w) {
  if (w.en.length() == 0) return false;
  String mon = wMondayOfDate(w.date);
  if (mon.length() == 0) return false;
  char path[80];
  wWordAudioPath(path, sizeof(path), mon.c_str(), w.en);
  if (!SD.exists(path)) {
    Serial.printf("pron missing: %s\n", path);
    return false;
  }
  AudioFileSourceSD *src = new AudioFileSourceSD();
  if (!src->open(path)) { delete src; return false; }
  String lp = String(path);
  lp.toLowerCase();
  bool isWav = lp.endsWith(".wav");
  AudioGenerator *gen = isWav ? (AudioGenerator *)new AudioGeneratorWAV()
                              : (AudioGenerator *)new AudioGeneratorMP3();
  AudioOutputSpeed *out = new AudioOutputSpeed(0);
  out->speed = 1.0f;
  out->SetOutputModeMono(true);
  out->SetGain(1.0f);
  bool ok = gen->begin(src, out);
  i2s_set_dac_mode(I2S_DAC_CHANNEL_LEFT_EN);   // 只有 GPIO26
  pinMode(25, OUTPUT); digitalWrite(25, LOW);
  pinMode(32, OUTPUT);
  pinMode(33, OUTPUT);
  pinMode(39, INPUT_PULLUP);
  uint32_t t0 = millis();
  while (ok && gen->isRunning() && (millis() - t0) < 5000) {
    if (!gen->loop()) break;
    delay(1);
  }
  gen->stop();
  delete gen;
  delete out;
  delete src;
  Serial.printf("pron %s ok=%d\n", path, ok ? 1 : 0);
  return ok;
}

// 画小喇叭图标：有音频为蓝色实心，没有音频为灰色加斜杠
void drawSpeakerIcon(int cx, int cy, bool hasAudio) {
  uint16_t c = hasAudio ? GH_BLUE : GH_BORDER;

  // 左侧方块 + 右侧展开的锥体（对齐手机端系统音量图标）
  lcd.fillRect(cx - 9, cy - 3, 5, 6, c);
  lcd.fillTriangle(cx - 4, cy - 3, cx - 4, cy + 3, cx + 2, cy + 9, c);
  lcd.fillTriangle(cx - 4, cy - 3, cx + 2, cy + 9, cx + 2, cy - 9, c);

  if (hasAudio) {
    // 两道声波弧
    lcd.drawArc(cx + 3, cy, 5, 6, -42, 42, c);
    lcd.drawArc(cx + 3, cy, 9, 10, -42, 42, c);
  } else {
    // 无音频：灰色加斜杠
    lcd.drawLine(cx + 1, cy - 10, cx + 15, cy + 10, GH_MUTED);
  }
}

void drawWordBody() {
  lcd.fillRect(0, 46, 240, 210, GH_BG);
  if (wordIdx < 0) {
    lcd.setTextDatum(top_center);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.setTextSize(F_MAIN);
    lcd.drawString(wCandN > 0 ? "(all done)" : (wordCount ? "(no words in range)" : "(no words.txt)"), 120, 120);
    return;
  }
  Word &w = words[wordIdx];
  // 统一 24pt 字高；超过 240px 横向压缩，保证不切边
  lcd.setFont(&fonts::FreeSansBold24pt7b);
  lcd.setTextDatum(top_center);
  lcd.setTextSize(1);
  lcd.setTextColor(GH_TEXT, GH_BG);
  int tw = lcd.textWidth(w.en.c_str());
  float sx = (tw > 240) ? (240.0f / (float)tw) : 1.0f;
  lcd.setTextSize(sx, 1.0f);
  lcd.drawString(w.en.c_str(), 120, 72);
  lcd.setTextSize(1.0f);
  lcd.setFont(&fonts::Font0);
  if (wordMode == 1 || wordMode == 3 || wordRevealed) {
    int pw = ipaWidth(w.ph);
    drawIpa(w.ph, 120 - pw / 2, 128, GH_BLUE);
    drawWrappedCN(w.cn, 120, 158, 14, 3, GH_TEXT);
  } else {
    lcd.setTextDatum(top_center);
    lcd.setTextSize(F_SMALL);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.drawString("(tap SHOW)", 120, 148);
  }
}

void drawWordButtons() {
  int y = 262;
  lcd.fillRect(0, y - 6, 240, 320 - (y - 6), GH_BG);
  lcd.setFont(&fonts::Font0);
  lcd.setTextDatum(middle_center);
  lcd.setTextSize(F_MAIN);
  if (wordIdx < 0) {
    lcd.fillRoundRect(50, y, 140, 44, 8, GH_BLUE);
    lcd.setTextDatum(middle_center);
    lcd.setTextColor(GH_BG, GH_BLUE);
    lcd.drawString("Back", 120, y + 22);
    return;
  }
  if (wDelConfirm) {
    lcd.fillRoundRect(6, y, 108, 44, 8, TFT_RED);
    lcd.fillRoundRect(126, y, 108, 44, 8, GH_CARD);
    lcd.setTextColor(TFT_WHITE, TFT_RED);
    lcd.drawString("Delete", 60, y + 22);
    lcd.setTextColor(GH_TEXT, GH_CARD);
    lcd.drawString("Cancel", 180, y + 22);
    return;
  }
  if (wordMode == 1 || wordMode == 3) {
    lcd.fillRoundRect(8, y, 64, 44, 8, GH_CARD);
    lcd.fillRoundRect(168, y, 64, 44, 8, GH_BLUE);
    lcd.setTextColor(GH_TEXT, GH_CARD);
    lcd.drawString("<", 40, y + 22);
    lcd.setTextColor(GH_BG, GH_BLUE);
    lcd.drawString(">", 200, y + 22);
    // 日期与 pass 分两行放在 < 与 > 中间
    lcd.setFont(&fonts::Font0);
    lcd.setTextDatum(middle_center);
    lcd.setTextSize(F_SMALL);
    lcd.setTextColor(GH_MUTED, GH_BG);
    lcd.drawString(words[wordIdx].date.c_str(), 120, y + 13);
    char pb[16];
    snprintf(pb, sizeof(pb), "pass=%d", words[wordIdx].pass);
    lcd.drawString(pb, 120, y + 31);
  } else if (!wordRevealed) {
    lcd.fillRoundRect(50, y, 140, 44, 8, GH_BLUE);
    lcd.setTextColor(GH_BG, GH_BLUE);
    lcd.drawString("SHOW", 120, y + 22);
  } else {
    lcd.fillRoundRect(6, y, 108, 44, 8, TFT_RED);
    lcd.fillRoundRect(126, y, 108, 44, 8, GH_GREEN);
    lcd.setTextColor(TFT_WHITE, TFT_RED);
    lcd.drawString("Forgot", 60, y + 22);
    lcd.setTextColor(GH_BG, GH_GREEN);
    lcd.drawString("Know", 180, y + 22);
  }
}

void wordShuffle(int *a, int n) {
  for (int i = n - 1; i > 0; i--) {
    int j = random(i + 1);
    int t = a[i]; a[i] = a[j]; a[j] = t;
  }
}

static bool wAdvanceGroup() {
  if (wSingleGroup) return false;
  while (wGroupCount > 0 && wGroupCur + 1 < wGroupCount) {
    if (!wordsLoadGroup(wGroupCur + 1)) return false;
    wCandN = wBuildCandidates(wordMode, wCand);
    wCandN = wAddWeekRepeat(wCand, wCandN, wordMode);
    if (wordMode == 1 || wordMode == 3) wShuffleByWeight(wCand, wCandN, wordMode);
    wCandPos = 0;
    wSeenReset();
    wSessionTotal = wCandN;
    wSessionPos = (wordMode == 1 || wordMode == 3) ? 1 : 0;
    if (wCandN > 0) return true;
  }
  return false;
}

void wordNext() {
  if (wCandN == 0) { wordIdx = -1; return; }
  if (wordMode == 1 || wordMode == 3) {
    wordIdx = wCand[wCandPos % wCandN];
    wSessionPos = (wCandPos % wCandN) + 1;
    wCandPos++;
  } else {
    wordIdx = wPickOnce(wordMode, wCand, wCandN);
    if (wordIdx < 0 && wAdvanceGroup()) wordIdx = wPickOnce(wordMode, wCand, wCandN);
    if (wordIdx >= 0 && wSessionPos < wSessionTotal) wSessionPos++;
  }
  wordRevealed = false;
  pronPending = autoPron && wordIdx >= 0 && wordIdx < wordCount;
}

void enterWordMode(int m) {
  wordMode = m;
  wSingleGroup = false;
  wNoCount = false;
  if (wGroupCount > 0) wordsLoadGroup(0);
  wCandN = wBuildCandidates(m, wCand);
  wCandN = wAddWeekRepeat(wCand, wCandN, m);
  while (wCandN == 0 && wGroupCount > 0 && wGroupCur + 1 < wGroupCount) {
    wordsLoadGroup(wGroupCur + 1);
    wCandN = wBuildCandidates(m, wCand);
  }
  if (m == 1 || m == 3) wShuffleByWeight(wCand, wCandN, m);
  wCandPos = 0;
  wSeenReset();
  wSessionTotal = wCandN;
  wSessionPos = (m == 1 || m == 3) ? 1 : 0;
  wordIdx = -1;
  wordRevealed = false;
  wordNext();
  drawWordHeader();
  drawWordBody();
  drawWordButtons();
}

void deleteCurrentWord() {
  if (wordIdx < 0 || wordIdx >= wordCount) return;
  for (int i = wordIdx; i < wordCount - 1; i++) words[i] = words[i + 1];
  wordCount--;
  wordsSave();
  Serial.println("word deleted");
  wCandN = wBuildCandidates(wordMode, wCand);
  wCandN = wAddWeekRepeat(wCand, wCandN, wordMode);
  if (wordMode == 1 || wordMode == 3) wShuffleByWeight(wCand, wCandN, wordMode);
  wCandPos = 0;
  wSeenReset();
  wSessionTotal = wCandN;
  if (wSessionPos > wSessionTotal) wSessionPos = wSessionTotal > 0 ? wSessionTotal : 1;
  wordNext();
  drawWordHeader();
  drawWordBody();
  drawWordButtons();
}

void wordAnswer(bool ok) {
  if (wordIdx < 0) return;
  if (!wNoCount) {
    if (ok) wMarkRemembered(wordIdx);
    else wMarkForgot(wordIdx, wordMode == 4);
  }
  if (wSingleGroup) {
    wCandN = 0;
    for (int i = 0; i < wordCount; i++) {
      if (wordMode == 1) {
        int p = words[i].pass;
        if (p > 5) p = 5;
        if (!wrSelAll && !wrSel[p]) continue;
      }
      wCand[wCandN++] = i;
    }
  } else {
    wCandN = wBuildCandidates(wordMode, wCand);
    wCandN = wAddWeekRepeat(wCand, wCandN, wordMode);
    if (wordMode == 1 || wordMode == 3) wShuffleByWeight(wCand, wCandN, wordMode);
  }
  wCandPos = 0;
  wordNext();
  drawWordHeader();
  drawWordBody();
  drawWordButtons();
}

void enterMenu(uint8_t id) {
  switch (id) {
    case 1:
      page = PAGE_FILES;
      filePopupShow = false;
      fileSelMode = false;
      scanSd();
      drawFilesPage();
      break;
    case 2:
      page = PAGE_BALANCE;
      drawBalancePage();
      break;
    case 3:
      page = PAGE_SETTINGS;
      setPage = 0;
      drawSettingsPage();
      break;
    case 4:
      page = PAGE_ABOUT;
      drawAboutPage();
      break;
    case 5:
      page = PAGE_GPIO;
      drawGpioPage();
      break;
    case 7:
      scanMusic();
      page = PAGE_MUSIC;
      drawMusicPage();
      break;
    case 8:
      scanNotes();
      page = PAGE_NOTELIST;
      drawNoteListPage();
      break;
    case 9:
      page = PAGE_CALC;
      calcExprStr = "";
      drawCalcPage();
      break;
    case 10:
      page = PAGE_WIFI;
      scanWifi();
      break;
    case 11:
      page = PAGE_WORDS;
      drawWordsHome();
      break;
    case 12:
      enterCam();
      break;
  }
}

void handleHomeTouch() {
  static bool pressed = false;
  static int32_t startY = 0;
  static int32_t startX = 0;

  int32_t tx = 0, ty = 0;
  bool now = lcd.getTouch(&tx, &ty);

  if (now && !pressed) {
    startY = ty; startX = tx;
  } else if (!now && pressed) {
    int pages = (HOME_ITEMS + HOME_ROWS - 1) / HOME_ROWS;
    if (startY >= 278 && startY <= 310) {
      if (startX <= 80 && homePage > 0) { homePage--; drawMenuGrid(); }
      else if (startX >= 160 && homePage < pages - 1) { homePage++; drawMenuGrid(); }
    } else {
      int idx = homeRowAt(startY);
      if (idx >= 0 && idx < HOME_ITEMS) enterMenu(homeIds[idx]);
    }
  }
  pressed = now;
}

void handleTouch() {
  if (screenOff) return;
  if (wordBusy) return;
  if (page == PAGE_HOME) {
    handleHomeTouch();
    return;
  }

  static bool pressed = false;
  int32_t tx = 0, ty = 0;
  bool now = lcd.getTouch(&tx, &ty);

  // 单词页右上角发音键：短按发音，长按切换自动播放
  if (page == PAGE_WMODE) {
    static bool pbDown = false;
    static uint32_t pbT0 = 0;
    static bool pbLong = false;
    if (now && !pbDown && tx >= 188 && ty < 44) {
      pbDown = true;
      pbT0 = millis();
      pbLong = false;
    }
    if (pbDown && now && !pbLong && (millis() - pbT0) >= 700) {
      pbLong = true;
      autoPron = !autoPron;
      savePrefs();
      drawWordHeader();
      Serial.printf("autoPron=%d\n", autoPron ? 1 : 0);
    }
    if (pbDown && !now) {
      if (!pbLong && wordIdx >= 0 && wordIdx < wordCount) {
        pronPlayWord(words[wordIdx]);
        drawWordHeader();
        drawWordBody();
      }
      pbDown = false;
    }
    if (pbDown) {
      pressed = now;
      return;
    }
  }

  if (popupShow) {
    static bool pp = false;
    if (now && !pp) {
      if (tx >= 26 && tx <= 214) {
        if (ty >= 150 && ty <= 192) {
          renameOld = "/" + noteFiles[popupIdx];
          String b = noteFiles[popupIdx];
          int dot = b.lastIndexOf('.');
          nameBuf = (dot > 0) ? b.substring(0, dot) : b;
          popupShow = false;
          page = PAGE_NOTENAME;
          drawNoteNamePage();
        } else if (ty >= 200 && ty <= 242) {
          if (sdOk) SD.remove("/" + noteFiles[popupIdx]);
          Serial.println("deleted: " + noteFiles[popupIdx]);
          popupShow = false;
          scanNotes();
          notePage = 0;
          drawNoteListPage();
        } else {
          popupShow = false;
          drawNoteListPage();
        }
      } else {
        popupShow = false;
        drawNoteListPage();
      }
    }
    pp = now;
    return;
  }

  if (page == PAGE_NOTELIST) {
    static bool np = false;
    static uint32_t npT = 0;
    static int32_t npx = 0, npy = 0;
    if (now && !np) {
      npT = millis(); npx = tx; npy = ty;
    } else if (!now && np) {
      if (backHit(npx, npy)) {
        page = PAGE_HOME;
        drawMenuGrid();
        np = now;
        return;
      }
      int idx = noteIndexAt(npy);
      if (idx >= 0 && idx < noteCount && millis() - npT >= 350) {
        popupIdx = idx;
        popupShow = true;
        drawNotePopup();
      } else if (idx == noteCount) {
        nameBuf = ""; renameOld = "";
        page = PAGE_NOTENAME;
        drawNoteNamePage();
      } else if (idx >= 0 && idx < noteCount) {
        loadNote("/" + noteFiles[idx]);
      } else {
        int total = noteCount + 1;
        int pages = (total + LIST_ROWS - 1) / LIST_ROWS;
        if (pages < 1) pages = 1;
        if (npy >= 278 && npy <= 310) {
          if (npx <= 80 && notePage > 0) { notePage--; drawNoteListPage(); }
          else if (npx >= 160 && notePage < pages - 1) { notePage++; drawNoteListPage(); }
        }
      }
    }
    np = now;
    return;
  }

  if (filePopupShow) {
    static bool fp = false;
    if (now && !fp) {
      int col = -1, row = -1;
      if (tx >= 26 && tx <= 116) col = 0;
      else if (tx >= 122 && tx <= 212) col = 1;
      if (ty >= 118 && ty <= 154) row = 0;
      else if (ty >= 160 && ty <= 196) row = 1;
      else if (ty >= 202 && ty <= 238) row = 2;
      filePopupShow = false;
      if (col >= 0 && row >= 0) {
        filePopupAction(row * 2 + col);
      } else {
        drawFilesPage();
      }
    }
    fp = now;
    return;
  }

  if (page == PAGE_FILES) {
    static bool fp2 = false;
    static uint32_t fpT = 0;
    static int32_t fpx = 0, fpy = 0;
    static uint32_t sdChk = 0;
    if (millis() - sdChk > 2000) {
      sdChk = millis();
      bool was = sdOk;
      if (sdOk) {
        File d = SD.open("/");
        if (d) d.close();
        else {
          SD.end();
          sdOk = false;
          Serial.println("SD removed");
        }
      } else {
        sdRemount();
      }
      if (sdOk != was) {
        drawFilesPage();
        return;
      }
    }
    if (now && !fp2) {
      fpT = millis(); fpx = tx; fpy = ty;
    } else if (!now && fp2) {
      if (backHit(fpx, fpy)) {
        filePopupShow = false;
        if (fileSelMode) {
          fileSelMode = false;
          drawFilesPage();
        } else {
          page = PAGE_HOME;
          clampScroll();
          drawMenuGrid();
        }
        fp2 = now;
        return;
      }
      if (fpx >= 150 && fpx <= 236 && fpy >= 5 && fpy <= 40) {
        fileSelMode = !fileSelMode;
        memset(selItem, 0, sizeof(selItem));
        drawFilesPage();
        fp2 = now;
        return;
      }
      if (fileSelMode && fpy >= 44 && fpy <= 76) {
        int vis = fileCount;
        if (newFolderIdx >= 0 && newFolderIdx < fileCount) vis--;
        if (fpx <= 80) {
          for (int i = 0; i < vis; i++) selItem[i] = true;
        } else if (fpx <= 158) {
          for (int i = 0; i < vis; i++) selItem[i] = !selItem[i];
        } else {
          for (int i = fileCount - 1; i >= 0; i--) {
            if (i == newFolderIdx) continue;
            if (selItem[i] && sdOk) {
              if (files[i].isDir && files[i].name.equalsIgnoreCase("Media")) continue;
              String path = joinDir(curDir, files[i].name);
              if (!files[i].isDir) removePos(path);
              SD.remove(path);
            }
          }
          scanSd();
          fileSelMode = false;
          memset(selItem, 0, sizeof(selItem));
        }
        drawFilesPage();
        fp2 = now;
        return;
      }
      if (!fileSelMode && clipPath.length() > 0 && fpy >= 44 && fpy <= 76 && fpx <= 108) {
        filePopupIdx = 0;
        pasteFile();
        drawFilesPage();
        fp2 = now;
        return;
      }
      if (!fileSelMode && clipPath.length() == 0 && fpy >= 44 && fpy <= 78 && fpx <= 108) {
        sdRemount();
        drawFilesPage();
        fp2 = now;
        return;
      }
      int idx = fileIndexAt(fpy);
      if (idx >= 0 && idx < fileCount) {
        if (idx == newFolderIdx) {
          if (!fileSelMode) startNewFolder();
        } else if (fileSelMode) {
          selItem[idx] = !selItem[idx];
          drawFilesPage();
        } else if (millis() - fpT >= 350) {
          filePopupIdx = idx;
          filePopupShow = true;
          drawFilePopup();
        } else {
          openFile(idx);
        }
      } else if (fpy >= 278 && fpy <= 310) {
        int pages = (fileCount + FILE_ROWS - 1) / FILE_ROWS;
        if (pages < 1) pages = 1;
        if (fpx <= 80 && filePage > 0) { filePage--; drawFilesPage(); }
        else if (fpx >= 160 && filePage < pages - 1) { filePage++; drawFilesPage(); }
      }
    }
    fp2 = now;
    return;
  }

  if (page == PAGE_MUSIC) {
    static bool mp = false;
    static uint32_t mpT = 0;
    static int32_t mpx = 0, mpy = 0;
    if (now && !mp) { mpT = millis(); mpx = tx; mpy = ty; }
    else if (!now && mp) {
      if (backHit(mpx, mpy)) { page = PAGE_HOME; drawMenuGrid(); mp = now; return; }
      int total = musicCount + 1;
      int pages = (total + LIST_ROWS - 1) / LIST_ROWS;
      if (pages < 1) pages = 1;
      int idx = -1;
      if (mpy >= LIST_TOP) {
        int r = (mpy - LIST_TOP) / LIST_PITCH;
        if (r >= 0 && r < LIST_ROWS) {
          idx = musicPage * LIST_ROWS + r;
          if (idx >= total) idx = -1;
        }
      }
      if (idx >= 1 && idx <= musicCount && millis() - mpT >= 350) {
        plAdd(musicPaths[idx - 1]);
        lcd.setTextDatum(bottom_center);
        lcd.setTextSize(F_SMALL);
        lcd.setTextColor(GH_GREEN, GH_BG);
        lcd.drawString("added to playlist", 120, 316);
      } else if (idx == 0) {
        loadPlaylist();
        plPage = 0;
        page = PAGE_PLAYLIST;
        drawPlaylistPage();
      } else if (idx >= 1 && idx <= musicCount) {
        musicPlayingFrom = 1;
        mp3Chain = true;
        int qi = idx - 1;
        int fails = 0;
        while (qi >= 0 && qi < musicCount) {
          mp3Queue = musicPaths;
          mp3QueueCount = musicCount;
          mp3QueuePos = qi;
          mp3QueueIsMusic = true;
          mp3StopChain = false;
          uint32_t t0 = millis();
          mp3File(musicPaths[qi]);
          if (millis() - t0 < 300) fails++; else fails = 0;
          if (mp3StopChain || fails >= 3) break;
          qi += mp3Step;
          mp3Step = 1;
          if (qi < 0) qi = (mp3LoopMode == 2) ? musicCount - 1 : 0;
          if (qi >= musicCount) {
            if (mp3LoopMode == 2) qi = 0;
            else break;
          }
        }
        mp3Chain = false;
        mp3Queue = nullptr;
        mp3QueueCount = 0;
        mp3QueuePos = -1;
        musicPlayingFrom = 0;
        drawMusicPage();
      } else if (mpy >= 278 && mpy <= 310) {
        if (mpx <= 80 && musicPage > 0) { musicPage--; drawMusicPage(); }
        else if (mpx >= 160 && musicPage < pages - 1) { musicPage++; drawMusicPage(); }
      }
    }
    mp = now;
    return;
  }

  if (page == PAGE_PLAYLIST) {
    static bool plp = false;
    static uint32_t plT = 0;
    static int32_t plx = 0, ply = 0;
    if (now && !plp) { plT = millis(); plx = tx; ply = ty; }
    else if (!now && plp) {
      if (backHit(plx, ply)) { page = PAGE_MUSIC; drawMusicPage(); plp = now; return; }
      int pages = (plCount + LIST_ROWS - 1) / LIST_ROWS;
      if (pages < 1) pages = 1;
      int idx = -1;
      if (ply >= LIST_TOP) {
        int r = (ply - LIST_TOP) / LIST_PITCH;
        if (r >= 0 && r < LIST_ROWS) {
          idx = plPage * LIST_ROWS + r;
          if (idx >= plCount) idx = -1;
        }
      }
      if (idx >= 0 && millis() - plT >= 350) {
        for (int i = idx; i < plCount - 1; i++) playlist[i] = playlist[i + 1];
        if (plCount > 0) plCount--;
        savePlaylist();
        Serial.println("playlist remove");
        drawPlaylistPage();
      } else if (idx >= 0) {
        playListFrom(idx);
      } else if (ply >= 278 && ply <= 310) {
        if (plx <= 80 && plPage > 0) { plPage--; drawPlaylistPage(); }
        else if (plx >= 160 && plPage < pages - 1) { plPage++; drawPlaylistPage(); }
      }
    }
    plp = now;
    return;
  }

  if (page == PAGE_FUNCIN) {
    static bool fpf = false;
    static int fkey = -1;
    static uint32_t ft = 0, fret = 0;
    if (now && !fpf) {
      if (backHit(tx, ty)) { page = PAGE_GRAPH; drawGraphPage(); fpf = now; return; }
      fpf = true;
      fkey = mathHit(tx, ty);
      ft = fret = millis();
      mathAct(fkey);
      drawFuncInputPage();
    } else if (!now && fpf) {
      fpf = false;
      fkey = -1;
    } else if (fpf && fkey >= 0 && millis() - ft > 450 && millis() - fret > 90) {
      fret = millis();
      mathAct(fkey);
      drawFuncInputPage();
    }
    return;
  }

  if (page == PAGE_NOTE || page == PAGE_NOTENAME || page == PAGE_FILENAME || page == PAGE_WIFIPASS || page == PAGE_WNEW) {
    static bool kp = false;
    if (now && !kp && backHit(tx, ty)) {
      kp = now;
      if (page == PAGE_NOTE) { page = PAGE_NOTELIST; scanNotes(); drawNoteListPage(); }
      else if (page == PAGE_NOTENAME) { page = PAGE_NOTELIST; drawNoteListPage(); }
      else if (page == PAGE_FILENAME) { newFolderMode = false; page = PAGE_FILES; drawFilesPage(); }
      else if (page == PAGE_WNEW) { page = PAGE_WORDS; drawWordsHome(); }
      else { page = PAGE_WIFI; drawWifiPage(); }
      return;
    }
    if (page == PAGE_NOTE && now && !kp && ty >= 4 && ty <= 40 && tx >= 130 && tx <= 174) {
      kp = now;
      imeMode = !imeMode;
      imeBuf = "";
      imeCand = "";
      drawNotePage();
      return;
    }
    if ((page == PAGE_NOTENAME || page == PAGE_FILENAME) && now && !kp && ty >= 104 && ty <= 128 && tx >= 6 && tx <= 66) {
      kp = now;
      imeMode = !imeMode;
      imeBuf = "";
      imeCand = "";
      redrawTextPage();
      return;
    }
    if ((page == PAGE_NOTENAME || page == PAGE_FILENAME) && imeMode && imeBuf.length() > 0 && now && !kp && ty >= 132 && ty <= 162) {
      kp = now;
      if (tx <= 26) {
        if (imePage > 0) imePage--;
      } else if (tx >= 214) {
        int n = (int)imeCand.length() / 3;
        if ((imePage + 1) * 6 < n) imePage++;
      } else if (tx >= 28) {
        imePick(imePage * 6 + (tx - 28) / 30);
      }
      redrawTextPage();
      return;
    }
    if (page == PAGE_NOTE && now && !kp && ty >= 4 && ty <= 40 && tx >= 86 && tx <= 126) {
      kp = now;
      kbdHidden = !kbdHidden;
      drawNotePage();
      return;
    }
    if (page == PAGE_NOTE && imeMode && imeBuf.length() > 0 && now && !kp &&
        ty >= (kbdHidden ? 284 : 132) && ty <= (kbdHidden ? 284 : 132) + 32) {
      kp = now;
      if (tx <= 26) {
        if (imePage > 0) imePage--;
      } else if (tx >= 214) {
        int n = (int)imeCand.length() / 3;
        if ((imePage + 1) * 6 < n) imePage++;
      } else if (tx >= 28) {
        imePick(imePage * 6 + (tx - 28) / 30);
      }
      drawNotePage();
      return;
    }
    if (page == PAGE_NOTE && now && !kp && ty >= 4 && ty <= 40 && tx >= 174 && tx <= 238) {
      kp = now;
      if (tx < 206) { if (noteCaret > 0) noteCaret--; }
      else { if (noteCaret < (int)noteText.length()) noteCaret++; }
      drawNotePage();
      return;
    }
    char kch = 0;
    int code = kbdProcess(tx, ty, now, &kch);
    if (code) {
      bool r = true;
      if (code == 6) { kbdLayout ^= 1; kbdShift = false; }
      else if (code == 7) { kbdShift = !kbdShift; }
      else if (page == PAGE_NOTE) {
        if (code == 1) {
          if (imeMode && ((kch >= 'a' && kch <= 'z') || (kch >= 'A' && kch <= 'Z'))) {
            if (imeBuf.length() < 12) imeBuf += (char)tolower(kch);
            imeUpdate();
          } else {
            noteInsert(kch);
          }
        }
        else if (code == 2) {
          if (imeMode && imeBuf.length() > 0) imePick(0);
          else noteInsert(' ');
        }
        else if (code == 3) {
          if (imeMode && imeBuf.length() > 0) imePick(0);
          else noteInsert('\n');
        }
        else if (code == 4) {
          if (imeMode && imeBuf.length() > 0) { imeBuf.remove(imeBuf.length() - 1); imeUpdate(); }
          else noteBackspace();
        }
        else if (code == 5) { noteSave(); r = false; }
      } else {
        String *buf = &nameBuf;
        if (page == PAGE_WIFIPASS) buf = &passBuf;
        if (page == PAGE_WNEW) buf = &wNewBuf;
        bool imeCapable = (page == PAGE_NOTENAME || page == PAGE_FILENAME);
        if (code == 1) {
          if (imeCapable && imeMode && ((kch >= 'a' && kch <= 'z') || (kch >= 'A' && kch <= 'Z'))) {
            if (imeBuf.length() < 12) imeBuf += (char)tolower(kch);
            imeUpdate();
          } else if ((int)buf->length() < 24) *buf += kch;
        } else if (code == 2) {
          if (imeCapable && imeMode && imeBuf.length() > 0) imePick(0);
          else if ((int)buf->length() < 24) *buf += ' ';
        } else if (code == 4) {
          if (imeCapable && imeMode && imeBuf.length() > 0) {
            imeBuf.remove(imeBuf.length() - 1);
            imeUpdate();
          } else if (buf->length() > 0) {
            int st = buf->length() - 1;
            while (st > 0 && ((unsigned char)(*buf)[st] & 0xC0) == 0x80) st--;
            buf->remove(st, buf->length() - st);
          }
        } else if (code == 5) {
          if (page == PAGE_WNEW) addWordFromInput();
          else textSave();
          r = false;
        }
      }
      if (r) redrawTextPage();
    }
    kp = now;
    return;
  }

  if (page == PAGE_SETTINGS) {
    static int32_t sx = 0, sy = 0, lx = 0, ly = 0;
    if (now && !pressed) { sx = tx; sy = ty; lx = tx; ly = ty; }
    else if (now) { lx = tx; ly = ty; }

    if (!now && pressed) {
      int32_t dx = lx - sx;
      int32_t dy = ly - sy;
      if (abs(dx) > 70 && abs(dy) < 60) {
        if (dx < 0 && setPage < 2) setPage++;
        else if (dx > 0 && setPage > 0) setPage--;
        drawSettingsPage();
        pressed = now;
        return;
      }
    }

    if (now && !pressed && ty >= 274 && ty <= 312 && (tx <= 80 || tx >= 160)) {
      if (tx <= 80 && setPage > 0) setPage--;
      else if (tx >= 160 && setPage < 2) setPage++;
      drawSettingsPage();
      pressed = now;
      return;
    }

    if (setPage == 0) {
      if (now && ty >= 90 && ty <= 118) {
        int v = (tx - 20) * 255 / 200;
        brightness = v < 1 ? 1 : (v > 255 ? 255 : v);
        lcd.setBrightness(brightness);
        prefsDirty = true;
        drawSettingsPage();
      } else if (now && ty >= 162 && ty <= 190) {
        int v = (tx - 20) * 4 / 200;
        sleepIdx = v < 0 ? 0 : (v > 4 ? 4 : v);
        sleepMin = sleepOpts[sleepIdx];
        if (sleepMin > 0) sleepDeadline = millis() + sleepMin * 60000UL;
        prefsDirty = true;
        drawSettingsPage();
      } else if (now && ty >= 234 && ty <= 262) {
        int v = (tx - 20) * 4 / 200;
        screenIdx = v < 0 ? 0 : (v > 4 ? 4 : v);
        prefsDirty = true;
        drawSettingsPage();
      } else if (!now && pressed && backHit(lx, ly)) {
        page = PAGE_HOME;
        drawMenuGrid();
      }
    } else if (setPage == 1) {
      if (!now && pressed && ly >= 60 && ly <= 124) {
        if (lx >= 186) {
          scanWifi();
        } else {
          setWifiEnabled(!wifiOn);
          drawSettingsPage();
        }
      } else if (!now && pressed && ly >= 136 && ly <= 200 && lx < 186) {
        setHotspot(!apEnabled);
        prefsDirty = true;
        drawSettingsPage();
      } else if (!now && pressed && ly >= 136 && ly <= 200 && lx >= 186) {
        page = PAGE_APHOT;
        drawApHotspot();
      } else if (!now && pressed && ly >= 214 && ly <= 262) {
        screenOff = true;
        lcd.setBrightness(0);
        Serial.println("screen off -> click BOOT to wake");
      } else if (!now && pressed && backHit(lx, ly)) {
        page = PAGE_HOME;
        drawMenuGrid();
      }
    }
    pressed = now;
    return;
  }


  if (!(now && !pressed)) {
    pressed = now;
    return;
  }
  pressed = now;

  switch (page) {
    case PAGE_BALANCE:
      if (backHit(tx, ty)) {
        page = PAGE_HOME;
        clampScroll();
        drawMenuGrid();
      } else if (tx >= LOGO_X && tx < LOGO_X + DS_LOGO_W &&
                 ty >= LOGO_Y && ty < LOGO_Y + DS_LOGO_H) {
        gRefresh = true;
        lcd.setTextDatum(bottom_center);
        lcd.setTextColor(GH_BLUE, GH_BG);
        lcd.setTextSize(F_SMALL);
        lcd.drawString("refreshing...", 120, 306);
        Serial.println("balance: manual refresh");
      }
      break;

    case PAGE_CAM:
      if (camParams) {
        if (ty >= 206) {
          camParams = false;
          camReady = false;
          lcd.fillScreen(TFT_BLACK);
        } else if (ty >= 152 && ty <= 204) {
          if (ty < 178) camFlipH = !camFlipH; else camFlipV = !camFlipV;
          camApply();
          drawCamParams();
        } else if (ty >= 30 && ty < 150) {
          int row = (ty - 30) / 28;
          if (row >= 0 && row < 4) {
            int delta = 0;
            if (tx >= 218 && tx <= 254) delta = -1;
            else if (tx >= 258 && tx <= 294) delta = 1;
            if (delta != 0) {
              if (row == 0) camBright = constrain(camBright + delta, -2, 2);
              else if (row == 1) camContrast = constrain(camContrast + delta, -2, 2);
              else if (row == 2) camSat = constrain(camSat + delta, -2, 2);
              else camQuality = constrain(camQuality + delta, 4, 63);
              camApply();
              drawCamParams();
            }
          }
        }
      } else if (ty < 44 && tx < 90) {
        page = PAGE_HOME;
        lcd.setRotation(rot);
        drawMenuGrid();
      } else if (tx >= 256 && ty >= 3 && ty <= 57) {
        camParams = true;
        drawCamParams();
      } else if (tx >= 256 && ty >= 63 && ty <= 117) {
        saveCamPhoto();
        drawCamButtons();
      } else if (tx >= 256 && ty >= 123 && ty <= 177) {
        camToggleVideo();
        drawCamButtons();
      } else if (tx >= 256 && ty >= 183 && ty <= 237) {
        camOpenGallery();
      }
      break;

    case PAGE_CAMPHOTO:
      if (ty < 44 && tx < 90) {
        enterCam();
      } else if (camPhotoCount > 0) {
        if (tx < 110) camPhotoShow(camPhotoIdx - 1);
        else if (tx > 210) camPhotoShow(camPhotoIdx + 1);
        else enterCam();
      } else {
        enterCam();
      }
      break;

    case PAGE_IMG:
      page = PAGE_FILES;
      drawFilesPage();
      break;

    case PAGE_WIFI: {
      if (backHit(tx, ty)) {
        page = PAGE_HOME;
        drawMenuGrid();
        break;
      }
      int pages = (wifiCount + LIST_ROWS - 1) / LIST_ROWS;
      if (pages < 1) pages = 1;
      if (ty >= 278 && ty <= 310) {
        if (tx <= 80 && wifiPage > 0) { wifiPage--; drawWifiPage(); }
        else if (tx >= 160 && wifiPage < pages - 1) { wifiPage++; drawWifiPage(); }
        break;
      }
      int r = (ty - LIST_TOP) / LIST_PITCH;
      if (ty >= LIST_TOP && r >= 0 && r < LIST_ROWS) {
        int idx = wifiPage * LIST_ROWS + r;
        if (idx >= 0 && idx < wifiCount) {
          if (wifiSec[idx]) {
            wifiTarget = wifiSsid[idx];
            passBuf = "";
            page = PAGE_WIFIPASS;
            drawWifiPassPage();
          } else {
            connectTo(wifiSsid[idx], "");
          }
        }
      }
      break;
    }

    case PAGE_CALC: {
      if (backHit(tx, ty)) {
        page = PAGE_HOME;
        drawMenuGrid();
        break;
      }
      if (ty >= 5 && ty <= 40 && tx >= 166 && tx <= 234) {
        page = PAGE_GRAPH;
        drawGraphPage();
        break;
      }
      int c = tx / 60;
      int r = (ty - 110) / 41;
      if (ty >= 110 && r >= 0 && r < 5 && c >= 0 && c < 4) {
        const char *k = calcKeys[r][c];
        if (strcmp(k, "C") == 0) {
          calcExprStr = "";
        } else if (strcmp(k, "del") == 0) {
          if (calcExprStr.length() > 0) calcExprStr.remove(calcExprStr.length() - 1);
        } else if (strcmp(k, "=") == 0) {
          double v = 0;
          if (calcEval(calcExprStr, v)) {
            char rb[32];
            snprintf(rb, sizeof(rb), "%g", v);
            calcExprStr = String(rb);
          } else {
            calcExprStr = "ERR";
          }
        } else {
          if (calcExprStr.length() < 40) calcExprStr += k;
        }
        drawCalcPage();
      }
      break;
    }

    case PAGE_GRAPH: {
      if (backHit(tx, ty)) {
        page = PAGE_CALC;
        drawCalcPage();
        break;
      }
      if (ty >= 44 && ty <= 64) {
        if (tx <= 70) gEdit = 0;
        else if (tx <= 138) gEdit = 1;
        else fnType[gEdit] = (fnType[gEdit] + 1) % 6;
        drawGraphPage();
        break;
      }
      if (ty >= 282 && ty <= 312) {
        if (tx <= 116) {
          fnInputBuf = fexpr[gEdit];
          page = PAGE_FUNCIN;
          drawFuncInputPage();
        } else {
          findIntersections();
          drawGraphPage();
        }
        break;
      }
      if (ty >= 170 && ty <= 192) {
        int k = (tx - 6) / 38;
        if (tx >= 6 && k >= 0 && k < 6) {
          float span = 20.0f / gz;
          if (k == 0) gcx -= span * 0.2f;
          else if (k == 1) gcx += span * 0.2f;
          else if (k == 2) gcy += span * 0.2f;
          else if (k == 3) gcy -= span * 0.2f;
          else if (k == 4) { gz *= 1.5f; if (gz > 20.0f) gz = 20.0f; }
          else { gz /= 1.5f; if (gz < 0.2f) gz = 0.2f; }
          drawGraphPage();
        }
        break;
      }
      if (fnType[gEdit] != 5) {
        int nc = fnNCoef(fnType[gEdit]);
        for (int k = 0; k < 3; k++) {
          int y = 200 + k * 26;
          if (ty >= y - 13 && ty <= y + 13) {
            if (k >= nc) break;
            if (tx >= 26 && tx <= 70) fc[gEdit][k] -= 0.5f;
            else if (tx >= 170 && tx <= 214) fc[gEdit][k] += 0.5f;
            else break;
            if (fc[gEdit][k] > 10.0f) fc[gEdit][k] = 10.0f;
            if (fc[gEdit][k] < -10.0f) fc[gEdit][k] = -10.0f;
            drawGraphPage();
            break;
          }
        }
      }
      break;
    }

    case PAGE_TXT: {
      if (backHit(tx, ty)) {
        page = PAGE_FILES;
        drawFilesPage();
        break;
      }
      if (ty >= 284 && ty <= 316) {
        int maxTop = txtLineCount - TXT_ROWS;
        if (maxTop < 0) maxTop = 0;
        if (tx <= 60) {
          txtTop -= TXT_ROWS;
          if (txtTop < 0) txtTop = 0;
        } else if (tx <= 108) {
          if (txtTop > 0) txtTop--;
        } else if (tx >= 180) {
          txtTop += TXT_ROWS;
          if (txtTop > maxTop) txtTop = maxTop;
        } else if (tx >= 132) {
          if (txtTop < maxTop) txtTop++;
        }
        drawTxtPage();
      }
      break;
    }

    case PAGE_GPIO: {
      if (backHit(tx, ty)) {
        page = PAGE_HOME;
        drawMenuGrid();
        break;
      }
      if (ty >= 200 && ty <= 240) {
        page = PAGE_RGB;
        drawRgbPage();
        break;
      }
      if (ty >= 252 && ty <= 292) {
        page = PAGE_WAVE;
        drawWavePage();
        break;
      }
      for (int i = 0; i < GPIO_COUNT; i++) {
        int y = 46 + i * 34;
        if (ty < y || ty > y + 30) continue;
        if (tx >= 78 && tx <= 122) {
          if (!gpioInputOnly(i)) {
            gpioMode[i] = gpioMode[i] ? 0 : 1;
            if (gpioMode[i]) {
              pinMode(gpioPins[i], INPUT_PULLUP);
            } else {
              pinMode(gpioPins[i], OUTPUT);
              digitalWrite(gpioPins[i], gpioState[i] ? HIGH : LOW);
            }
            Serial.printf("GPIO %d mode=%s\n", gpioPins[i], gpioMode[i] ? "IN" : "OUT");
            drawGpioPage();
          }
          break;
        } else if (tx >= 126 && tx <= 232) {
          if (gpioMode[i] == 0) {
            gpioState[i] = !gpioState[i];
            digitalWrite(gpioPins[i], gpioState[i] ? HIGH : LOW);
            Serial.printf("GPIO %d -> %d\n", gpioPins[i], gpioState[i]);
            drawGpioPage();
          }
          break;
        }
      }
      break;
    }

    case PAGE_WAVE: {
      if (wavePinPick) {
        int n = waveMode == 0 ? WAVEPIN_COUNT : WAVEOUT_COUNT;
        int hit = -1;
        for (int i = 0; i < n; i++) {
          int y = pinPickY + 28 + i * 22;
          if (ty >= y && ty <= y + 20 && tx >= 58 && tx <= 182) { hit = i; break; }
        }
        if (hit >= 0) {
          if (waveMode == 0) wavePinIdx = hit; else waveOutIdx = hit;
          if (waveMode == 1 && waveOutOn) waveOutputStart();
        }
        wavePinPick = false;
        drawWavePage();
        break;
      }
      if (backHit(tx, ty)) {
        if (waveOutOn) { ledcWriteTone(3, 0); waveOutOn = false; }
        page = PAGE_GPIO;
        drawGpioPage();
        break;
      }
      if (ty >= 44 && ty <= 66) {
        waveMode = (tx <= 120) ? 0 : 1;
        drawWavePage();
        break;
      }
      if (ty >= 68 && ty <= 92) {
        wavePinPick = true;
        drawPinPick();
        break;
      }
      if (waveMode == 0) {
        if (ty >= 258 && ty <= 306) {
          if (tx <= 120) {
            sampleWave();
          } else if (sdOk) {
            File f = SD.open(GPIOCAP_FILE, FILE_WRITE);
            if (f) {
              for (int i = 0; i < waveN; i++) f.println(waveBuf[i]);
              f.close();
              Serial.println("saved /gpio_cap.txt");
            }
          }
          drawWavePage();
        }
      } else {
        if (ty >= 138 && ty <= 182) {
          if (tx <= 80) { waveFreq /= 1.5f; if (waveFreq < 10.0f) waveFreq = 10.0f; }
          else if (tx >= 160) { waveFreq *= 1.5f; if (waveFreq > 20000.0f) waveFreq = 20000.0f; }
          if (waveOutOn) { ledcWriteTone(3, (uint32_t)waveFreq); ledcWrite(3, waveDuty); }
          drawWavePage();
          break;
        }
        if (ty >= 198 && ty <= 226) {
          waveDuty = (tx - 12) * 1024 / 216;
          if (waveDuty < 0) waveDuty = 0;
          if (waveDuty > 1024) waveDuty = 1024;
          if (waveOutOn) ledcWrite(3, waveDuty);
          drawWavePage();
          break;
        }
        if (ty >= 244 && ty <= 304) {
          if (!waveOutOn) {
            waveOutputStart();
            waveOutOn = true;
          } else {
            ledcWriteTone(3, 0);
            waveOutOn = false;
          }
          drawWavePage();
        }
      }
      break;
    }

    case PAGE_RGB: {
      if (backHit(tx, ty)) {
        page = PAGE_GPIO;
        drawGpioPage();
        break;
      }
      int ddx = tx - RWHEEL_CX, ddy = ty - RWHEEL_CY;
      if (ddx * ddx + ddy * ddy <= RWHEEL_R * RWHEEL_R) {
        float a = atan2f((float)ddy, (float)ddx);
        rgbH = (a + PI) / (2.0f * PI);
        float d = sqrtf((float)(ddx * ddx + ddy * ddy)) / (float)RWHEEL_R;
        rgbS = d > 1.0f ? 1.0f : d;
        applyRgb();
        drawRgbPage();
        break;
      }
      if (ty >= 188 && ty <= 212) {
        float v = (tx - 26) / 190.0f;
        if (v < 0) v = 0;
        if (v > 1) v = 1;
        rgbV = v;
        applyRgb();
        drawRgbPage();
        break;
      }
      if (ty >= 214 && ty <= 246) {
        int k = (tx - 14) / 36;
        if (k >= 0 && k < 6) {
          rgbH = k / 6.0f;
          rgbS = 1.0f;
          if (rgbV < 0.2f) rgbV = 1.0f;
          applyRgb();
          drawRgbPage();
        }
        break;
      }
      if (ty >= 254 && ty <= 290) {
        rgbV = 0;
        applyRgb();
        drawRgbPage();
        break;
      }
      break;
    }

    case PAGE_WORDS: {
      if (backHit(tx, ty)) {
        page = PAGE_HOME;
        drawMenuGrid();
        break;
      }
      if (ty <= 44 && tx >= 146 && tx <= 236) {
        autoPron = !autoPron;
        savePrefs();
        drawWordsHome();
        Serial.printf("autoPron=%d\n", autoPron ? 1 : 0);
        break;
      }
      for (int i = 0; i < 4; i++) {
        int y = 46 + i * 56;
        if (ty >= y && ty <= y + 48 && tx >= 8 && tx <= 232) {
          bool arrow = (i < 2 && tx >= 180);
          if (i == 0) {
            if (arrow) {
              wrPage = 0;
              page = PAGE_WRECK;
              drawRecWeeks();
            } else {
              page = PAGE_WMODE;
              enterWordMode(1);
            }
          } else if (i == 1) {
            if (arrow) {
              wrPage = 0;
              page = PAGE_WQUIZ;
              drawQuizWeeks();
            } else {
              page = PAGE_WMODE;
              enterWordMode(2);
            }
          } else if (i == 2) {
            wlPage = 0;
            page = PAGE_WLIST;
            drawWeeksPage();
          } else {
            wrPage = 0;
            page = PAGE_WADDPICK;
            drawAddPick();
          }
          break;
        }
      }
      break;
    }

    case PAGE_WADDPICK: {
      if (backHit(tx, ty)) {
        page = PAGE_WORDS;
        drawWordsHome();
        break;
      }
      int pages = (wGroupCount + WLIST_ROWS - 1) / WLIST_ROWS;
      if (pages < 1) pages = 1;
      if (ty >= 274 && ty <= 312) {
        if (tx <= 80 && wrPage > 0) { wrPage--; drawAddPick(); }
        else if (tx >= 160 && wrPage < pages - 1) { wrPage++; drawAddPick(); }
        break;
      }
      if (ty >= WLIST_TOP && ty < WLIST_TOP + WLIST_ROWS * WLIST_PITCH) {
        int r = (ty - WLIST_TOP) / WLIST_PITCH;
        int gi = wGroupCount - 1 - (wrPage * WLIST_ROWS + r);
        if (gi >= 0 && gi < wGroupCount) {
          wAddGroup = gi;
          wordsLoadGroup(gi);
          wNewBuf = "";
          page = PAGE_WNEW;
          drawWordNewPage();
        }
      }
      break;
    }

    case PAGE_WRECK: {
      if (backHit(tx, ty)) {
        page = PAGE_WORDS;
        drawWordsHome();
        break;
      }
      int pages = (wGroupCount + WLIST_ROWS - 1) / WLIST_ROWS;
      if (pages < 1) pages = 1;
      if (ty >= 274 && ty <= 312) {
        if (tx <= 80 && wrPage > 0) { wrPage--; drawRecWeeks(); }
        else if (tx >= 160 && wrPage < pages - 1) { wrPage++; drawRecWeeks(); }
        break;
      }
      if (ty >= WLIST_TOP && ty < WLIST_TOP + WLIST_ROWS * WLIST_PITCH) {
        int r = (ty - WLIST_TOP) / WLIST_PITCH;
        int gi = wGroupCount - 1 - (wrPage * WLIST_ROWS + r);
        if (gi >= 0 && gi < wGroupCount) {
          wrGroup = gi;
          page = PAGE_WFILT;
          drawPassFilter();
        }
      }
      break;
    }

    case PAGE_WFILT: {
      if (backHit(tx, ty)) {
        page = PAGE_WRECK;
        drawRecWeeks();
        break;
      }
      if (ty >= 240 && ty <= 284 && tx >= 55 && tx <= 185) {
        startWeekRecite(wrGroup);
        break;
      }
      if (ty >= 52 && ty <= 238) {
        int c = (tx - 6) / 78;
        int r = (ty - 52) / 56;
        int i = r * 3 + c;
        if (c >= 0 && c < 3 && i >= 0 && i < 7) {
          if (i == 0) wrSelAll = !wrSelAll;
          else {
            int p = i - 1;
            wrSel[p] = !wrSel[p];
            if (wrSel[p]) wrSelAll = false;
          }
          drawPassFilter();
        }
      }
      break;
    }

    case PAGE_WQUIZ: {
      if (backHit(tx, ty)) {
        page = PAGE_WORDS;
        drawWordsHome();
        break;
      }
      if (ty >= 48 && ty <= 74 && tx >= 55 && tx <= 185) {
        wqCountPass = !wqCountPass;
        drawQuizWeeks();
        break;
      }
      if (ty >= 274 && ty <= 312) {
        int pages = (wGroupCount + 4) / 5;
        if (pages < 1) pages = 1;
        if (tx <= 80 && wrPage > 0) { wrPage--; drawQuizWeeks(); }
        else if (tx >= 160 && wrPage < pages - 1) { wrPage++; drawQuizWeeks(); }
        break;
      }
      if (ty >= 84 && ty < 84 + 5 * 38) {
        int r = (ty - 84) / 38;
        int gi = wGroupCount - 1 - (wrPage * 5 + r);
        if (gi >= 0 && gi < wGroupCount) {
          startWeekQuiz(gi, wqCountPass);
        }
      }
      break;
    }

    case PAGE_WLIST: {
      if (backHit(tx, ty)) {
        page = PAGE_WORDS;
        drawWordsHome();
        break;
      }
      int pages = (wGroupCount + WLIST_ROWS - 1) / WLIST_ROWS;
      if (pages < 1) pages = 1;
      if (ty >= 274 && ty <= 312) {
        if (tx <= 80 && wlPage > 0) { wlPage--; drawWeeksPage(); }
        else if (tx >= 160 && wlPage < pages - 1) { wlPage++; drawWeeksPage(); }
        break;
      }
      if (ty >= WLIST_TOP && ty < WLIST_TOP + WLIST_ROWS * WLIST_PITCH) {
        int r = (ty - WLIST_TOP) / WLIST_PITCH;
        int gi = wGroupCount - 1 - (wlPage * WLIST_ROWS + r);
        if (gi >= 0 && gi < wGroupCount) {
          if (tx >= 190) {
            wStar[gi] = !wStar[gi];
            wStarSave();
            drawWeeksPage();
          } else {
            wvGroup = gi;
            wvIdx = 0;
            wvTest = false;
            wordsLoadGroup(gi);
            page = PAGE_WVIEW;
            drawWeekView();
          }
        }
      }
      break;
    }

    case PAGE_WVIEW: {
      if (backHit(tx, ty)) {
        page = PAGE_WLIST;
        drawWeeksPage();
        break;
      }
      if (tx >= 178 && ty < 34) {
        wvTest = !wvTest;
        wvShown = false;
        drawWeekView();
        break;
      }
      if (tx >= 190 && ty >= 50 && ty <= 84) {
        if (wvIdx >= 0 && wvIdx < wordCount) {
          if (!pronPlayWord(words[wvIdx])) {
            lcd.fillRoundRect(60, 226, 120, 22, 6, GH_CARD);
            lcd.setTextDatum(middle_center);
            lcd.setTextSize(F_SMALL);
            lcd.setTextColor(GH_MUTED, GH_CARD);
            lcd.drawString("no audio", 120, 237);
            delay(500);
          }
        }
        drawWeekView();
        break;
      }
      if (wvTest && ty >= 208 && ty <= 256 && tx >= 56 && tx <= 184) {
        wvShown = !wvShown;
        drawWeekView();
        break;
      }
      if (ty >= 256) {
        if (tx < 120) {
          if (wvIdx > 0) { wvIdx--; wvShown = false; drawWeekView(); }
        } else {
          if (wvIdx + 1 < wordCount) { wvIdx++; wvShown = false; drawWeekView(); }
          else if (wvTest) { wvIdx = 0; wvShown = false; drawWeekView(); }
        }
        break;
      }
      break;
    }

    case PAGE_WMODE: {
      if (tx <= 48 && ty >= 50 && ty <= 84) {
        if (wordIdx >= 0 && wordIdx < wordCount) {
          if (!pronPlayWord(words[wordIdx])) {
            lcd.fillRoundRect(60, 226, 120, 22, 6, GH_CARD);
            lcd.setTextDatum(middle_center);
            lcd.setTextSize(F_SMALL);
            lcd.setTextColor(GH_MUTED, GH_CARD);
            lcd.drawString("no audio", 120, 237);
            delay(500);
          }
        }
        drawWordBody();
        break;
      }
      if (ty < 44 && tx < 50) {
        page = PAGE_WORDS;
        drawWordsHome();
        break;
      }

      if (ty >= 256 && wordIdx < 0) {
        page = PAGE_WORDS;
        drawWordsHome();
        break;
      }
      if (ty >= 256) {
        if (wordMode == 1 || wordMode == 3) {
          if (tx < 80) {
            wCandPos = (wCandPos - 2 + wCandN) % (wCandN ? wCandN : 1);
            wordNext(); drawWordHeader(); drawWordBody();
          } else if (tx > 160) {
            if (wCandPos >= wCandN) {
              if (wAdvanceGroup()) {
                wordNext(); drawWordHeader(); drawWordBody(); drawWordButtons();
              } else {
                page = PAGE_WORDS;
                drawWordsHome();
              }
            } else {
              wordNext(); drawWordHeader(); drawWordBody();
            }
          }
        } else if (!wordRevealed) {
          wordRevealed = true; drawWordBody(); drawWordButtons();
        } else {
          wordAnswer(tx > 120);
        }
      }
      break;
    }

    case PAGE_APHOT: {
      if (backHit(tx, ty)) {
        page = PAGE_SETTINGS;
        setPage = 1;
        drawSettingsPage();
      } else if (ty >= 56 && ty <= 100 && tx >= 50 && tx <= 190) {
        setHotspot(!apEnabled);
        prefsDirty = true;
        drawApHotspot();
      }
      break;
    }

    case PAGE_ABOUT:
      page = PAGE_HOME;
      drawMenuGrid();
      break;
  }
}

void bootAnimation() {
  lcd.fillScreen(TFT_BLACK);
  lcd.pushImage((240 - ESP_LOGO_W) / 2, 26, ESP_LOGO_W, ESP_LOGO_H, ESP_LOGO);

  lcd.setFont(&fonts::efontCN_24);
  lcd.setTextDatum(top_center);
  lcd.setTextColor(TFT_WHITE, TFT_BLACK);
  lcd.drawString("乐鑫科技", 120, 158);

  lcd.setFont(&fonts::efontCN_16);
  lcd.setTextColor(GH_MUTED, TFT_BLACK);
  lcd.drawString("ESP32-2432S028R", 120, 194);

  const int bx = 40, by = 248, bw = 160, bh = 8;
  lcd.drawRoundRect(bx, by, bw, bh, 4, GH_BORDER);
  uint32_t t0 = millis();
  while (millis() - t0 < 2000) {
    int f = (int)((uint64_t)(millis() - t0) * bw / 2000);
    lcd.fillRoundRect(bx, by, f, bh, 4, GH_BLUE);
    delay(15);
  }
  lcd.setFont(&fonts::Font0);
}

// ---------- DS3231 RTC (I2C: SDA=27, SCL=22) ----------
#define RTC_SDA 27
#define RTC_SCL 22
#include "driver/i2c.h"
bool rtcOk = false;

uint8_t rtcBcd2Dec(uint8_t b) { return (b >> 4) * 10 + (b & 0x0F); }
uint8_t rtcDec2Bcd(uint8_t d) { return ((d / 10) << 4) | (d % 10); }

bool rtcReadDate(int &y, int &mo, int &da, int &hh, int &mm, int &ss) {
  uint8_t reg = 0x00, b[7];
  if (i2c_master_write_read_device(I2C_NUM_0, 0x68, &reg, 1, b, 7, pdMS_TO_TICKS(50)) != ESP_OK) return false;
  ss = rtcBcd2Dec(b[0] & 0x7F);
  mm = rtcBcd2Dec(b[1]);
  hh = rtcBcd2Dec(b[2] & 0x3F);
  da = rtcBcd2Dec(b[4]);
  mo = rtcBcd2Dec(b[5] & 0x1F);
  y = 2000 + rtcBcd2Dec(b[6]);
  if (y < 2000 || y > 2099 || mo < 1 || mo > 12 || da < 1 || da > 31) return false;
  return true;
}

void rtcWriteNow() {
  if (!rtcOk) return;
  struct tm ti;
  if (!getLocalTime(&ti, 0)) return;
  uint8_t b[8];
  b[0] = 0x00;
  b[1] = rtcDec2Bcd(ti.tm_sec);
  b[2] = rtcDec2Bcd(ti.tm_min);
  b[3] = rtcDec2Bcd(ti.tm_hour);
  b[4] = rtcDec2Bcd(ti.tm_wday + 1);
  b[5] = rtcDec2Bcd(ti.tm_mday);
  b[6] = rtcDec2Bcd(ti.tm_mon + 1);
  b[7] = rtcDec2Bcd((ti.tm_year + 1900) % 100);
  i2c_master_write_to_device(I2C_NUM_0, 0x68, b, 8, pdMS_TO_TICKS(50));
  Serial.println("RTC updated from NTP");
}

void rtcInit() {
  i2c_config_t conf;
  memset(&conf, 0, sizeof(conf));
  conf.mode = I2C_MODE_MASTER;
  conf.sda_io_num = RTC_SDA;
  conf.scl_io_num = RTC_SCL;
  conf.sda_pullup_en = GPIO_PULLUP_ENABLE;
  conf.scl_pullup_en = GPIO_PULLUP_ENABLE;
  conf.master.clk_speed = 100000;
  esp_err_t e1 = i2c_param_config(I2C_NUM_0, &conf);
  esp_err_t e2 = i2c_driver_install(I2C_NUM_0, I2C_MODE_MASTER, 0, 0, 0);
  Serial.printf("i2c cfg=%d install=%d\n", (int)e1, (int)e2);
  uint8_t reg = 0x00, b[1];
  rtcOk = (i2c_master_write_read_device(I2C_NUM_0, 0x68, &reg, 1, b, 1, pdMS_TO_TICKS(50)) == ESP_OK);
  Serial.println(rtcOk ? "DS3231 found" : "DS3231 not found");
}

void setup() {
  Serial.setRxBufferSize(8192);
  Serial.begin(115200);
  Serial.setTimeout(200);
  delay(300);

  audioLogger = &Serial;

  prefs.begin("cyd", false);
  brightness = prefs.getUChar("bright", 128);
  sleepIdx = prefs.getUChar("sleep", 0);
  screenIdx = prefs.getUChar("scr", 0);
  playSpeed = prefs.getFloat("speed", 1.0f);
  rot = prefs.getUChar("rot", 0);
  if (sleepIdx > 4) sleepIdx = 0;
  if (screenIdx > 4) screenIdx = 0;
  sleepMin = sleepOpts[sleepIdx];
  if (sleepMin > 0) sleepDeadline = millis() + sleepMin * 60000UL;
  Serial.printf("prefs: bright=%u sleep=%d scr=%d speed=%.2f rot=%u\n",
                brightness, sleepIdx, screenIdx, playSpeed, rot);

  for (int i = 0; i < GPIO_COUNT; i++) {
    if (gpioMode[i]) {
      pinMode(gpioPins[i], INPUT_PULLUP);
      gpioState[i] = 0;
    } else {
      pinMode(gpioPins[i], OUTPUT);
      gpioState[i] = 0;
      digitalWrite(gpioPins[i], LOW);
    }
  }

  ledcSetup(0, 5000, 8);
  ledcAttachPin(rgbPins[0], 0);
  ledcSetup(1, 5000, 8);
  ledcAttachPin(rgbPins[1], 1);
  ledcSetup(2, 5000, 8);
  ledcAttachPin(rgbPins[2], 2);
  for (int k = 0; k < 3; k++) { rgbLevel[k] = 0; ledcWrite(k, 255); }

  initSd();
  loadPos();
  loadPlaylist();
  pruneMediaLists();
  wordsMigrateDir();
  wordsRebuildSource();
  wordsBoot();
  wStarLoad();
  pinMode(22, INPUT_PULLDOWN);
  pinMode(27, INPUT_PULLDOWN);
  pinMode(35, INPUT_PULLDOWN);

  lcd.init();
  lcd.setRotation(rot);
  lcd.setBrightness(brightness);

  bootAnimation();

  connectWiFi();
  wordWsSetup();
  configTime(8 * 3600, 0, "pool.ntp.org", "ntp.aliyun.com");

  gB.ok = false;
  gErr = "loading...";
  page = PAGE_WORDS;
  drawWordsHome();

  lastActivity = millis();
  Serial.println("CYD ready");
}

void redrawCurrentPage() {
  switch (page) {
    case PAGE_CAM: lcd.setRotation(1); lcd.fillScreen(TFT_BLACK); break;
    case PAGE_CAMPHOTO: lcd.setRotation(1); lcd.fillScreen(TFT_BLACK); camPhotoShow(camPhotoIdx); break;
    case PAGE_HOME: drawMenuGrid(); break;
    case PAGE_BALANCE: drawBalancePage(); break;
    case PAGE_FILES: drawFilesPage(); break;
    case PAGE_MUSIC: drawMusicPage(); break;
    case PAGE_PLAYLIST: drawPlaylistPage(); break;
    case PAGE_GPIO: drawGpioPage(); break;
    case PAGE_WAVE: drawWavePage(); break;
    case PAGE_WORDS: drawWordsHome(); break;
    case PAGE_WLIST: drawWeeksPage(); break;
    case PAGE_WRECK: drawRecWeeks(); break;
    case PAGE_WFILT: drawPassFilter(); break;
    case PAGE_WQUIZ: drawQuizWeeks(); break;
    case PAGE_WADDPICK: drawAddPick(); break;
    case PAGE_WVIEW: drawWeekView(); break;
    case PAGE_WMODE: drawWordHeader(); drawWordBody(); drawWordButtons(); break;
    case PAGE_RGB: drawRgbPage(); break;
    case PAGE_SETTINGS: drawSettingsPage(); break;
    case PAGE_APHOT: drawApHotspot(); break;
    case PAGE_ABOUT: drawAboutPage(); break;
    case PAGE_CALC: drawCalcPage(); break;
    case PAGE_GRAPH: drawGraphPage(); break;
    case PAGE_NOTE: drawNotePage(); break;
    case PAGE_TXT: drawTxtPage(); break;
    case PAGE_NOTELIST: drawNoteListPage(); break;
    case PAGE_WIFI: drawWifiPage(); break;
    default: drawMenuGrid(); break;
  }
}

void loop() {
  serialPoll();
  if (serNeed >= 0) {
    if (millis() - serLast > 8000) {
      if (serFile) serFile.close();
      serNeed = -1;
      serGot = 0;
      Serial.println("SERIAL TIMEOUT -> UI resume");
      redrawCurrentPage();
    } else {
      delay(1);
      return;
    }
  }
  static uint32_t lastFetch = 0;
  static uint32_t lastWifiTry = 0;
  static bool firstRun = true;

  if (sleepMin > 0 && (int32_t)(millis() - sleepDeadline) >= 0) {
    Serial.println("sleep timer expired -> deep sleep");
    lcd.setBrightness(0);
    delay(300);
    esp_sleep_enable_ext0_wakeup(GPIO_NUM_0, 0);   // wake by BOOT button (IO0)
    esp_deep_sleep_start();
  }

  {
    static bool bootPrev = false;
    bool bootNow = (digitalRead(0) == LOW);
    if (!bootNow && bootPrev) {
      if (screenOff) {
        screenOff = false;
        lastActivity = millis();
        lcd.setBrightness(brightness);
        redrawCurrentPage();
        Serial.println("BOOT -> screen on");
      } else {
        screenOff = true;
        lcd.setBrightness(0);
        Serial.println("BOOT -> screen off");
      }
    }
    bootPrev = bootNow;
  }

  // GPIO22：开机首次 Words->Home 需两段确认（约 1s + 约 3s）；之后短按切换
  {
    static bool hgPrev = false;
    static int hgStage = 0;          // 0=待第一段 1=已武装
    static uint32_t hgDown = 0;
    static uint32_t hgArmAt = 0;
    static uint32_t hgFlashAt = 0;
    bool bNow = (digitalRead(22) == HIGH);
    uint32_t tNow = millis();

    if (hgFlashAt != 0 && (tNow - hgFlashAt) > 160) {
      hgFlashAt = 0;
      drawWordsTitleFlash(false);
    }

    if (!homeUnlocked && page == PAGE_WORDS) {
      if (bNow && !hgPrev) {
        hgDown = tNow;
      } else if (bNow && hgPrev) {
        uint32_t held = tNow - hgDown;
        if (hgStage == 1 && held >= 3000) {
          homeUnlocked = true;
          page = PAGE_HOME;
          drawMenuGrid();
          Serial.println("BTN22 gesture -> Home");
        }
      } else if (!bNow && hgPrev) {
        uint32_t held = tNow - hgDown;
        if (hgStage == 0 && held >= 700 && held <= 1800) {
          hgStage = 1;
          hgArmAt = tNow;
          drawWordsTitleFlash(true);
          hgFlashAt = tNow;
          Serial.printf("gesture stage1 %ums\n", (unsigned)held);
        } else {
          if (hgStage == 1) Serial.println("gesture aborted");
          hgStage = 0;
        }
      }
      if (hgStage == 1 && (tNow - hgArmAt) > 6000) {
        hgStage = 0;
        Serial.println("gesture timeout");
      }
    } else {
      if (bNow && !hgPrev) {
        hgDown = tNow;
      } else if (!bNow && hgPrev && (tNow - hgDown) > 40) {
        if (screenOff) {
          screenOff = false;
          lastActivity = millis();
          lcd.setBrightness(brightness);
        }
        if (page == PAGE_WORDS) {
          page = PAGE_HOME;
          drawMenuGrid();
          Serial.println("BTN22 -> Home");
        } else {
          page = PAGE_WORDS;
          filePopupShow = false;
          wDelConfirm = false;
          popupShow = false;
          imeMode = false;
          drawWordsHome();
          Serial.println("BTN22 -> Words");
        }
      }
    }
    hgPrev = bNow;
  }

  bool wifiUp = (WiFi.status() == WL_CONNECTED);
  static bool wifiPrev = false;
  static uint32_t lastNtp = 0;
  if (wifiUp && !wifiPrev) {
    Serial.print("WiFi connected, IP: ");
    Serial.println(WiFi.localIP());
    syncTime();
    lastNtp = millis();
    gRefresh = true;
  }
  wifiPrev = wifiUp;
  if (wifiUp && (lastNtp == 0 || millis() - lastNtp > 6UL * 3600 * 1000)) {
    syncTime();
    lastNtp = millis();
  }
  if (wifiOn && !wifiUp && millis() - lastWifiTry > 15000) {
    WiFi.reconnect();
    lastWifiTry = millis();
  }

  if (gRefresh || firstRun || millis() - lastFetch >= (uint32_t)REFRESH_SEC * 1000) {
    gRefresh = false;
    Balance b = fetchBalance();
    String err = b.ok ? "" : "check WiFi / API key";

    bool hasSpent = false;
    float spent = 0;
    if (b.ok) {
      float cur = b.total.toFloat();
      hasSpent = histSpent(3600, cur, spent);
      histPush(millis() / 1000, cur);
      Serial.print("balance=");
      Serial.print(cur, 2);
      Serial.print(" spent1h=");
      Serial.println(spent, 2);
    }

    gB = b;
    gErr = err;
    gHasSpent = hasSpent;
    gSpent = spent;

    if (page == PAGE_BALANCE) drawBalancePage();
    lastFetch = millis();
    firstRun = false;
  }

  static bool rtcSynced = false;
  if (rtcOk && !rtcSynced) {
    struct tm ti;
    if (getLocalTime(&ti, 0)) { rtcWriteNow(); rtcSynced = true; }
  }
  static uint32_t lastGpioRef = 0;
  if (page == PAGE_GPIO && !screenOff && millis() - lastGpioRef > 300) {
    lastGpioRef = millis();
    drawGpioPage();
  }

  {
    int32_t ax = 0, ay = 0;
    if (lcd.getTouch(&ax, &ay)) lastActivity = millis();
  }

  if (prefsDirty && millis() - lastActivity > 1500) {
    savePrefs();
    prefsDirty = false;
  }

  if (!screenOff && screenOpts[screenIdx] > 0 &&
      millis() - lastActivity > (uint32_t)screenOpts[screenIdx] * 60000UL) {
    screenOff = true;
    lcd.setBrightness(0);
    Serial.println("auto screen off");
  }

  if (wordWsStarted) wordWs.handleClient();
  if (page == PAGE_CAM && camReady && !camParams) drawCamFrame();
  if (page == PAGE_CAM && !camReady && camWaitStart && millis() - camWaitStart > 90000) {
    camWaitStart = 0;
    page = PAGE_HOME;
    lcd.setRotation(rot);
    drawMenuGrid();
  }
  {
    static uint32_t wbSince = 0;
    if (wordBusy) {
      if (wbSince == 0) wbSince = millis();
      else if (millis() - wbSince > 60000) {
        wordBusy = false;
        wbSince = 0;
        Serial.println("wordBusy timeout -> UI resume");
        redrawCurrentPage();
      }
    } else wbSince = 0;
  }

  handleTouch();
  if (pronPending) {
    pronPending = false;
    if (!screenOff && page == PAGE_WMODE && wordIdx >= 0 && wordIdx < wordCount) {
      pronPlayWord(words[wordIdx]);
    }
  }
  delay(20);
}
