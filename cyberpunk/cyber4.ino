// UIAPduino Pro Micro CH32V003 + 0.96inch OLED (SSD1306/SSD1315, I2C)
// サイバーパンク風の疑似 UI その 4 "AUG//SIGHT" (オリジナル)。
//   回転するワイヤーフレーム → レーダー (掃引と光点) → 身体のインプラント状態 (心電図つき)
//   → ハッキング (16 マスのコードを順に選ぶ) → 最初から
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
#define T_RAD    5000      // レーダー
#define T_BODY   10000     // 身体のインプラント
#define T_HACK   14500     // ハッキング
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

// ---------------------------------------------------------------- 四隅だけの照準枠
static void bracket(int x, int y, int w, int h, int l) {
  line(x, y, x + l, y, 0); line(x, y, x, y + l, 0);
  line(x + w, y, x + w - l, y, 0); line(x + w, y, x + w, y + l, 0);
  line(x, y + h, x + l, y + h, 0); line(x, y + h, x, y + h - l, 0);
  line(x + w, y + h, x + w - l, y + h, 0); line(x + w, y + h, x + w, y + h - l, 0);
}

// ---------------------------------------------------------------- 画面 1: 回転するワイヤーフレーム
static void rot(int x, int y, int z, uint8_t a, uint8_t b, int *ox, int *oy, int *oz) {
  int x1 = (x * cs(a) + z * sn(a)) >> 7;
  int z1 = (z * cs(a) - x * sn(a)) >> 7;
  *ox = x1;
  *oy = (y * cs(b) - z1 * sn(b)) >> 7;
  *oz = (y * sn(b) + z1 * cs(b)) >> 7;
}
static void sceneCube(uint32_t tl) {
  topBar("WIREFRAME SCAN", tl, false);
  const int cx = 64, cy = 37;
  circle(cx, cy, 27, 8);
  fillRect(cx - 32, cy, 5, 1, 0); fillRect(cx + 28, cy, 5, 1, 0);
  fillRect(cx, 10, 1, 4, 0); fillRect(cx, 61, 1, 3, 0);
  int sx[8], sy[8], sz[8];
  uint8_t a = (uint8_t)(tl / 14), b = (uint8_t)(tl / 23 + 20);
  for (int i = 0; i < 8; i++) {                            // 外側の立方体
    int x, y, z;
    rot((i & 1) ? 15 : -15, (i & 2) ? 15 : -15, (i & 4) ? 15 : -15, a, b, &x, &y, &z);
    sx[i] = cx + x; sy[i] = cy + y; sz[i] = z;
  }
  for (int i = 0; i < 8; i++)
    for (int j = i + 1; j < 8; j++) {
      int d = i ^ j;
      if (d == 1 || d == 2 || d == 4) line(sx[i], sy[i], sx[j], sy[j], (sz[i] + sz[j]) > 0 ? 0 : 2);   // 奥の辺は点線
    }
  int ox[6], oy[6];
  uint8_t a2 = (uint8_t)(255 - tl / 9), b2 = (uint8_t)(tl / 17);
  for (int k = 0; k < 6; k++) {                            // 内側の八面体 (逆向きに回る)
    int v = (k & 1) ? -9 : 9, x, y, z;
    rot((k >> 1) == 0 ? v : 0, (k >> 1) == 1 ? v : 0, (k >> 1) == 2 ? v : 0, a2, b2, &x, &y, &z);
    ox[k] = cx + x; oy[k] = cy + y;
  }
  for (int i = 0; i < 6; i++)
    for (int j = i + 1; j < 6; j++)
      if ((i >> 1) != (j >> 1)) line(ox[i], oy[i], ox[j], oy[j], 0);
  fillRect(36, 12 + (int)((tl / 8) % 50), 57, 1, 2);       // 走査線が物体を横切る
  char s[4];
  drawStr(2, 13, "VTX", -1, 1, 0);  drawStr(2, 22, "14", -1, 1, 0);
  drawStr(2, 34, "EDG", -1, 1, 0);  drawStr(2, 43, "24", -1, 1, 0);
  drawStr(104, 13, "ROT", -1, 1, 0);
  num(s, (int)a * 360 / 256, 3); drawStr(104, 22, s, -1, 1, 0);
  drawStr(2, 55, "SCAN", -1, 1, 0);                        // 進行バー
  int w = (int)(tl * 70u / 5000u);
  fillRect(30, 55, 72, 7, 0);                              // 枠 (いったん塗る)
  fillRect(31, 56, 70, 5, 1);                              // 中を抜く
  fillRect(31, 56, w, 5, 0);
  num(s, (int)(tl * 100u / 5000u), 3); drawStr(106, 55, s, -1, 1, 0);
}

