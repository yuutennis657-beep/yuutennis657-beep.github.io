/*
  たよすロボ Lv1「まわる台」：たよすが ふりむく・光る・鳴る
  ------------------------------------------------------------------
  ・台の上のたよすが左右にふりむく（サーボ SG90 ×1）
  ・ランプ（赤・緑）とブザーで気もちを出す
  ・パソコンのアプリ（たよすロボ.html）から USB であやつる。自分のアプリからも1行で動かせる
  ・パソコンにつながなくても、ボタンを押すたびにちがう動きをする

  ボード  : ESP32-DevKitC（ESP32 Dev Module）
  ライブラリ: ESP32Servo（ラインカーのステップ1と同じ。ライブラリマネージャで「ESP32Servo」を入れる）

  配線（たよすタイマーのスタート機と同じならび。そこにサーボを1つ足すだけ）
    サーボ 信号（オレンジ） → GPIO 13
    サーボ ＋（赤）         → ESP32 の 5V ピン  ※小さい SG90 だけ。大きいサーボ（MG996R）は別の電源にする
                              動いた瞬間に ESP32 が再起動するときは、SG90 もラインカーと同じ別の 5V にする（−は GND と共通）
    サーボ −（茶）         → GND
    1000µF コンデンサ      → サーボの＋と−の間（＋−の向きに注意。動いた瞬間のリセット防止）
    ボタン                 → GPIO 27 と GND の間（抵抗いらず：内部プルアップ使用）
    ブザー（電子ブザー）    → GPIO 26 と GND の間（電気を流すだけで鳴る型。＋の足を 26 へ）
                              鳴らない・音が小さいときは、たよすタイマーの図と同じトランジスタの回路で 5V から鳴らす（プログラムはそのまま）
    ランプ 赤              → GPIO 25 → 抵抗 220Ω → LED の長い足、短い足 → GND
    ランプ 緑（なくてもよい）→ GPIO 33 → 抵抗 220Ω → LED の長い足、短い足 → GND
      ※赤・緑の「2色LED（足が3本）」なら、まん中の足を GND に、外の2本を 220Ω ごしに 25 と 33 へ

  パソコンから送る言葉（1行ずつ・115200bps。シリアルモニタからも打てる）
    ver                 版を答える
    look 40             見ている人から見て右へ 40 度（−80〜80。0 が正面）。look -30 200 のように速さ（度/秒）も付けられる
    pose yatta          動き：mae（正面）iya（いやいや）yatta（やったー）kyoro（きょろきょろ）kuru（くるっ）soppo（そっぽ）puru（ぷるぷる）
    act seikai          動き＋ランプ＋音のセット：seikai（せいかい）zannen（ざんねん）kangae（考え中）yobu（よぶ）ohayo（あいさつ）oyasumi（おやすみ）
    led green           ランプ：off / red / green / orange。led orange blink で点滅
    beep pipi           音：pi / pipi / pii / bubu
    speed 3             動きの速さ（1〜5）
    stop                その場で止まる。ランプと音も消す
    demo                ひととおり見せる
    list                動きとセットの名前を出す
    host 1              アプリがつないだ合図（この間、ボタンは「押された」と知らせるだけになる）。host 0 で元にもどる
    ping                つながっているかの確認（アプリが5秒ごとに送る）
    95                  数字だけ送ると、サーボをその角度（0〜180）へ動かす。正面の角度さがし用
  ロボから来る行のうち、"R," で始まるものをアプリが読む
    R,READY,<版>        起動した
    R,VER,<版>
    R,BTN,<1|2>         ボタンが押された（1=短く  2=1秒長押し）
    R,DONE,<名前>       動きが終わった
    R,AT,<角度>         いまの向き（正面 0、右が＋）
    R,ERR,<内容>        POSE,<名前> / ACT,<名前> / LED,<名前> / BEEP,<名前> / CMD,<言葉>＝知らない名前
    R,PONG

  ※実機未検証。パソコン上の模擬（にせの Arduino）では、どの動きも決めた角度の中で終わることを確かめてあります。
    エラーが出たら、メッセージをそのまま貼ってください。
*/

