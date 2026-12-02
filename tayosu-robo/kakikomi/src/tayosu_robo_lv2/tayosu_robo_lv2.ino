/*
  たよすロボ Lv2「話せる学校マスコット」：首と両うでが動き、丸い画面の目で表情を出す
  ------------------------------------------------------------------
  ・首（左右）と左うで・右うで：サーボ DS3218（20kg、270度版）×3。MG996R でも SERVO_RANGE=180 で動く（うでは横に上がる）
  ・目：丸い画面 GC9A01（1.28型 240×240）×2。まばたき・視線・10の表情
  ・頭なでセンサー：銅はくテープ（ESP32 のタッチ T9）。なでると「えへへ」
  ・お腹の C11（たよすマスコットの画面）から USB であやつる。Lv1 と同じ言葉もそのまま使える
  ・つながっていなくても、ボタンとなでるだけで動く

  ボード  : ESP32-DevKitC（ESP32 Dev Module）
  ライブラリ: ESP32Servo、GFX Library for Arduino（Arduino_GFX）

  配線
    首サーボ 信号        → GPIO 13
    左うでサーボ 信号    → GPIO 18
    右うでサーボ 信号    → GPIO 19
      ※3つのサーボの＋（赤）と−（茶）は、5V 4A のアダプタ（DC ジャック）へ。ESP32 の 5V にはつながない
      ※アダプタの − と ESP32 の GND は必ずつなぐ。＋と−の間に 1000µF のコンデンサ
    目の画面（2つで共有） SCK → 14、SDA(MOSI) → 23、DC → 21、RST → 22、VCC → 3.3V、GND → GND
    左目 CS → 25、右目 CS → 33
    頭なで（銅はくテープから線）→ GPIO 32
    ボタン → GPIO 27 と GND の間
    ブザー → GPIO 26 と GND の間（電気を流すだけで鳴る型）

  パソコン（お腹の C11）から送る言葉（1行ずつ・115200bps）
    ver / ping / list / stop / demo / speed 1〜5 / host 1|0     Lv1 と同じ
    look 40 [速さ]        首を右へ 40 度（−60〜60。0 が正面）
    act ohayo             しぐさ（うで・首・目のセット）：ohayo baibai seikai zannen kangae nadenade bikkuri oyasumi yobu
    pose yatta            Lv1 の動き：mae iya yatta kyoro kuru soppo puru（うでも少し動く）
    eye niko              目の表情：futsuu niko bikkuri nemui oyasumi heart kira kangae kyoro wink
    gaze 30 -20           目の向き（左右 −100〜100、上下 −100〜100）。gaze off で自動にもどる
    arm 120 0             うでの角度（左 右。0=下、150=上）。arm L 90 のように片方だけも可
    beep pipi             音：pi / pipi / pii / bubu
    led …                 Lv1 との互換のため受けつけるだけ（Lv2 にランプはない。目で出す）
    touch                 頭なでセンサーの今の値（しきい値合わせ用）
    s 0 95                サーボの角度を直接（0=首 1=左うで 2=右うで、0〜SERVO_RANGE）。正面・下の角度さがし用
  ロボから来る行（"R," で始まる）
    R,READY,<版> / R,VER,<版> / R,PONG / R,BTN,<1|2> / R,TOUCH / R,DONE,<名前> / R,AT,<首の角度> / R,ERR,<内容>

  ※実機未検証。★印の数字は、組み立ててから合わせる。
*/

#include <ESP32Servo.h>
#include <Arduino_GFX_Library.h>
#include "robo_types.h"

#define FW_VERSION "2.1"

// ===== ここだけ自分のロボに合わせて調整 =====
const int  SERVO_RANGE  = 270;   // サーボがまわる角度：DS3218 の 270度版＝270、180度版や MG996R＝180
                                 // （角度はすべて「サーボの本当の角度」0〜SERVO_RANGE で書く）