// ---------------------------------------------------------------- 画面 2: レーダー
static const uint8_t BA[5] = { 20, 75, 130, 171, 230 };
static const uint8_t BR[5] = { 9, 17, 13, 21, 6 };
static void sceneRadar(uint32_t tl) {
  topBar("RADAR SWEEP", tl, false);
  const int cx = 40, cy = 38;
  circle(cx, cy, 8, 4); circle(cx, cy, 16, 4); circle(cx, cy, 24, 2);
  hline(cx - 24, cx + 24, cy, 3);
  for (int y = cy - 24; y <= cy + 24; y += 2) px(cx, y);
  uint8_t sa = (uint8_t)(tl / 7);
  for (int k = 0; k < 3; k++) {                            // 掃引線と尾
    uint8_t aa = (uint8_t)(sa - k * 4);
    int ex = cx + ((24 * cs(aa)) >> 7), ey = cy + ((24 * sn(aa)) >> 7);
    line(cx, cy, ex, ey, k == 0 ? 0 : 1 + k * 2);
  }
  int lx = 0, ly = 0;
  for (int i = 0; i < 5; i++) {                            // 光点 (掃引が通った直後だけ光る)
    uint8_t age = (uint8_t)(sa - BA[i]);
    int bx = cx + ((BR[i] * cs(BA[i])) >> 7), by = cy + ((BR[i] * sn(BA[i])) >> 7);
    if (i == 3) { lx = bx; ly = by; }
    if (age < 120) { int s = age < 30 ? 3 : (age < 70 ? 2 : 1); fillRect(bx - s / 2, by - s / 2, s, s, 0); }
  }
  bool lock = tl > 2500;
  if (lock && ((tl / 200) & 1)) bracket(lx - 5, ly - 5, 10, 10, 3);
  drawStr(78, 12, "CONTACTS", -1, 1, 0);
  for (int i = 0; i < 3; i++) {
    int y = 23 + i * 10;
    int v = 480 + i * 170 - (int)(tl / 14); if (v < 0) v = 0; if (v > 999) v = 999;
    char s[4]; num(s, v, 3);
    drawChar(80, y, (char)('A' + i), 1, 0);
    drawStr(92, y, s, -1, 1, 0); drawChar(110, y, 'M', 1, 0);
    if (i == 0 && lock) fillRect(77, y - 1, 46, 9, 2);     // 一番近いものを反転
  }
  if ((tl / 300) & 1) drawStr(78, 54, "TRK 03", -1, 1, 0);
}