#include <ESP32Servo.h>

#define FW_VERSION "1.0"

// ===== ここだけ自分のロボに合わせて調整 =====
const int  CENTER_ANGLE    = 90;     // たよすが正面を向くときのサーボの角度（数字だけ送ってさがし、ここを書きかえる）
const int  SWING_MAX       = 80;     // 左右にふる大きさの上限（度）。台やコードに当たるなら小さくする
const bool SERVO_REVERSE   = false;  // 「右」と言ったのに左を向くときは true
const bool RELAX_WHEN_IDLE = false;  // true：止まって2秒たったらサーボの力をぬく（ジーという音が気になるとき。★未確認）
const bool IDLE_PLAY       = false;  // true：アプリにつないでいないとき、ときどききょろきょろする
// =============================================

const int PIN_SERVO  = 13;
const int PIN_BUTTON = 27;
const int PIN_BUZZER = 26;
const int PIN_LED_R  = 25;
const int PIN_LED_G  = 33;

// こまかい調整（ふつうは変えない）
const int      SERVO_MIN_US = 500;    // サーボの信号の幅（ラインカーと同じ）
const int      SERVO_MAX_US = 2400;
const uint32_t TICK_MS      = 20;     // サーボへ指令を出す間隔
const uint32_t HOST_ALIVE_MS = 15000; // アプリから何も来ないままこれだけたったら、ひとりモードにもどる

#define CNT(a) (sizeof(a) / sizeof((a)[0]))
static_assert(CENTER_ANGLE >= 10 && CENTER_ANGLE <= 170, "CENTER_ANGLE は 10〜170 にしてください");
static_assert(SWING_MAX >= 5 && SWING_MAX <= 90, "SWING_MAX は 5〜90 にしてください");

// ---- 動きの部品 ----
struct Step { int8_t deg; uint16_t dps; uint16_t holdMs; };   // 向き（正面 0・右が＋）／速さ（度/秒）／着いてから待つ時間
struct Pose { const char *name; const Step *steps; uint8_t n; };
struct Beep { const char *name; const uint16_t *ms; uint8_t n; };   // 鳴る・休む・鳴る…の長さ（ミリ秒）
struct Act  { const char *name; const char *pose; const char *led; bool blink; const char *beep; uint16_t ledMs; };

const Step S_MAE[]   = {{0, 150, 0}};
const Step S_IYA[]   = {{-25, 300, 40}, {25, 300, 40}, {-25, 300, 40}, {25, 300, 40}, {0, 200, 0}};
const Step S_YATTA[] = {{-40, 400, 0}, {40, 400, 0}, {-40, 400, 0}, {40, 400, 0}, {-20, 300, 0}, {20, 300, 0}, {0, 200, 0}};
const Step S_KYORO[] = {{-50, 90, 600}, {50, 90, 600}, {0, 90, 0}};
const Step S_KURU[]  = {{75, 350, 500}, {0, 150, 0}};
const Step S_SOPPO[] = {{-78, 150, 0}};
const Step S_PURU[]  = {{-8, 200, 60}, {8, 200, 60}, {-8, 200, 60}, {8, 200, 60}, {0, 200, 0}};

const Pose POSES[] = {
  {"mae",   S_MAE,   CNT(S_MAE)},     // 正面にもどる
  {"iya",   S_IYA,   CNT(S_IYA)},     // いやいや（小さく首をふる）
  {"yatta", S_YATTA, CNT(S_YATTA)},   // やったー（大きく体をふる）
  {"kyoro", S_KYORO, CNT(S_KYORO)},   // きょろきょろ（ゆっくり左右を見る）
  {"kuru",  S_KURU,  CNT(S_KURU)},    // くるっ（さっとふりむいて、もどる）
  {"soppo", S_SOPPO, CNT(S_SOPPO)},   // そっぽ（横を向いたまま）
  {"puru",  S_PURU,  CNT(S_PURU)},    // ぷるぷる（小さくふるえる）
};