const int  NECK_CENTER  = 135;   // ★首が正面を向くサーボの角度（s 0 140 のように送ってさがす。180度のサーボなら 90 くらい）
const bool NECK_REVERSE = false; // 右と言ったのに左を向くなら true
const int  NECK_MAX     = 60;    // 首をふる大きさの上限（度）
const int  ARM_L_DOWN   = 15;    // ★左うでが下にあるときのサーボの角度
const int  ARM_R_DOWN   = 255;   // ★右うでが下にあるときのサーボの角度（180度のサーボなら 165 くらい）
const int  ARM_L_DIR    = +1;    // 左うでを上げるとサーボの角度がふえるなら +1、へるなら −1
const int  ARM_R_DIR    = -1;
const int  ARM_MAX      = 150;   // うでを上げる上限（度）。頭に当たるなら小さくする
const float TOUCH_RATIO = 0.75;  // ★頭なで：ふだんの値のこの割合より下がったら「なでた」
const bool BUZZER_ON    = true;
// ============================================

const int PIN_NECK = 13, PIN_ARM_L = 18, PIN_ARM_R = 19;
const int PIN_SCK = 14, PIN_MOSI = 23, PIN_DC = 21, PIN_RST = 22, PIN_CS_L = 25, PIN_CS_R = 33;
const int PIN_TOUCH = 32, PIN_BTN = 27, PIN_BUZ = 26;

#define CNT(a) (sizeof(a) / sizeof((a)[0]))

Servo sv[3];
// 角度（0〜SERVO_RANGE）→ パルス 500〜2500μs。270度のサーボでも 180度のサーボでも同じ角度で動く
void svWrite(int i, int deg) { deg = constrain(deg, 0, SERVO_RANGE); sv[i].writeMicroseconds(500 + (long)deg * 2000 / SERVO_RANGE); }
Arduino_DataBus *bus = new Arduino_ESP32SPI(PIN_DC, GFX_NOT_DEFINED, PIN_SCK, PIN_MOSI, GFX_NOT_DEFINED);
Arduino_GFX *gfx = new Arduino_GC9A01(bus, PIN_RST, 0, true);
const int S = 240, C = 120;
const int BH = 60;            // 目は 横長の帯 4本に分けて 描いて送る（大きいメモリが1つ取れなくても動くように）
uint16_t *fb = nullptr;      // 240×60 の帯（2つの目・4本の帯で使い回す）
int bandY = 0;                  // いま描いている帯の いちばん上の y
bool eyesOk = false;

bool hostFlag = false;
int speedLevel = 3;

// ---------------- うでと首（なめらかに動かす） ----------------
// 値の単位：首＝度（右が＋）、うで＝度（0=下、150=上）
float cur[3] = {0, 0, 0}, from_[3], to_[3];
uint32_t mvStart = 0, mvDur = 0;
bool moving = false;

int toServo(int i, float v) {
  if (i == 0) { v = constrain(v, -NECK_MAX, NECK_MAX); return constrain((int)lround(NECK_CENTER + (NECK_REVERSE ? -v : v)), 0, SERVO_RANGE); }
  v = constrain(v, 0, ARM_MAX);
  if (i == 1) return constrain((int)lround(ARM_L_DOWN + ARM_L_DIR * v), 0, SERVO_RANGE);
  return constrain((int)lround(ARM_R_DOWN + ARM_R_DIR * v), 0, SERVO_RANGE);
}
float ease(float x) { return x < .5f ? 2 * x * x : 1 - powf(-2 * x + 2, 2) / 2; }
void moveTo(float n, float l, float r, uint32_t ms) {
  for (int i = 0; i < 3; i++) from_[i] = cur[i];
  to_[0] = isnan(n) ? cur[0] : n; to_[1] = isnan(l) ? cur[1] : l; to_[2] = isnan(r) ? cur[2] : r;
  float k = 1.6f - speedLevel * 0.2f;   // 速さ 3 で 1.0 倍
  mvDur = max<uint32_t>(1, (uint32_t)(ms * k)); mvStart = millis(); moving = true;
}
void motionTick() {
  if (!moving) return;
  float p = min(1.0f, (millis() - mvStart) / (float)mvDur), e = ease(p);
  for (int i = 0; i < 3; i++) { cur[i] = from_[i] + (to_[i] - from_[i]) * e; svWrite(i, toServo(i, cur[i])); }
  if (p >= 1) moving = false;
}

