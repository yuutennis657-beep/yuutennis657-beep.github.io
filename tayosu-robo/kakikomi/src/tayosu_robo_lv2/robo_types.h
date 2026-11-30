// たよすロボ Lv2：型（Arduino がつくる関数の宣言より前に読ませるため、別のファイルにしてある）
#pragma once
#include <Arduino.h>
enum Eye { FUTSUU, NIKO, BIKKURI, NEMUI, OYASUMI, HEART, KIRA, KANGAE, KYORO, WINK, EYE_N };
struct Beep { const char *name; const uint16_t *pat; uint8_t n; };
struct Step { uint16_t ms; float l, r, n; const char *eye; const char *beep; };
struct Seq { const char *name; const Step *s; uint8_t n; };