const uint16_t B_PI[]   = {80};
const uint16_t B_PIPI[] = {70, 60, 70};
const uint16_t B_PII[]  = {400};
const uint16_t B_BUBU[] = {160, 90, 160};
const Beep BEEPS[] = {
  {"pi", B_PI, CNT(B_PI)}, {"pipi", B_PIPI, CNT(B_PIPI)}, {"pii", B_PII, CNT(B_PII)}, {"bubu", B_BUBU, CNT(B_BUBU)},
};

const Act ACTS[] = {
  // 名前        動き      ランプ     点滅    音       ランプを消すまで（0＝つけたまま）
  {"seikai",  "yatta", "green",  false, "pipi", 3000},   // せいかい
  {"zannen",  "iya",   "red",    false, "bubu", 3000},   // ざんねん
  {"kangae",  "kyoro", "orange", true,  "",     0},      // 考え中
  {"yobu",    "kuru",  "orange", false, "pi",   2000},   // よぶ（こっちを見て）
  {"ohayo",   "puru",  "green",  false, "pi",   2000},   // あいさつ
  {"oyasumi", "soppo", "off",    false, "",     0},      // おやすみ（そっぽを向いて消える）
};
const char *const BUTTON_CYCLE[] = {"ohayo", "seikai", "zannen", "kangae", "yobu"};   // ひとりモードでボタンを押すたびに進む順番

// ---- いまの様子 ----
Servo servo;
bool     servoOn = false;
float    curDeg = 0;                 // いまの向き（正面 0・右が＋）
float    limitDeg = SWING_MAX;       // いまの動きで許す大きさ（角度さがしの時だけ広げる）
const Step *seq = nullptr;           // いまやっている動き
uint8_t  seqN = 0, seqI = 0;
const char *seqName = "";
bool     holding = false;
uint32_t holdUntil = 0;
Step     oneStep = {0, 150, 0};      // look・角度さがし用の、1歩だけの動き
int      rawTarget = 0;              // 角度さがし：正面から何度か（int8_t に入らない大きさのため別に持つ）
bool     rawMode = false;
int      speedLevel = 3;
uint32_t lastTickMs = 0, lastMoveMs = 0;

uint8_t  ledColor = 0;               // 1=赤 2=緑 3=両方（オレンジ）
bool     ledBlink = false;
uint32_t ledBlinkT0 = 0;             // 点滅を始めた時刻（言われたらすぐ点くように）
uint32_t ledOffAt = 0;               // 0＝消さない

const uint16_t *bp = nullptr;        // いま鳴らしている音
uint8_t  bpN = 0, bpI = 0;
uint32_t bpNext = 0;
bool     buzzOn = false;
const uint8_t BP_WAIT = 255;         // 「いったん切ってから鳴らす」の待ち中

bool     hostFlag = false;
uint32_t lastCmdMs = 0;
int8_t   demoIdx = -1;               // demo のとちゅうなら 0 以上
uint32_t demoNextAt = 0;
uint32_t idleNextAt = 0;
uint8_t  buttonNext = 0;

// ---- サーボ ----
int degToUs(float deg) {
  float a = (float)CENTER_ANGLE + (SERVO_REVERSE ? -deg : deg);
  a = constrain(a, 3.0f, 177.0f);    // 機械の端には当てない
  return SERVO_MIN_US + (int)(a * (float)(SERVO_MAX_US - SERVO_MIN_US) / 180.0f + 0.5f);
}

void servoWrite() {
  if (!servoOn) { servo.attach(PIN_SERVO, SERVO_MIN_US, SERVO_MAX_US); servoOn = true; }
  servo.writeMicroseconds(degToUs(curDeg));
}

float speedScale() {
  static const float k[] = {0.4f, 0.7f, 1.0f, 1.3f, 1.6f};
  return k[constrain(speedLevel, 1, 5) - 1];
}

void startSeq(const Step *s, uint8_t n, const char *name) {
  seq = s; seqN = n; seqI = 0; seqName = name; holding = false; rawMode = false; limitDeg = SWING_MAX;
}