// ---------------- 目 ----------------
// （enum Eye は robo_types.h）
const char *EYE_NAMES[EYE_N] = {"futsuu", "niko", "bikkuri", "nemui", "oyasumi", "heart", "kira", "kangae", "kyoro", "wink"};
Eye eyeMode = FUTSUU;
float gx = 0, gy = 0, tgx = 0, tgy = 0;   // 視線（−1〜1）
bool gazeManual = false; uint32_t gazeT = 0;
float blink = 0; uint32_t blinkAt = 2000;

inline uint16_t RGB(uint8_t r, uint8_t g, uint8_t b) { return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3); }
const uint16_t COL_BG = RGB(0, 0, 0), COL_LID = RGB(0x6a, 0x3d, 0x1c), COL_IRIS = RGB(0x3b, 0x24, 0x14),
               COL_PUP = RGB(0x12, 0x0a, 0x05), COL_W = RGB(255, 255, 255), COL_LINE = RGB(0xf3, 0xdf, 0xb4), COL_PINK = RGB(0xf2, 0xa3, 0xb8);

void fill(uint16_t c) { for (int i = 0; i < S * BH; i++) fb[i] = c; }
void ellipse(float cx, float cy, float rx, float ry, uint16_t c) {
  int y0 = max(bandY, (int)(cy - ry)), y1 = min(bandY + BH - 1, (int)(cy + ry) + 1);
  for (int y = y0; y <= y1; y++) {
    float dy = (y + .5f - cy) / ry; if (dy * dy > 1) continue;
    float w = rx * sqrtf(1 - dy * dy);
    int x0 = max(0, (int)lroundf(cx - w)), x1 = min(S - 1, (int)lroundf(cx + w) - 1);
    uint16_t *row = fb + (y - bandY) * S;
    for (int x = x0; x <= x1; x++) row[x] = c;
  }
}
void disc(float cx, float cy, float r, uint16_t c) { ellipse(cx, cy, r, r, c); }
// 円の一部（太い線）。角度は画面の向き（下が＋）でラジアン
void arcLine(float cx, float cy, float r, float a0, float a1, float w, uint16_t c) {
  int n = 40;
  for (int i = 0; i <= n; i++) { float a = a0 + (a1 - a0) * i / n; disc(cx + cosf(a) * r, cy + sinf(a) * r, w / 2, c); }
}
void quadLine(float x0, float y0, float qx, float qy, float x1, float y1, float w, uint16_t c) {
  for (int i = 0; i <= 40; i++) { float t = i / 40.0f, u = 1 - t;
    disc(u * u * x0 + 2 * u * t * qx + t * t * x1, u * u * y0 + 2 * u * t * qy + t * t * y1, w / 2, c); }
}
void heart(float cx, float cy, float s, uint16_t c) {
  for (int y = bandY; y < bandY + BH; y++) for (int x = 0; x < S; x++) {
    float X = (x - cx) / s, Y = -(y - cy) / s + 0.15f;
    float a = X * X + Y * Y - 1;
    if (a * a * a - X * X * Y * Y * Y <= 0) fb[(y - bandY) * S + x] = c;
  }
}
void star(float cx, float cy, float r, uint16_t c) {
  int x0 = max(0, (int)(cx - r)), x1 = min(S - 1, (int)(cx + r)), y0 = max(bandY, (int)(cy - r)), y1 = min(bandY + BH - 1, (int)(cy + r));
  for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
    float dx = fabsf(x - cx), dy = fabsf(y - cy), d1 = (dx + dy) * 0.7071f, d2 = fabsf(dx - dy) * 0.7071f;
    if (dx / r + dy / (r * .3f) <= 1 || dy / r + dx / (r * .3f) <= 1 || d1 / (r * .7f) + d2 / (r * .21f) <= 1 || d2 / (r * .7f) + d1 / (r * .21f) <= 1) fb[(y - bandY) * S + x] = c;
  }
}
void pupil(float x, float y, float rx, float ry) {
  ellipse(x, y, rx, ry, COL_IRIS); ellipse(x, y, rx * .78f, ry * .78f, COL_PUP);
  ellipse(x - rx * .32f, y - ry * .38f, rx * .26f, ry * .22f, COL_W); disc(x + rx * .3f, y + ry * .3f, rx * .1f, COL_W);
}
void lids(float top, float bot, float tilt) {
  for (int y = bandY; y < bandY + BH; y++) {
    uint16_t *row = fb + (y - bandY) * S;
    for (int x = 0; x < S; x++) {
      float edge = top * S - tilt + 2 * tilt * x / S;
      if ((top > 0 && y < edge) || (bot > 0 && y > S - bot * S)) row[x] = COL_LID;
    }
  }
}
void drawEye(int i, uint32_t t) {
  fill(COL_BG);
  float side = i == 0 ? -1 : 1, px = C + gx * 38, py = C + gy * 30;
  if (eyeMode == KYORO) { px = C + sinf(t / 600.0f) * 40; py = C; }
  if (eyeMode == NIKO || (eyeMode == WINK && i == 1)) { arcLine(C, C + 30, 52, PI * 1.15f, PI * 1.85f, 16, COL_LINE); return; }
  if (eyeMode == OYASUMI) {
    quadLine(C - 55, C, C, C + 30, C + 55, C, 16, COL_LINE);
    if (i == 1) { float z = fmodf(t / 700.0f, 1); float zx = 150, zy = 90 - z * 40;   // z の字
      for (int k = 0; k < 3; k++) { float a = k == 1 ? 1 : 0; (void)a; }
      quadLine(zx, zy, zx + 10, zy, zx + 20, zy, 5, COL_LINE); quadLine(zx + 20, zy, zx + 10, zy + 10, zx, zy + 20, 5, COL_LINE); quadLine(zx, zy + 20, zx + 10, zy + 20, zx + 20, zy + 20, 5, COL_LINE); }
    return;
  }
  if (eyeMode == HEART) { float b = 1 + sinf(t / 180.0f) * .06f; heart(C, C + 10, 62 * b, COL_PINK); return; }
  float rx = 62, ry = 74;
  if (eyeMode == KANGAE) { px = C + 28; py = C - 34 + sinf(t / 500.0f) * 4; }
  if (eyeMode == BIKKURI) { rx = 78; ry = 90; }
  pupil(px, py, rx, ry);
  if (eyeMode == KIRA) { float a = (sinf(t / 200.0f) + 1) / 2; star(px - 22, py - 28, 22 + a * 8, COL_W); star(px + 30, py + 22, 10 + a * 5, COL_W); }
  float top = 0, bot = 0, tilt = 0;
  if (eyeMode == NEMUI) { top = .48f; bot = .12f; }
  if (eyeMode == KANGAE) { top = .18f; tilt = side * 10; }
  float bl = blink > 0 ? sinf(blink * PI) : 0;
  top = max(top, bl * .55f); bot = max(bot, bl * .5f);
  lids(top, bot, tilt);
}
void pushEye(int cs) {
  digitalWrite(cs, LOW);
  gfx->draw16bitRGBBitmap(0, bandY, fb, S, BH);
  digitalWrite(cs, HIGH);
}
uint32_t lastEye = 0;
void eyeTick() {
  if (!eyesOk) return;
  uint32_t now = millis();
  if (now - lastEye < 45) return;        // 約20コマ/秒
  lastEye = now;
  bool canBlink = eyeMode == FUTSUU || eyeMode == BIKKURI || eyeMode == KIRA || eyeMode == KYORO;
  if (canBlink) {
    if (blink == 0 && now > blinkAt) blink = 0.001f;
    if (blink > 0) { blink += 0.2f; if (blink >= 1) { blink = 0; blinkAt = now + 2200 + random(3000); } }
  } else blink = 0;
  if (gazeManual && now - gazeT > 8000) gazeManual = false;
  if (!gazeManual) {
    if (moving) { tgx = cur[0] / NECK_MAX; tgy = 0; }
    else if (eyeMode == FUTSUU) { tgx = sinf(now / 1700.0f) * .5f; tgy = sinf(now / 2300.0f) * .25f; }
  }
  gx += (tgx - gx) * .25f; gy += (tgy - gy) * .25f;
  for (int e = 0; e < 2; e++)
    for (bandY = 0; bandY < S; bandY += BH) { drawEye(e, now); pushEye(e == 0 ? PIN_CS_L : PIN_CS_R); }
  bandY = 0;
}
bool setEye(const char *n) {
  for (int i = 0; i < EYE_N; i++) if (strcmp(n, EYE_NAMES[i]) == 0) { eyeMode = (Eye)i; return true; }
  return false;
}