// ---------------------------------------------------------------- 画面 3: 身体のインプラント
static const int8_t ECG[24] = { 0,0,0,0,-1,-2,-1,0,0,0,2,-7,6,-3,0,0,0,1,2,2,1,0,0,0 };
static void sceneBody(uint32_t tl) {
  topBar("BODY SYNC", tl, false);
  circle(36, 19, 5, 8);                                    // 人型
  line(36, 25, 36, 46, 0);
  line(27, 29, 45, 29, 0);
  line(27, 29, 23, 42, 0); line(23, 42, 22, 52, 0);
  line(45, 29, 49, 42, 0); line(49, 42, 50, 52, 0);
  line(31, 46, 41, 46, 0);
  line(31, 46, 30, 62, 0); line(41, 46, 42, 62, 0);
  fillRect(20, 12 + (int)tri(tl / 11) * 3 / 4, 33, 1, 2);  // 全身スキャン
  static const uint8_t NX[4] = { 36, 36, 23, 30 };
  static const uint8_t NY[4] = { 19, 35, 42, 54 };
  static const char *const LB[4] = { "OPTIC 98", "CORE  87", "ARM-R OK", "LEG-L ER" };
  for (int k = 0; k < 4; k++) {
    if (tl < 500u + (uint32_t)k * 600u) continue;
    int ly = 13 + k * 9;
    fillRect(NX[k] - 1, NY[k] - 1, 3, 3, 2);
    line(NX[k] + 2, NY[k], 62, ly + 3, 2);
    if (k == 3 && ((tl / 160) & 1)) continue;              // 異常はチカチカ
    drawStr(64, ly, LB[k], -1, 1, 0);
  }
  for (int x = 64; x < 127; x++) {                         // 心電図
    int p1 = (int)(((uint32_t)x + tl / 16) % 24u), p0 = (int)(((uint32_t)x - 1 + tl / 16) % 24u);
    if (x > 64) line(x - 1, 57 + ECG[p0], x, 57 + ECG[p1], 0);
  }
}

// ---------------------------------------------------------------- 画面 4: ハッキング
static const uint8_t PX_[5] = { 0, 0, 3, 3, 1 };
static const uint8_t PY_[5] = { 0, 2, 2, 1, 1 };
static void sceneHack(uint32_t tl) {
  int step = tl < 600 ? 0 : (int)((tl - 600) / 600); if (step > 5) step = 5;
  bool done = step >= 5;
  topBar("BREACH", tl, false);
  if (done && ((tl / 200) & 1)) { fillRect(0, 0, 98, 9, 0); drawStr(2, 1, "ACCESS GRANTED", -1, 1, 2); }
  for (int r = 0; r < 4; r++)
    for (int c = 0; c < 4; c++) {
      int x = 4 + c * 18, y = 13 + r * 11;
      uint32_t h = hash32((uint32_t)(r * 4 + c) + 77u);
      char s[3] = { hexc((int)(h >> 4)), hexc((int)(h >> 9)), 0 };
      drawStr(x + 2, y + 1, s, -1, 1, 0);
      for (int k = 0; k < step && k < 5; k++)
        if (PX_[k] == c && PY_[k] == r) fillRect(x, y, 15, 9, 2);   // 選んだマスは反転
      if (!done && PX_[step] == c && PY_[step] == r && ((tl / 120) & 1)) bracket(x - 1, y - 1, 16, 10, 2);
    }
  drawStr(82, 12, "BUFFER", -1, 1, 0);
  for (int k = 0; k < step && k < 5; k++) {
    int r = PY_[k], c = PX_[k];
    uint32_t h = hash32((uint32_t)(r * 4 + c) + 77u);
    char s[3] = { hexc((int)(h >> 4)), hexc((int)(h >> 9)), 0 };
    drawStr(82 + (k % 3) * 15, 22 + (k / 3) * 10, s, -1, 1, 0);
  }
  for (int k = step; k < 5; k++) fillRect(82 + (k % 3) * 15, 29 + (k / 3) * 10, 12, 1, 0);   // 空きスロット
  if (done) drawStr(82, 44, "DAEMON", -1, 1, 0);
  else drawStr(82, 44, "TIME", -1, 1, 0);
  int w = done ? 0 : 124 - (int)(tl * 124u / 3600u); if (w < 0) w = 0;   // 残り時間
  fillRect(2, 59, 124, 4, 0); fillRect(3, 60, 122, 2, 1); fillRect(3, 60, w, 2, 0);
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
  if (t >= T_END - 250) return;                          // 最後だけ一瞬真っ暗
  if (t < T_RAD)        sceneCube(t);
  else if (t < T_BODY)  sceneRadar(t - T_RAD);
  else if (t < T_HACK)  sceneBody(t - T_BODY);
  else                  sceneHack(t - T_HACK);
  scanLine(t);
  glitchBars(t);
  static const uint16_t B[3] = { T_RAD, T_BODY, T_HACK };   // 画面の切り替わりは大きく乱す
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