void finishSeq() {
  seq = nullptr;
  Serial.printf("R,DONE,%s\n", seqName);
  Serial.printf("R,AT,%d\n", (int)(curDeg + (curDeg >= 0 ? 0.5f : -0.5f)));
}

void motionTick(uint32_t ms) {
  if (ms - lastTickMs < TICK_MS) return;
  float dt = (float)(ms - lastTickMs) / 1000.0f;
  lastTickMs = ms;
  if (dt > 0.1f) dt = 0.1f;
  if (!seq) {
    if (RELAX_WHEN_IDLE && servoOn && ms - lastMoveMs > 2000) { servo.detach(); servoOn = false; }
    return;
  }
  if (holding) {
    if ((int32_t)(ms - holdUntil) < 0) return;
    holding = false;
    if (++seqI >= seqN) finishSeq();
    return;
  }
  const Step &st = seq[seqI];
  float target = rawMode ? (float)rawTarget : (float)st.deg;
  target = constrain(target, -limitDeg, limitDeg);
  float dps = (float)st.dps * speedScale();
  if (dps > 600.0f) dps = 600.0f;    // SG90 が追いつける速さまで
  float maxStep = dps * dt;
  float d = target - curDeg;
  lastMoveMs = ms;
  if (fabs(d) <= maxStep) {
    curDeg = target;
    servoWrite();
    if (st.holdMs) { holding = true; holdUntil = ms + st.holdMs; }
    else if (++seqI >= seqN) finishSeq();
  } else {
    curDeg += (d > 0 ? maxStep : -maxStep);
    servoWrite();
  }
}

bool startPose(const char *name) {
  for (uint8_t i = 0; i < CNT(POSES); i++) {
    if (strcmp(POSES[i].name, name) == 0) { startSeq(POSES[i].steps, POSES[i].n, POSES[i].name); return true; }
  }
  return false;
}

void startLook(int deg, int dps) {
  oneStep.deg = (int8_t)constrain(deg, -SWING_MAX, SWING_MAX);
  oneStep.dps = (uint16_t)constrain(dps, 20, 600);
  oneStep.holdMs = 0;
  startSeq(&oneStep, 1, "look");
}

void startRaw(int angle) {             // 角度さがし：サーボの生の角度へ、ゆっくり動かす
  int rel = constrain(angle, 3, 177) - CENTER_ANGLE;   // 機械の端には当てない
  if (SERVO_REVERSE) rel = -rel;
  oneStep.deg = 0; oneStep.dps = 120; oneStep.holdMs = 0;
  startSeq(&oneStep, 1, "raw");
  rawMode = true; rawTarget = rel; limitDeg = 180;
}

// ---- ランプ ----
bool setLed(const char *name, bool blink, uint16_t forMs) {
  uint8_t c;
  if (strcmp(name, "off") == 0) c = 0;
  else if (strcmp(name, "red") == 0) c = 1;
  else if (strcmp(name, "green") == 0) c = 2;
  else if (strcmp(name, "orange") == 0) c = 3;
  else return false;
  ledColor = c; ledBlink = blink;
  ledBlinkT0 = millis();
  ledOffAt = forMs ? (millis() + forMs) : 0;
  if (forMs && ledOffAt == 0) ledOffAt = 1;
  return true;
}

void ledTick(uint32_t ms) {
  if (ledOffAt && (int32_t)(ms - ledOffAt) >= 0) { ledColor = 0; ledBlink = false; ledOffAt = 0; }
  bool on = !ledBlink || (((ms - ledBlinkT0) / 300) % 2 == 0);
  digitalWrite(PIN_LED_R, (on && (ledColor & 1)) ? HIGH : LOW);
  digitalWrite(PIN_LED_G, (on && (ledColor & 2)) ? HIGH : LOW);
}

// ---- 音 ----
void buzz(bool on) { buzzOn = on; digitalWrite(PIN_BUZZER, on ? HIGH : LOW); }