// ---------------- ブザー ----------------
// （struct Beep は robo_types.h）
const uint16_t B_PI[] = {80}, B_PIPI[] = {70, 70, 70}, B_PII[] = {400}, B_BUBU[] = {250, 120, 250};
const Beep BEEPS[] = {{"pi", B_PI, 1}, {"pipi", B_PIPI, 3}, {"pii", B_PII, 1}, {"bubu", B_BUBU, 3}};
const Beep *bp = nullptr; uint8_t bpI = 0; uint32_t bpT = 0;
void buzz(bool on) { digitalWrite(PIN_BUZ, (on && BUZZER_ON) ? HIGH : LOW); }
bool startBeep(const char *n) {
  for (auto &b : BEEPS) if (strcmp(n, b.name) == 0) { bp = &b; bpI = 0; bpT = millis(); buzz(true); return true; }
  return false;
}
void beepTick() {
  if (!bp) return;
  if (millis() - bpT < bp->pat[bpI]) return;
  bpT = millis();
  if (++bpI >= bp->n) { bp = nullptr; buzz(false); return; }
  buzz(bpI % 2 == 0);
}

// ---------------- しぐさ（うで・首・目のセット） ----------------
// 1つの段：[ms, 左うで, 右うで, 首（−1〜1、NAN=そのまま）, 目, 音]
// （struct Step は robo_types.h）
#define _ NAN
const Step A_OHAYO[]   = {{400, 0, 150, .3, "niko", "pi"}, {250, _, 120, _, 0, 0}, {250, _, 150, _, 0, 0}, {250, _, 120, _, 0, 0}, {250, _, 150, _, 0, 0}, {500, 0, 0, 0, "futsuu", 0}};
const Step A_BAIBAI[]  = {{400, 150, 0, -.3, "wink", 0}, {220, 125, _, _, 0, 0}, {220, 150, _, _, 0, 0}, {220, 125, _, _, 0, 0}, {220, 150, _, _, 0, 0}, {500, 0, 0, 0, "futsuu", 0}};
const Step A_SEIKAI[]  = {{300, 150, 150, 0, "kira", "pipi"}, {250, 90, 90, _, 0, 0}, {300, 150, 150, _, 0, 0}, {250, 90, 90, _, 0, 0}, {300, 150, 150, _, 0, 0}, {600, 0, 0, 0, "futsuu", 0}};
const Step A_ZANNEN[]  = {{600, 15, 15, -.15, "nemui", "bubu"}, {500, 8, 8, .15, 0, 0}, {500, 15, 15, -.15, 0, 0}, {700, 0, 0, 0, "futsuu", 0}};
const Step A_KANGAE[]  = {{500, 0, 95, .4, "kangae", 0}, {900, 0, 100, -.4, 0, 0}, {900, 0, 95, .4, 0, 0}, {500, 0, 0, 0, "futsuu", 0}};
const Step A_NADE[]    = {{300, 25, 25, 0, "niko", 0}, {200, 10, 10, .2, 0, 0}, {200, 25, 25, -.2, 0, 0}, {200, 10, 10, .2, 0, 0}, {200, 25, 25, -.2, 0, 0}, {300, 0, 0, 0, "heart", 0}, {900, _, _, _, 0, 0}, {300, _, _, _, "futsuu", 0}};
const Step A_BIKKURI[] = {{120, 120, 120, 0, "bikkuri", "pii"}, {600, 120, 120, _, 0, 0}, {600, 0, 0, 0, "futsuu", 0}};
const Step A_OYASUMI[] = {{600, 20, 20, 0, "nemui", 0}, {900, 0, 0, .1, "oyasumi", 0}};
const Step A_YOBU[]    = {{300, 0, 140, .5, "futsuu", "pipi"}, {200, _, 110, -.5, 0, 0}, {200, _, 140, .5, 0, 0}, {200, _, 110, -.5, 0, 0}, {400, 0, 0, 0, 0, 0}};
// Lv1 の pose（首が主役。うでも少し）
const Step P_MAE[]   = {{400, 0, 0, 0, 0, 0}};
const Step P_IYA[]   = {{200, _, _, -.6, 0, 0}, {200, _, _, .6, 0, 0}, {200, _, _, -.6, 0, 0}, {200, _, _, .6, 0, 0}, {300, _, _, 0, 0, 0}};
const Step P_YATTA[] = {{300, 140, 140, 0, "kira", 0}, {500, 0, 0, 0, "futsuu", 0}};
const Step P_KYORO[] = {{500, _, _, -.8, "kyoro", 0}, {700, _, _, .8, 0, 0}, {500, _, _, 0, "futsuu", 0}};
const Step P_KURU[]  = {{500, 40, 40, 1, 0, 0}, {500, _, _, -1, 0, 0}, {400, 0, 0, 0, 0, 0}};
const Step P_SOPPO[] = {{500, _, _, 1, "nemui", 0}, {1200, _, _, _, 0, 0}, {500, _, _, 0, "futsuu", 0}};
const Step P_PURU[]  = {{80, _, _, .1, 0, 0}, {80, _, _, -.1, 0, 0}, {80, _, _, .1, 0, 0}, {80, _, _, -.1, 0, 0}, {80, _, _, .1, 0, 0}, {200, _, _, 0, 0, 0}};
#undef _
// （struct Seq は robo_types.h）
#define SQ(nm, a) {nm, a, CNT(a)}
const Seq ACTS[]  = {SQ("ohayo", A_OHAYO), SQ("baibai", A_BAIBAI), SQ("seikai", A_SEIKAI), SQ("zannen", A_ZANNEN), SQ("kangae", A_KANGAE),
                     SQ("nadenade", A_NADE), SQ("bikkuri", A_BIKKURI), SQ("oyasumi", A_OYASUMI), SQ("yobu", A_YOBU)};
