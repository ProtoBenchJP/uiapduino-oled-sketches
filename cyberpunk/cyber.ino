// UIAPduino Pro Micro CH32V003 + 0.96inch OLED (SSD1306/SSD1315, I2C)
// サイバーパンク風の疑似 HUD "NEURAL//LINK" (オリジナル)。
//   起動 (グリッチするタイトル) → ダッシュボード (レーダー / 脈打つ波形 / メーター / 16 進の流れ)
//   → 暗号解読 (文字がばらけて 1 つずつ確定) → ターゲットロック (回るワイヤーフレーム + 照準) → 最初から
// 画面のところどころが反転・ずれる「グリッチ」と、流れる走査線つき。
// 配線: SDA = D3 (PC1), SCL = D4 (PC2), VDD = 3V3, GND = GND
// I2C は コアの軽量版 Wiremin を使う (Wire.h と同時には使えない)。要: UIAPduino コア v1.2.0 以降
// 時刻だけから画面を作る (状態を持たない) ので、乱数も A0 も要らない。RAM: フレームバッファ 1KB のみ。

#include <Wiremin.h>
#include <stdint.h>
#include <string.h>

#define OLED_ADDR 0x3C     // 映らなければ 0x3D
#define I2C_HZ    400000UL // 速くしたいときは 800000UL
#define SPEED     100      // 進む速さ (百分率)。50 でゆっくり、200 で 2 倍速

// ---------------------------------------------------------------- 時間割 (ms)
#define T_DASH   2800      // ダッシュボード
#define T_ICE    9800      // 暗号解読
#define T_LOCK   14000     // ターゲットロック
#define T_END    19000     // 1 周の長さ (最後は一瞬だけ真っ暗)

// ---------------------------------------------------------------- 5x7 フォント (ASCII 32 〜 95)
static const uint8_t FONT[64][5] = {
  {0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x5F,0x00,0x00},{0x00,0x07,0x00,0x07,0x00},{0x14,0x7F,0x14,0x7F,0x14},
  {0x24,0x2A,0x7F,0x2A,0x12},{0x23,0x13,0x08,0x64,0x62},{0x36,0x49,0x55,0x22,0x50},{0x00,0x05,0x03,0x00,0x00},
  {0x00,0x1C,0x22,0x41,0x00},{0x00,0x41,0x22,0x1C,0x00},{0x14,0x08,0x3E,0x08,0x14},{0x08,0x08,0x3E,0x08,0x08},
  {0x00,0x50,0x30,0x00,0x00},{0x08,0x08,0x08,0x08,0x08},{0x00,0x60,0x60,0x00,0x00},{0x20,0x10,0x08,0x04,0x02},
  {0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4B,0x31},
  {0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},
  {0x36,0x49,0x49,0x49,0x36},{0x06,0x49,0x49,0x29,0x1E},{0x00,0x36,0x36,0x00,0x00},{0x00,0x56,0x36,0x00,0x00},
  {0x08,0x14,0x22,0x41,0x00},{0x14,0x14,0x14,0x14,0x14},{0x00,0x41,0x22,0x14,0x08},{0x02,0x01,0x51,0x09,0x06},
  {0x32,0x49,0x79,0x41,0x3E},{0x7E,0x11,0x11,0x11,0x7E},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},
  {0x7F,0x41,0x41,0x22,0x1C},{0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x09,0x01},{0x3E,0x41,0x49,0x49,0x7A},
  {0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},{0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},
  {0x7F,0x40,0x40,0x40,0x40},{0x7F,0x02,0x0C,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},
  {0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},{0x7F,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},
  {0x01,0x01,0x7F,0x01,0x01},{0x3F,0x40,0x40,0x40,0x3F},{0x1F,0x20,0x40,0x20,0x1F},{0x3F,0x40,0x38,0x40,0x3F},
  {0x63,0x14,0x08,0x14,0x63},{0x07,0x08,0x70,0x08,0x07},{0x61,0x51,0x49,0x45,0x43},{0x00,0x7F,0x41,0x41,0x00},
  {0x02,0x04,0x08,0x10,0x20},{0x00,0x41,0x41,0x7F,0x00},{0x04,0x02,0x01,0x02,0x04},{0x40,0x40,0x40,0x40,0x40}
};

