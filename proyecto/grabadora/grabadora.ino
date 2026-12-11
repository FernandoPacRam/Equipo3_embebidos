#include <ESP_I2S.h>

const int PIN_I2S_SCK = 26, PIN_I2S_WS = 25, PIN_I2S_SD = 33;
const int PIN_LED = 2, PIN_BOCINA = 27;

const uint32_t FS = 16000;
const int N_MUESTRAS = 24000;
const int DESCARTE = 1600;

I2SClass i2s;
int16_t* audio;

void pitido(int freq, int ms) {
  uint32_t medio = 500000UL / freq, ciclos = (uint32_t)freq * ms / 1000;
  for (uint32_t i = 0; i < ciclos; i++) {
    digitalWrite(PIN_BOCINA, HIGH); delayMicroseconds(medio);
    digitalWrite(PIN_BOCINA, LOW);  delayMicroseconds(medio);
  }
}

// Lee n muestras del INMP441 y las deja en int16 (si destino es NULL, solo las descarta)
void leerMic(int16_t* destino, int n) {
  static int32_t crudo[256];
  int hechas = 0;
  while (hechas < n) {
    int pedir = min(256, n - hechas);
    size_t leidos = i2s.readBytes((char*)crudo, pedir * 4) / 4;
    for (size_t i = 0; i < leidos; i++) {
      int32_t v = crudo[i] >> 14;
      if (v > 32767) v = 32767;
      if (v < -32768) v = -32768;
      if (destino) destino[hechas + i] = (int16_t)v;
    }
    hechas += leidos;
  }
}

void setup() {
  Serial.begin(921600);
  pinMode(PIN_LED, OUTPUT);
  pinMode(PIN_BOCINA, OUTPUT);
  audio = (int16_t*)malloc(N_MUESTRAS * sizeof(int16_t));
  i2s.setPins(PIN_I2S_SCK, PIN_I2S_WS, -1, PIN_I2S_SD);
  if (!audio || !i2s.begin(I2S_MODE_STD, FS, I2S_DATA_BIT_WIDTH_32BIT,
                           I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT)) {
    while (true) { Serial.println("ERROR al iniciar"); delay(1000); }
  }
  Serial.println("LISTO");
}

void loop() {
  if (Serial.available() && Serial.read() == 'R') {
    pitido(1500, 80);
    digitalWrite(PIN_LED, HIGH);
    leerMic(NULL, DESCARTE);
    leerMic(audio, N_MUESTRAS);
    digitalWrite(PIN_LED, LOW);
    Serial.print("AUDIO\n");
    Serial.write((uint8_t*)audio, N_MUESTRAS * 2);
  }
}