const Seq POSES[] = {SQ("mae", P_MAE), SQ("iya", P_IYA), SQ("yatta", P_YATTA), SQ("kyoro", P_KYORO), SQ("kuru", P_KURU), SQ("soppo", P_SOPPO), SQ("puru", P_PURU)};
const Seq *seq = nullptr; uint8_t si = 0;
void startStep() {
  const Step &s = seq->s[si];
  moveTo(isnan(s.n) ? NAN : s.n * NECK_MAX, s.l, s.r, s.ms);
  if (s.eye) setEye(s.eye);
  if (s.beep) startBeep(s.beep);
}
bool startSeq(const Seq *list, size_t n, const char *name) {
  for (size_t i = 0; i < n; i++) if (strcmp(name, list[i].name) == 0) { seq = &list[i]; si = 0; startStep(); return true; }
  return false;
}
void seqTick() {
  if (!seq || moving) return;
  if (++si < seq->n) { startStep(); return; }
  Serial.printf("R,DONE,%s\n", seq->name);
  Serial.printf("R,AT,%d\n", (int)lroundf(cur[0]));
  seq = nullptr;
}
void stopAll() { seq = nullptr; moving = false; bp = nullptr; buzz(false); }

// ---------------- ボタンと頭なで ----------------
uint32_t btnDown = 0; bool btnPrev = false;
void onButton(int kind) {
  Serial.printf("R,BTN,%d\n", kind);
  if (hostFlag) return;
  static uint8_t k = 0;
  const char *list[] = {"ohayo", "seikai", "baibai", "kangae", "bikkuri", "zannen"};
  startSeq(ACTS, CNT(ACTS), kind == 2 ? "oyasumi" : list[k++ % CNT(list)]);
}
void buttonTick() {
  bool d = digitalRead(PIN_BTN) == LOW; uint32_t now = millis();
  if (d && !btnPrev) btnDown = now;
  if (!d && btnPrev && now - btnDown > 40) onButton(now - btnDown > 1000 ? 2 : 1);
  btnPrev = d;
}
float touchBase = 0; uint32_t touchLast = 0, touchCool = 0; int touchHit = 0;
void touchTick() {
  uint32_t now = millis();
  if (now - touchLast < 50) return;
  touchLast = now;
  float v = touchRead(PIN_TOUCH);
  if (touchBase == 0) touchBase = v;
  bool hit = v < touchBase * TOUCH_RATIO;
  if (!hit) touchBase = touchBase * 0.995f + v * 0.005f;   // ゆっくり今の値に合わせる
  touchHit = hit ? touchHit + 1 : 0;
  if (touchHit == 3 && now > touchCool) {                // 0.15 秒さわりつづけたら
    touchCool = now + 3000;
    Serial.println("R,TOUCH");
    if (!seq) startSeq(ACTS, CNT(ACTS), "nadenade");
  }
}