// ---------------------------------------------------------------- 描画の道具
static uint8_t fb[1024];     // 128 x 64 (1 バイト = 縦 8 画素)

static void fillRect(int x, int y, int w, int h, uint8_t mode) {   // mode 0: 点灯 1: 消灯 2: 反転
  for (int yy = y; yy < y + h; yy++) {
    if (yy < 0 || yy > 63) continue;
    for (int xx = x; xx < x + w; xx++) {
      if (xx < 0 || xx > 127) continue;
      uint8_t m = (uint8_t)(1u << (yy & 7));
      uint8_t &b = fb[(yy >> 3) * 128 + xx];
      if (mode == 0) b |= m; else if (mode == 1) b &= (uint8_t)~m; else b ^= m;
    }
  }
}
static void drawChar(int x, int y, char c, int s, uint8_t mode) {
  if (c >= 'a' && c <= 'z') c -= 32;
  if (c < 32 || c > 95) c = 32;
  const uint8_t *g = FONT[c - 32];
  for (int col = 0; col < 5; col++)
    for (int row = 0; row < 7; row++)
      if ((g[col] >> row) & 1) fillRect(x + col * s, y + row * s, s, s, mode);
}
static void drawStr(int x, int y, const char *str, int n, int s, uint8_t mode) {   // n 文字まで (負なら全部)
  for (int i = 0; str[i] && (n < 0 || i < n); i++) drawChar(x + i * 6 * s, y, str[i], s, mode);
}
static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void hline(int x0, int x1, int y, int dash) {   // dash 0: 実線, それ以外: 点線
  for (int x = x0; x <= x1; x++) if (!dash || ((x / dash) & 1) == 0) fillRect(x, y, 1, 1, 0);
}
static uint32_t hash32(uint32_t x) {
  x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; x ^= x >> 16;
  return x;
}

// ---------------------------------------------------------------- 効果
static void tear(int I, uint32_t t) {                  // 8 行ごとに横へずらす / 消す (I: 0..8)
  for (int p = 0; p < 8; p++) {
    uint32_t h = hash32((uint32_t)p * 7u + (t >> 6) * 13u);
    uint8_t *row = fb + p * 128;
    if ((int)((h >> 9) % 16u) < I / 2) { memset(row, 0, 128); continue; }
    if ((h & 3) == 0) continue;
    int s = (int)((h >> 3) % (uint32_t)(8 * I + 1)) - 4 * I;
    if (s > 0) { memmove(row + s, row, 128 - s); memset(row, 0, s); }
    else if (s < 0) { memmove(row, row - s, 128 + s); memset(row + 128 + s, 0, -s); }
  }
}
// ---------------------------------------------------------------- 文字を打つ (タイプライター)
static int curX, curY;                                  // 最後に打っている行の末尾 (カーソル位置)
static void typeAt(int x, int y, const char *str, int32_t tl, int ms) {   // tl: その行が始まってからの時間
  if (tl < 0) return;
  int n = (int)(tl / ms) + 1, len = slen(str);
  if (n > len) n = len;
  drawStr(x, y, str, n, 1, 0);
  curX = x + n * 6; curY = y;
}
// ---------------------------------------------------------------- 三角関数 (256 = 一周)
static const int8_t SIN[256] = {
  0,3,6,9,12,16,19,22,25,28,31,34,37,40,43,46,
  49,51,54,57,60,63,65,68,71,73,76,78,81,83,85,88,
  90,92,94,96,98,100,102,104,106,107,109,111,112,113,115,116,
  117,118,120,121,122,122,123,124,125,125,126,126,126,127,127,127,
  127,127,127,127,126,126,126,125,125,124,123,122,122,121,120,118,
  117,116,115,113,112,111,109,107,106,104,102,100,98,96,94,92,
  90,88,85,83,81,78,76,73,71,68,65,63,60,57,54,51,
  49,46,43,40,37,34,31,28,25,22,19,16,12,9,6,3,
  0,-3,-6,-9,-12,-16,-19,-22,-25,-28,-31,-34,-37,-40,-43,-46,
  -49,-51,-54,-57,-60,-63,-65,-68,-71,-73,-76,-78,-81,-83,-85,-88,
  -90,-92,-94,-96,-98,-100,-102,-104,-106,-107,-109,-111,-112,-113,-115,-116,
  -117,-118,-120,-121,-122,-122,-123,-124,-125,-125,-126,-126,-126,-127,-127,-127,
  -127,-127,-127,-127,-126,-126,-126,-125,-125,-124,-123,-122,-122,-121,-120,-118,
  -117,-116,-115,-113,-112,-111,-109,-107,-106,-104,-102,-100,-98,-96,-94,-92,
  -90,-88,-85,-83,-81,-78,-76,-73,-71,-68,-65,-63,-60,-57,-54,-51,
  -49,-46,-43,-40,-37,-34,-31,-28,-25,-22,-19,-16,-12,-9,-6,-3
};
static inline int sn(uint8_t a) { return SIN[a]; }
static inline int cs(uint8_t a) { return SIN[(uint8_t)(a + 64)]; }