bool startBeep(const char *name) {
  for (uint8_t i = 0; i < CNT(BEEPS); i++) {
    if (strcmp(BEEPS[i].name, name) == 0) {
      bp = BEEPS[i].ms; bpN = BEEPS[i].n;
      if (buzzOn) {                    // 鳴っている最中に次が来たら、いったん切ってから鳴らす（鳴りっぱなしを防ぐ）
        buzz(false); bpI = BP_WAIT; bpNext = millis() + 50;
      } else {
        bpI = 0; buzz(true); bpNext = millis() + bp[0];
      }
      return true;
    }
  }
  return false;
}

void beepStop() { bp = nullptr; buzz(false); }

void beepTick(uint32_t ms) {
  if (!bp || (int32_t)(ms - bpNext) < 0) return;
  if (bpI == BP_WAIT) { bpI = 0; buzz(true); bpNext = ms + bp[0]; return; }
  if (++bpI >= bpN) { beepStop(); return; }
  buzz(bpI % 2 == 0);                  // 0,2,4…番目が「鳴る」、1,3…番目が「休む」
  bpNext = ms + bp[bpI];
}

// ---- セット（動き＋ランプ＋音） ----
bool startAct(const char *name) {
  for (uint8_t i = 0; i < CNT(ACTS); i++) {
    const Act &a = ACTS[i];
    if (strcmp(a.name, name) != 0) continue;
    startPose(a.pose);
    seqName = a.name;                 // 終わりの知らせはセットの名前で出す
    setLed(a.led, a.blink, a.ledMs);
    if (a.beep[0]) startBeep(a.beep); else beepStop();
    return true;
  }
  return false;
}

void stopAll() {
  seq = nullptr; holding = false; demoIdx = -1;
  setLed("off", false, 0);
  beepStop();
}

// ---- アプリがつないでいるか ----
bool hostActive() { return hostFlag && (millis() - lastCmdMs < HOST_ALIVE_MS); }

// ---- ボタン ----
void onButton(int kind) {
  Serial.printf("R,BTN,%d\n", kind);
  if (hostActive()) return;           // アプリがつないでいる間は知らせるだけ。何をするかはアプリが決める
  demoIdx = -1;
  if (kind == 2) { startAct("oyasumi"); return; }
  startAct(BUTTON_CYCLE[buttonNext]);
  buttonNext = (uint8_t)((buttonNext + 1) % CNT(BUTTON_CYCLE));
}

void buttonTick(uint32_t ms) {
  static bool last = false, longSent = false;
  static uint32_t changedAt = 0, downAt = 0;
  bool pressed = (digitalRead(PIN_BUTTON) == LOW);
  if (pressed != last && ms - changedAt > 50) {        // チャタリング対策
    changedAt = ms; last = pressed;
    if (pressed) { downAt = ms; longSent = false; }
    else if (!longSent) onButton(1);                    // はなした時に「短く押した」と決める
  }
  if (last && !longSent && ms - downAt >= 1000) { longSent = true; onButton(2); }
}

