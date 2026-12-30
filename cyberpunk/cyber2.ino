// UIAPduino Pro Micro CH32V003 + 0.96inch OLED (SSD1306/SSD1315, I2C)
// サイバーパンク風の疑似 UI その 2 "NEON DISTRICT" (オリジナル)。
//   夜景 (視差スクロールの高層ビル + 雨 + 点滅するネオン看板 + 飛ぶ車)
//   → データの雨 (落ちる 16 進文字 + 警告バナー) → ネットワーク侵入 (ノードが次々と乗っ取られる)
//   → 生体モニター (回るリング + イコライザー) → 最初から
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
#define T_RAIN   5500      // データの雨
#define T_NET    9500      // ネットワーク侵入
#define T_BIO    14500     // 生体モニター
#define T_END    19500     // 1 周の長さ (最後は一瞬だけ真っ暗)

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
static void chamfer(int x, int y, int w, int h, int c) {      // 角を斜めに落とした枠
  line(x + c, y, x + w - 1, y, 0);
  line(x + w - 1, y, x + w - 1, y + h - 1 - c, 0);
  line(x + w - 1, y + h - 1 - c, x + w - 1 - c, y + h - 1, 0);
  line(x + w - 1 - c, y + h - 1, x, y + h - 1, 0);
  line(x, y + h - 1, x, y + c, 0);
  line(x, y + c, x + c, y, 0);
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

// ---------------------------------------------------------------- 画面 1: 夜景
static void city(uint32_t t) {
  static const uint8_t PITCH[3] = { 19, 23, 31 };       // 手前ほど大きく、速く流れる
  static const uint8_t SPD[3]   = { 6, 14, 30 };        // 画素/秒
  static const uint8_t HMIN[3]  = { 18, 14, 12 };
  static const uint8_t HRNG[3]  = { 16, 16, 20 };
  static const uint8_t GND[3]   = { 50, 56, 64 };
  for (int L = 0; L < 3; L++) {
    int off = (int)((t * SPD[L]) / 1000);
    for (int k = off / PITCH[L]; k <= (off + 127) / PITCH[L] + 1; k++) {
      uint32_t h = hash32((uint32_t)k * 7u + (uint32_t)L * 131u);
      int x = k * PITCH[L] - off;
      int w = PITCH[L] - 2 - (int)(h & 3);
      int hh = HMIN[L] + (int)((h >> 4) % HRNG[L]);
      int y0 = GND[L] - hh;
      fillRect(x, y0, w, 64 - y0, 1);                    // 後ろのビルを隠す
      hline(x, x + w - 1, y0, 0);
      for (int yy = y0; yy < GND[L] && yy < 64; yy++) {
        if (L == 0 && (yy & 1)) continue;                // 遠いビルの縁は点線
        px(x, yy); px(x + w - 1, yy);
      }
      if (L == 0) continue;
      for (int wy = y0 + 3, j = 0; wy < GND[L] - 2 && wy < 63; wy += 3, j++)
        for (int wx = x + 2, i = 0; wx < x + w - 2; wx += 3, i++) {      // 窓
          uint32_t q = hash32((uint32_t)k * 977u + (uint32_t)i * 31u + (uint32_t)j * 17u + (uint32_t)L);
          bool lit = (q % 5) < (L == 2 ? 2u : 1u);
          if (lit && (q >> 9) % 19 == 0 && ((t / 250 + q) & 1)) lit = false;   // ときどき消える
          if (lit) px(wx, wy);
        }
    }
  }
  int cx = (int)((t / 22) % 190) - 30;                   // 飛ぶ車
  fillRect(cx, 18, 7, 2, 0); px(cx + 1, 17);
  hline(cx - 14, cx - 2, 19, 2);
  if ((t / 200) & 1) px(cx + 8, 18);
  for (int i = 0; i < 16; i++) {                         // 雨
    uint32_t h = hash32((uint32_t)i * 40503u + 7u);
    int sp = 90 + (int)(h % 60u);
    int y = (int)(((t * (uint32_t)sp) / 1000 + ((h >> 8) & 63)) & 63);
    int x = (int)((h >> 14) % 140u) - y / 3;
    x &= 127;
    px(x, y); px((x - 1) & 127, y + 1); px((x - 1) & 127, y + 2);
  }
  if (hash32(t / 160 + 77u) % 17 != 0) {                 // ネオン看板 (文字ごとにチラつく)
    fillRect(2, 1, 84, 12, 1);
    chamfer(2, 1, 84, 12, 2);
    static const char sign[] = "NEON DISTRICT";
    for (int i = 0; i < 13; i++)
      if (hash32(t / 100 + (uint32_t)i * 13u) % 11 != 0) drawChar(6 + i * 6, 4, sign[i], 1, 0);
  }
  drawStr(92, 4, "SEC07", -1, 1, 0);
}

// ---------------------------------------------------------------- 画面 2: データの雨
static void sceneRain(uint32_t tl) {
  for (int c = 0; c < 21; c++) {
    uint32_t h = hash32((uint32_t)c * 2654435u + 5u);
    int sp = 40 + (int)(h & 63);
    int head = (int)(((tl * (uint32_t)sp) / 1000 + ((h >> 8) & 127)) % 100u) - 12;
    for (int k = 0; k < 5; k++) {
      int y = head - k * 8;
      if (y < -7 || y > 63) continue;
      char ch = hexc((int)(hash32(tl / 110 + (uint32_t)c * 31u + (uint32_t)k * 7u) >> 5));
      if (k == 0) { fillRect(c * 6 - 0, y - 1, 6, 9, 0); drawChar(c * 6, y, ch, 1, 2); }   // 先頭は白地に黒文字
      else if (k < 3 || ((tl / 80 + (uint32_t)c + (uint32_t)k) & 1)) drawChar(c * 6, y, ch, 1, 0);
    }
  }
  if (tl >= 1500) {
    fillRect(6, 25, 116, 15, 1);
    chamfer(6, 25, 116, 15, 3);
    bool second = tl >= 2700;
    bool inv = tl < 2100 ? (((tl - 1500) / 150) & 1) == 0 : (second && tl < 3300 && (((tl - 2700) / 150) & 1) == 0);
    if (inv) fillRect(8, 27, 112, 11, 0);
    if (second) drawStr(31, 29, "ROOT ACCESS", -1, 1, inv ? 2 : 0);
    else        drawStr(19, 29, "BREACH DETECTED", -1, 1, inv ? 2 : 0);
  }
}

// ---------------------------------------------------------------- 画面 3: ネットワーク侵入
static const int8_t NX[7] = { 10, 34, 34, 64, 92, 92, 116 };
static const int8_t NY[7] = { 30, 18, 44, 30, 16, 46, 30 };
static const uint8_t NE[9][2] = { {0,1},{0,2},{1,3},{2,3},{3,4},{3,5},{4,6},{5,6},{1,2} };
static void sceneNet(uint32_t tl) {
  int owned = 0;
  for (int i = 0; i < 7; i++) if (tl >= 800u + (uint32_t)i * 480u) owned++;
  char s[10] = "OWNED 0/7"; s[6] = (char)('0' + owned);
  topBar(s, tl, false);
  for (int e = 0; e < 9; e++) {
    int a = NE[e][0], b = NE[e][1];
    bool oa = tl >= 800u + (uint32_t)a * 480u, ob = tl >= 800u + (uint32_t)b * 480u;
    line(NX[a], NY[a], NX[b], NY[b], (oa && ob) ? 0 : 2);
    if (oa || ob) {                                        // 流れるパケット
      int f = oa ? a : b, g = oa ? b : a;
      int u = (int)((tl / (9u + (uint32_t)e) + (uint32_t)e * 23u) % 64u);
      fillRect(NX[f] + ((NX[g] - NX[f]) * u) / 64, NY[f] + ((NY[g] - NY[f]) * u) / 64, 2, 2, 0);
    }
  }
  for (int i = 0; i < 7; i++) {
    bool o = tl >= 800u + (uint32_t)i * 480u;
    fillRect(NX[i] - 3, NY[i] - 3, 7, 7, 0);
    if (!o) fillRect(NX[i] - 2, NY[i] - 2, 5, 5, 1);
    if (i == owned - 1 && ((tl / 150) & 1)) circle(NX[i], NY[i], 8, 12);   // 乗っ取った直後は輪が点滅
  }
  if (owned == 7 && tl >= 800u + 6u * 480u + 300u) {
    bool on = (((tl - (800u + 6u * 480u + 300u)) / 150) & 1) == 0;
    fillRect(18, 54, 92, 10, on ? 0 : 1);
    drawStr(25, 56, "NETWORK OWNED", -1, 1, on ? 2 : 0);
  }
}

// ---------------------------------------------------------------- 画面 4: 生体モニター
static void sceneBio(uint32_t tl) {
  topBar(tl >= 3500 ? "SYNC OK" : "BIOMETRIC SYNC", tl, false);
  const int cx = 30, cy = 38;
  uint8_t rot = (uint8_t)(tl >> 4);
  for (int a = 0; a < 256; a += 2) {
    uint8_t aa = (uint8_t)a;
    if ((((a + rot) >> 4) & 3) != 3) px(cx + ((22 * cs(aa)) >> 7), cy + ((22 * sn(aa)) >> 7));
    if ((((a - rot * 2) >> 3) & 1) == 0) px(cx + ((16 * cs(aa)) >> 7), cy + ((16 * sn(aa)) >> 7));
  }
  for (int a = 0; a < 256; a += 16) {
    uint8_t aa = (uint8_t)a;
    line(cx + ((24 * cs(aa)) >> 7), cy + ((24 * sn(aa)) >> 7), cx + ((26 * cs(aa)) >> 7), cy + ((26 * sn(aa)) >> 7), 0);
  }
  char b[4]; num(b, 68 + (tri(tl / 60) >> 3), 3);
  drawStr(12, 31, b, -1, 2, 0);
  drawStr(21, 47, "BPM", -1, 1, 0);
  for (int i = 0; i < 12; i++) {                           // イコライザー
    int x = 62 + i * 5;
    int v = 4 + ((tri(tl / (28u + (uint32_t)i * 7u) + (uint32_t)i * 23u) * 38) >> 6);
    int top = 58 - v;
    for (int yy = top; yy < 58; yy++) if (((58 - yy) % 3) != 0) fillRect(x, yy, 4, 1, 0);
    if (top - 3 >= 11) fillRect(x, top - 3, 4, 1, 0);
  }
  hline(60, 123, 59, 0);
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
  if (t < T_RAIN)      city(t);
  else if (t < T_NET)  sceneRain(t - T_RAIN);
  else if (t < T_BIO)  sceneNet(t - T_NET);
  else                 sceneBio(t - T_BIO);
  scanLine(t);
  glitchBars(t);
  static const uint16_t B[3] = { T_RAIN, T_NET, T_BIO };    // 画面の切り替わりは大きく乱す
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