// ---------------------------------------------------------------- 図形
static void px(int x, int y) { fillRect(x, y, 1, 1, 0); }
static void line(int x0, int y0, int x1, int y1, int dash) {   // dash 0: 実線, n: n 画素ごとに点滅する点線
  int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
  int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
  int err = dx + dy, n = 0;
  for (;;) {
    if (!dash || ((n / dash) & 1) == 0) px(x0, y0);
    if (x0 == x1 && y0 == y1) break;
    int e2 = 2 * err;
    if (e2 >= dy) { err += dy; x0 += sx; }
    if (e2 <= dx) { err += dx; y0 += sy; }
    n++;
  }
}
static void circle(int cx, int cy, int r, int step) {
  for (int a = 0; a < 256; a += step) px(cx + ((r * cs((uint8_t)a)) >> 7), cy + ((r * sn((uint8_t)a)) >> 7));
}
static void chamfer(int x, int y, int w, int h, int c) {      // 角を斜めに落とした枠
  line(x + c, y, x + w - 1, y, 0);
  line(x + w - 1, y, x + w - 1, y + h - 1 - c, 0);
  line(x + w - 1, y + h - 1 - c, x + w - 1 - c, y + h - 1, 0);
  line(x + w - 1 - c, y + h - 1, x, y + h - 1, 0);
  line(x, y + h - 1, x, y + c, 0);
  line(x, y + c, x + c, y, 0);
}
static void bracket(int x, int y, int w, int h, int l) {      // 四隅だけの照準枠
  line(x, y, x + l, y, 0); line(x, y, x, y + l, 0);
  line(x + w, y, x + w - l, y, 0); line(x + w, y, x + w, y + l, 0);
  line(x, y + h, x + l, y + h, 0); line(x, y + h, x, y + h - l, 0);
  line(x + w, y + h, x + w - l, y + h, 0); line(x + w, y + h, x + w, y + h - l, 0);
}
static void meter(int x, int y, int w, int h, int v) {        // v: 0..100 (目盛りつきメーター)
  fillRect(x, y, w, h, 0);
  fillRect(x + 1, y + 1, w - 2, h - 2, 1);
  int fw = ((w - 2) * v) / 100;
  for (int i = 0; i < fw; i++) if (i % 3 != 2) fillRect(x + 1 + i, y + 1, 1, h - 2, 0);
}
static int tri(uint32_t u) { int v = (int)(u & 127); return v > 64 ? 128 - v : v; }   // 0..64..0 の三角波
static char hexc(int v) { return "0123456789ABCDEF"[v & 15]; }
static void num(char *o, int v, int digits) { for (int i = digits - 1; i >= 0; i--) { o[i] = (char)('0' + v % 10); v /= 10; } o[digits] = 0; }