// ---------------- 言葉を受けとる ----------------
void handleLine(char *line) {
  char *cmd = strtok(line, " \t\r"); if (!cmd) return;
  char *a1 = strtok(nullptr, " \t\r"), *a2 = strtok(nullptr, " \t\r"), *a3 = strtok(nullptr, " \t\r");
  if (isdigit((unsigned char)cmd[0]) && !a1) {           // Lv1 と同じ：数字だけ＝首のサーボの角度
    int a = constrain(atoi(cmd), 0, SERVO_RANGE); stopAll(); svWrite(0, a); Serial.printf("# 首のサーボ = %d\n", a); return;
  }
  if (!strcmp(cmd, "ping")) { Serial.println("R,PONG"); return; }
  if (!strcmp(cmd, "ver")) { Serial.printf("R,VER,%s\n", FW_VERSION); return; }
  if (!strcmp(cmd, "host")) { hostFlag = a1 && atoi(a1) != 0; return; }
  if (!strcmp(cmd, "speed")) { if (a1) speedLevel = constrain(atoi(a1), 1, 5); return; }
  if (!strcmp(cmd, "stop")) { stopAll(); Serial.printf("R,AT,%d\n", (int)lroundf(cur[0])); return; }
  if (!strcmp(cmd, "list")) {
    Serial.print("# act:"); for (auto &q : ACTS) { Serial.print(" "); Serial.print(q.name); } Serial.println();
    Serial.print("# pose:"); for (auto &q : POSES) { Serial.print(" "); Serial.print(q.name); } Serial.println();
    Serial.print("# eye:"); for (auto n : EYE_NAMES) { Serial.print(" "); Serial.print(n); } Serial.println();
    return;
  }
  if (!strcmp(cmd, "demo")) { startSeq(ACTS, CNT(ACTS), "seikai"); return; }
  if (!strcmp(cmd, "look")) {
    if (!a1) { Serial.println("R,ERR,CMD,look"); return; }
    float d = constrain(atof(a1), -NECK_MAX, NECK_MAX), sp = a2 ? max(10.0, atof(a2)) : 120;
    seq = nullptr; moveTo(d, NAN, NAN, (uint32_t)(fabsf(d - cur[0]) / sp * 1000) + 50); return;
  }
  if (!strcmp(cmd, "arm")) {
    if (!a1) { Serial.println("R,ERR,CMD,arm"); return; }
    seq = nullptr;
    if (!strcmp(a1, "L") && a2) moveTo(NAN, atof(a2), NAN, 500);
    else if (!strcmp(a1, "R") && a2) moveTo(NAN, NAN, atof(a2), 500);
    else moveTo(NAN, atof(a1), a2 ? atof(a2) : atof(a1), 500);
    return;
  }
  if (!strcmp(cmd, "act"))  { if (!a1 || !startSeq(ACTS, CNT(ACTS), a1)) Serial.printf("R,ERR,ACT,%s\n", a1 ? a1 : ""); return; }
  if (!strcmp(cmd, "pose")) { if (!a1 || !startSeq(POSES, CNT(POSES), a1)) Serial.printf("R,ERR,POSE,%s\n", a1 ? a1 : ""); return; }
  if (!strcmp(cmd, "eye"))  { if (!a1 || !setEye(a1)) Serial.printf("R,ERR,EYE,%s\n", a1 ? a1 : ""); return; }
  if (!strcmp(cmd, "gaze")) {
    if (a1 && !strcmp(a1, "off")) { gazeManual = false; return; }
    if (!a1) return;
    tgx = constrain(atof(a1), -100, 100) / 100; tgy = a2 ? -constrain(atof(a2), -100, 100) / 100 : 0;
    gazeManual = true; gazeT = millis(); return;
  }
  if (!strcmp(cmd, "beep")) { if (!a1 || !startBeep(a1)) Serial.printf("R,ERR,BEEP,%s\n", a1 ? a1 : ""); return; }
  if (!strcmp(cmd, "led")) return;   // Lv1 互換（ランプはない）
  if (!strcmp(cmd, "touch")) { Serial.printf("# touch=%d ふだん=%d しきい=%d\n", (int)touchRead(PIN_TOUCH), (int)touchBase, (int)(touchBase * TOUCH_RATIO)); return; }
  if (!strcmp(cmd, "s")) {
    if (!a1 || !a2) { Serial.println("R,ERR,CMD,s"); return; }
    int i = constrain(atoi(a1), 0, 2), a = constrain(atoi(a2), 0, SERVO_RANGE); stopAll(); svWrite(i, a);
    Serial.printf("# サーボ%d = %d\n", i, a); return;
  }
  (void)a3;
  Serial.printf("R,ERR,CMD,%s\n", cmd);
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BTN, INPUT_PULLUP);
  pinMode(PIN_BUZ, OUTPUT); buzz(false);
  pinMode(PIN_CS_L, OUTPUT); pinMode(PIN_CS_R, OUTPUT);
  // 2つの画面を同時に起こす（CS を両方 LOW にして同じ命令を送る）
  digitalWrite(PIN_CS_L, LOW); digitalWrite(PIN_CS_R, LOW);
  eyesOk = gfx->begin(40000000);
  digitalWrite(PIN_CS_L, HIGH); digitalWrite(PIN_CS_R, HIGH);
  fb = (uint16_t *)heap_caps_malloc(S * BH * 2, MALLOC_CAP_8BIT);
  if (!fb) eyesOk = false;
  if (!eyesOk) Serial.println("R,ERR,EYE,init");
  int pins[3] = {PIN_NECK, PIN_ARM_L, PIN_ARM_R};
  for (int i = 0; i < 3; i++) { sv[i].setPeriodHertz(50); sv[i].attach(pins[i], 500, 2500); svWrite(i, toServo(i, 0)); }
  randomSeed(esp_random());
  delay(300);
  Serial.printf("R,READY,%s\n", FW_VERSION);
  startSeq(ACTS, CNT(ACTS), "ohayo");
}

char buf[96]; uint8_t bn = 0;
void loop() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n') { buf[bn] = 0; bn = 0; handleLine(buf); }
    else if (bn < sizeof(buf) - 1) buf[bn++] = c;
  }
  motionTick(); seqTick(); beepTick(); buttonTick(); touchTick(); eyeTick();
}