// ---- パソコンからの言葉 ----
void handleLine(char *line) {
  lastCmdMs = millis();
  bool digits = true;
  for (char *p = line; *p; p++) if (!isDigit(*p)) { digits = false; break; }
  if (digits) {                         // 数字だけ：角度さがし
    int a = atoi(line);
    if (a < 0 || a > 180) { Serial.println("# 角度は 0〜180 で送ってください"); return; }
    demoIdx = -1;
    startRaw(a);
    Serial.printf("# サーボの角度 = %d（正面にしたい角度が見つかったら、CENTER_ANGLE に書く）\n", a);
    return;
  }
  char *cmd = strtok(line, " ,");
  char *a1 = strtok(nullptr, " ,");
  char *a2 = strtok(nullptr, " ,");
  if (!cmd) return;
  if (strcmp(cmd, "ping") == 0) { Serial.println("R,PONG"); return; }
  if (strcmp(cmd, "ver") == 0) { Serial.printf("R,VER,%s\n", FW_VERSION); return; }
  if (strcmp(cmd, "host") == 0) { hostFlag = (a1 && atoi(a1) != 0); Serial.printf("# アプリ：%s\n", hostFlag ? "つながりました" : "はなれました"); return; }
  if (strcmp(cmd, "speed") == 0) { if (a1) speedLevel = constrain(atoi(a1), 1, 5); Serial.printf("# 速さ = %d\n", speedLevel); return; }
  if (strcmp(cmd, "stop") == 0) { stopAll(); Serial.printf("R,AT,%d\n", (int)(curDeg + (curDeg >= 0 ? 0.5f : -0.5f))); return; }
  if (strcmp(cmd, "list") == 0) {
    Serial.print("# pose:");
    for (uint8_t i = 0; i < CNT(POSES); i++) { Serial.print(" "); Serial.print(POSES[i].name); }
    Serial.println();
    Serial.print("# act:");
    for (uint8_t i = 0; i < CNT(ACTS); i++) { Serial.print(" "); Serial.print(ACTS[i].name); }
    Serial.println();
    return;
  }
  if (strcmp(cmd, "demo") == 0) { demoIdx = 0; demoNextAt = millis(); return; }
  demoIdx = -1;                         // ここから下の言葉が来たら、demo はやめる
  if (strcmp(cmd, "look") == 0) {
    if (!a1) { Serial.println("R,ERR,CMD,look"); return; }
    startLook(atoi(a1), a2 ? atoi(a2) : 150);
    return;
  }
  if (strcmp(cmd, "pose") == 0) { if (!a1 || !startPose(a1)) Serial.printf("R,ERR,POSE,%s\n", a1 ? a1 : ""); return; }
  if (strcmp(cmd, "act") == 0)  { if (!a1 || !startAct(a1))  Serial.printf("R,ERR,ACT,%s\n", a1 ? a1 : ""); return; }
  if (strcmp(cmd, "led") == 0) {
    bool blink = (a2 && strcmp(a2, "blink") == 0);
    if (!a1 || !setLed(a1, blink, 0)) Serial.printf("R,ERR,LED,%s\n", a1 ? a1 : "");
    return;
  }
  if (strcmp(cmd, "beep") == 0) { if (!a1 || !startBeep(a1)) Serial.printf("R,ERR,BEEP,%s\n", a1 ? a1 : ""); return; }
  Serial.printf("R,ERR,CMD,%s\n", cmd);
  Serial.println("# 知らない言葉です。list と送ると、使える名前が出ます");
}

void serialTick() {
  static char buf[48];
  static uint8_t n = 0;
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      if (n) { buf[n] = 0; n = 0; handleLine(buf); }
    } else if (n < sizeof(buf) - 1) {
      buf[n++] = c;
    }
  }
}

// ---- demo・ひとり遊び ----
void showTick(uint32_t ms) {
  if (demoIdx >= 0 && !seq && (int32_t)(ms - demoNextAt) >= 0) {
    if (demoIdx >= (int8_t)CNT(ACTS)) { demoIdx = -1; startPose("mae"); setLed("off", false, 0); return; }
    startAct(ACTS[demoIdx].name);
    demoIdx++;
  } else if (demoIdx >= 0 && seq) {
    demoNextAt = ms + 900;              // 1つ終わったら、ひと呼吸おいて次へ
  }
  if (IDLE_PLAY && demoIdx < 0 && !seq && !hostActive()) {
    if (idleNextAt == 0) idleNextAt = ms + 40000 + (uint32_t)random(50000);
    else if ((int32_t)(ms - idleNextAt) >= 0) { startPose("kyoro"); idleNextAt = 0; }
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_LED_G, OUTPUT);
  buzz(false);

  servo.setPeriodHertz(50);
  curDeg = 0;
  servoWrite();                         // 電源を入れたら必ず正面から始める
  lastTickMs = lastMoveMs = millis();

  Serial.println();                     // 起動時のごみ（改行なしの文字）に READY の行がくっつかないよう、先に改行を1つ出す
  Serial.printf("R,READY,%s\n", FW_VERSION);
  Serial.println("# たよすロボ：準備OK。ボタンを押すか、act seikai などと送ってください");
  startAct("ohayo");
}

void loop() {
  uint32_t ms = millis();
  serialTick();
  buttonTick(ms);
  motionTick(ms);
  ledTick(ms);
  beepTick(ms);
  showTick(ms);
}