// ---------------------------------------------------------------- 上の帯 (タイトルと電波)
static void topBar(const char *title, uint32_t tl, bool warn) {
  if (warn) { fillRect(0, 0, 98, 9, 0); drawStr(2, 1, "!! INTRUSION !!", -1, 1, 2); }
  else drawStr(2, 1, title, -1, 1, 0);
  hline(0, 127, 9, 0);
  int lv = 1 + (int)((tl / 600) % 4);
  for (int i = 0; i < 4; i++) {
    int h = 1 + i * 2, x = 104 + i * 5;
    if (i < lv) fillRect(x, 8 - h, 3, h, 0); else px(x + 1, 7);
  }
}

// ---------------------------------------------------------------- 画面 1: 起動タイトル
static void sceneTitle(uint32_t tl) {
  if (tl >= 200) chamfer(2, 2, 124, 60, 5);
  bool show = tl > 300 && (tl > 900 || (hash32(tl / 50) & 1));
  if (show) {
    drawStr(11, 14, "NEURAL", -1, 3, 0);
    if (hash32(tl / 60) % 4 == 0) drawStr(14, 14, "NEURAL", -1, 3, 2);      // ずれた残像
  }
  if (tl >= 1000) {
    uint32_t p = tl - 1000; if (p > 1500) p = 1500;
    int pc = (int)((p * 100u) / 1500u);
    char s[10]; memcpy(s, "SYNC ", 5); num(s + 5, pc, 3);
    drawStr(8, 40, s, -1, 1, 0);
    drawStr(8 + 9 * 6, 40, "%", -1, 1, 0);
    meter(8, 51, 112, 7, pc);
  }
}

// ---------------------------------------------------------------- 画面 2: ダッシュボード
static const uint8_t BLIP[5][2] = { {40, 12}, {100, 16}, {150, 8}, {200, 15}, {230, 10} };
static const char *const MET[3] = { "CPU", "MEM", "ICE" };
static void sceneDash(uint32_t tl) {
  bool warn = tl >= 3000 && tl < 4200 && (((tl - 3000) / 150) & 1) == 0;
  topBar("NEURAL//LINK", tl, warn);
  // レーダー
  const int cx = 22, cy = 37, r = 20;
  circle(cx, cy, r, 3);
  circle(cx, cy, 10, 8);
  line(cx - r, cy, cx + r, cy, 2);
  line(cx, cy - r, cx, cy + r, 2);
  uint8_t sw = (uint8_t)((tl * 107u) >> 10);
  line(cx, cy, cx + ((r * cs(sw)) >> 7), cy + ((r * sn(sw)) >> 7), 0);
  for (int k = 1; k <= 3; k++) {
    uint8_t a2 = (uint8_t)(sw - k * 5);
    line(cx, cy, cx + ((r * cs(a2)) >> 7), cy + ((r * sn(a2)) >> 7), 2);
  }
  for (int i = 0; i < 5; i++) {
    uint8_t ang = BLIP[i][0];
    int d = (uint8_t)(sw - ang);
    int rr = BLIP[i][1];
    int bx = cx + ((rr * cs(ang)) >> 7), by = cy + ((rr * sn(ang)) >> 7);
    if (d < 30) fillRect(bx - 1, by - 1, 3, 3, 0);
    else if (d < 60) fillRect(bx, by, 2, 2, 0);
    else if (d < 95) px(bx, by);
  }
  // 脈打つ波形
  hline(46, 125, 24, 4);
  int py = -1;
  for (int x = 46; x <= 125; x++) {
    int u = (x * 3 - (int)(tl / 14)) & 63;
    int y = 24 + ((sn((uint8_t)(x * 9 + tl / 5)) * 2) >> 7);
    if (u == 0 || u == 2) y -= 5; else if (u == 1) y -= 11; else if (u == 3 || u == 4) y += 3;
    if (py >= 0) line(x - 1, py, x, y, 0);
    py = y;
  }
  // メーター
  for (int i = 0; i < 3; i++) {
    int y = 34 + i * 8;
    int v = 20 + ((tri((tl / (60 + i * 25)) + (uint32_t)i * 40) * 72) >> 6);
    drawStr(46, y, MET[i], -1, 1, 0);
    meter(66, y, 41, 6, v);
    char b[3]; num(b, v, 2);
    drawStr(109, y, b, -1, 1, 0);
  }
  // 16 進の流れ
  for (int i = 0; i < 4; i++) {
    uint32_t h = hash32(tl / 160 * 4u + (uint32_t)i);
    drawChar(46 + i * 18, 57, hexc((int)(h >> 4)), 1, 0);
    drawChar(46 + i * 18 + 6, 57, hexc((int)h), 1, 0);
  }
}

// ---------------------------------------------------------------- 画面 3: 暗号解読
static void sceneIce(uint32_t tl) {
  topBar("ICE BREAKER", tl, false);
  typeAt(6, 15, "TARGET: SECTOR-7", (int32_t)tl - 200, 35);
  static const char key[] = "7F3A-9C21-D04E";
  drawStr(6, 27, "KEY ", -1, 1, 0);
  for (int i = 0; i < 14; i++) {
    char ch = key[i];
    if (ch != '-' && tl < 600u + (uint32_t)i * 140u) ch = hexc((int)(hash32(tl / 70 * 31u + (uint32_t)i) >> 7));
    if (tl >= 200) drawChar(6 + (4 + i) * 6, 27, ch, 1, 0);
  }
  int sec = 9 - (int)(tl / 400); if (sec < 0) sec = 0;
  drawStr(6, 39, "TRACE 00:0", -1, 1, 0);
  drawChar(6 + 10 * 6, 39, (char)('0' + sec), 1, 0);
  uint32_t p = tl > 500 ? tl - 500 : 0; if (p > 2800) p = 2800;
  int pc = (int)((p * 100u) / 2800u);
  meter(6, 50, 116, 8, pc);
  if (tl >= 3300) {                                       // ACCESS GRANTED
    bool on = (((tl - 3300) / 150) & 1) == 0;
    fillRect(6, 49, 116, 10, on ? 0 : 1);
    drawStr(22, 51, "ACCESS GRANTED", -1, 1, on ? 2 : 0);
  }
}

// ---------------------------------------------------------------- 画面 4: ターゲットロック
static const int8_t CV[8][3] = { {-1,-1,-1},{1,-1,-1},{1,1,-1},{-1,1,-1},{-1,-1,1},{1,-1,1},{1,1,1},{-1,1,1} };
static const uint8_t CE[12][2] = { {0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7} };
static void cube(int cx, int cy, int S, uint32_t t) {
  uint8_t ay = (uint8_t)(t >> 4), ax = (uint8_t)((t >> 5) + 40);
  int X[8], Y[8], Z[8];
  for (int v = 0; v < 8; v++) {
    int x = CV[v][0] * S, y = CV[v][1] * S, z = CV[v][2] * S;
    int x1 = (x * cs(ay) - z * sn(ay)) >> 7;
    int z1 = (x * sn(ay) + z * cs(ay)) >> 7;
    int y2 = (y * cs(ax) - z1 * sn(ax)) >> 7;
    int z2 = (y * sn(ax) + z1 * cs(ax)) >> 7;
    int f = 256 + z2 * 2;                                 // ほんの少し遠近をつける
    X[v] = cx + ((x1 * f) >> 8); Y[v] = cy + ((y2 * f) >> 8); Z[v] = z2;
  }
  for (int e = 0; e < 12; e++) {
    int a = CE[e][0], b = CE[e][1];
    line(X[a], Y[a], X[b], Y[b], (Z[a] + Z[b]) < 0 ? 2 : 0);   // 奥の辺は点線
  }
}
static void sceneLock(uint32_t tl) {
  bool locked = tl >= 2800;
  bool flash = locked && (((tl - 2800) / 150) & 1) == 0;
  if (flash) { fillRect(0, 0, 98, 9, 0); drawStr(2, 1, "TARGET LOCKED", -1, 1, 2); }
  else drawStr(2, 1, locked ? "TARGET LOCKED" : "TRACKING...", -1, 1, 0);
  hline(0, 127, 9, 0);
  int r = tl < 1500 ? 25 - (int)((6u * tl) / 1500u) : 19;
  bracket(32 - r, 37 - r, 2 * r, 2 * r, 5);
  cube(32, 37, 12, tl);
  drawStr(70, 14, "TGT 0417", -1, 1, 0);
  char b[6];
  int rng = 500 - (int)((282u * (tl > 4200 ? 4200u : tl)) / 4200u);
  num(b, rng, 3);
  drawStr(70, 24, "RNG ", -1, 1, 0); drawStr(70 + 24, 24, b, -1, 1, 0); drawChar(70 + 42, 24, 'M', 1, 0);
  num(b, (int)(hash32(tl / 250) % 9u), 3);
  drawStr(70, 34, "SPD ", -1, 1, 0); drawStr(70 + 24, 34, b, -1, 1, 0);
  drawStr(70, 44, "THREAT", -1, 1, 0);
  meter(70, 53, 53, 6, 30 + ((tri(tl / 40) * 60) >> 6));
}

// ---------------------------------------------------------------- グリッチ
static void glitchBars(uint32_t t) {                     // 一部を反転する帯
  if (hash32(t / 70) % 7 != 0) return;
  uint32_t h = hash32(t / 70 + 99u);
  int p = (int)(h & 7), x0 = (int)((h >> 3) & 127), w = 8 + (int)((h >> 10) & 31);
  uint8_t mask = (h & 0x100) ? 0xF0 : 0x0F;
  for (int x = x0; x < x0 + w && x < 128; x++) fb[p * 128 + x] ^= mask;
}
static void scanLine(uint32_t t) {                       // 流れる走査線 (点線の反転)
  int y = (int)((t / 24) % 90) - 13;
  if (y < 0 || y > 63) return;
  for (int x = 0; x < 128; x += 3) fb[(y >> 3) * 128 + x] ^= (uint8_t)(1u << (y & 7));
}

static void renderFrame(uint32_t t) {
  memset(fb, 0, sizeof(fb));
  curX = -10; curY = 0;
  if (t >= T_END - 250) return;                          // 最後だけ一瞬真っ暗
  if (t < T_DASH)       sceneTitle(t);
  else if (t < T_ICE)   sceneDash(t - T_DASH);
  else if (t < T_LOCK)  sceneIce(t - T_ICE);
  else                  sceneLock(t - T_LOCK);
  scanLine(t);
  glitchBars(t);
  static const uint16_t B[3] = { T_DASH, T_ICE, T_LOCK };   // 画面の切り替わりは大きく乱す
  for (int i = 0; i < 3; i++) {
    int d = (int)t - (int)B[i]; if (d < 0) d = -d;
    if (d < 140) tear(8 - (d * 8) / 140, t);
  }
  if (t < 300 && hash32(t / 40) % 3 == 0) tear(3, t);
  if (t >= T_END - 600 && t < T_END - 250) tear((int)((t - (T_END - 600)) * 8u / 350u), t);   // 終わりも乱れて消える
}

// ---------------------------------------------------------------- OLED
static void oledCmds(const uint8_t *c, uint8_t n) {
  Wiremin_write_reg(OLED_ADDR, 0x00, c, n);        // 0x00: 以降はコマンド
}
static void oledInit() {
  static const uint8_t seq[] = {
    0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40,
    0x8D, 0x14,       // チャージポンプ ON
    0x20, 0x02,       // ページアドレッシング
    0xA1, 0xC8,       // 向き (逆さまなら 0xA0, 0xC0)
    0xDA, 0x12, 0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40,
    0xA4, 0xA6, 0xAF
  };
  oledCmds(seq, sizeof(seq));
}
static void sendFrame() {
  for (uint8_t p = 0; p < 8; p++) {
    uint8_t c[3] = { (uint8_t)(0xB0 | p), 0x00, 0x10 };
    oledCmds(c, 3);
    Wiremin_write_reg(OLED_ADDR, 0x40, fb + p * 128, 128);   // 0x40: 以降は表示データ
  }
}

static uint32_t t0;
void setup() {
  Wiremin_begin_hz(I2C_HZ);
  delay(100);
  oledInit();
  t0 = millis();
}
void loop() {
  uint32_t t = (millis() - t0) * SPEED / 100;
  if (t >= T_END) { t0 = millis(); t = 0; }
  renderFrame(t);
  sendFrame();
}
