/*
 * Cerradura con reconocimiento de voz DENTRO del ESP32
 * ESP32 WROOM + INMP441 + 3 servos MG90S + OLED SSD1306 + botón + LED + bocina
 *
 * Flujo:
 *   1. El usuario pide su frase en el celular (servidor.py), p. ej. "seven happy bird".
 *   2. Presiona el botón. Se graban 3 palabras, una por pitido (1.5 s cada una).
 *   3. El ESP32 reconoce cada palabra con su propia red neuronal (kws.h + modelo.h).
 *      El audio nunca sale de la cerradura.
 *   4. Manda SOLO el texto al servidor, que valida que la frase sea vigente y no usada.
 *   5. Si es válida, abre el servo de esa zona 5 s.
 *
 * En esta carpeta deben estar: cerradura_kws.ino, kws.h y modelo.h (el que genera entrenar.py)
 * Requiere: core "esp32" 3.x. Librerías: ESP32Servo, Adafruit SSD1306, Adafruit GFX
 */
#include <WiFi.h>
#include <HTTPClient.h>
#include <ESP_I2S.h>
#include <ESP32Servo.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "kws.h"

// ================== CONFIGURA ESTO ==================
const char* WIFI_SSID = "TU_RED";
const char* WIFI_PASS = "TU_CONTRASENA";
const char* URL_SERVIDOR = "http://IP_DE_LA_LAPTOP:5000/verificar";
const float UMBRAL_RMS = 300;     // debajo de esto se considera silencio (ver Monitor Serie)
const float CONFIANZA_MIN = 0.60; // debajo de esto la palabra se marca como "?"
// ====================================================

const int PIN_I2S_SCK = 26, PIN_I2S_WS = 25, PIN_I2S_SD = 33;
const int PIN_SERVOS[3] = {18, 19, 23};
const int PIN_BOTON = 4, PIN_LED = 2, PIN_BOCINA = 27;

const char* ZONAS[3] = {"Laboratorio", "Boveda", "Servidores"};
const int ANG_CERRADO = 0, ANG_ABIERTO = 90;
const uint32_t TIEMPO_ABIERTO_MS = 5000;

const int PALABRAS_POR_FRASE = 3;
const int N_MUESTRAS = 24000;     // 1.5 s por palabra (se elige el mejor segundo)
const int DESCARTE = 1600;

I2SClass i2s;
Servo servos[3];
Adafruit_SSD1306 oled(128, 64, &Wire, -1);
bool oledOk = false;
int16_t* audio;

// ---------------------------------------------------------------
void pantalla(const String& l1, const String& l2 = "", const String& l3 = "") {
  Serial.println(l1 + " | " + l2 + " | " + l3);
  if (!oledOk) return;
  oled.clearDisplay();
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(2); oled.setCursor(0, 0);  oled.println(l1);
  oled.setTextSize(1); oled.setCursor(0, 26); oled.println(l2);
  oled.setCursor(0, 42); oled.println(l3);
  oled.display();
}

void pitido(int freq, int ms) {
  uint32_t medio = 500000UL / freq, ciclos = (uint32_t)freq * ms / 1000;
  for (uint32_t i = 0; i < ciclos; i++) {
    digitalWrite(PIN_BOCINA, HIGH); delayMicroseconds(medio);
    digitalWrite(PIN_BOCINA, LOW);  delayMicroseconds(medio);
  }
}

void leerMic(int16_t* destino, int n) {
  static int32_t crudo[256];
  int hechas = 0;
  while (hechas < n) {
    int pedir = min(256, n - hechas);
    size_t leidos = i2s.readBytes((char*)crudo, pedir * 4) / 4;
    for (size_t i = 0; i < leidos; i++) {
      int32_t v = crudo[i] >> 14;          // MISMA conversión que grabadora.ino
      if (v > 32767) v = 32767;
      if (v < -32768) v = -32768;
      if (destino) destino[hechas + i] = (int16_t)v;
    }
    hechas += leidos;
  }
}

// Graba y reconoce una palabra. Devuelve la palabra o "?".
String escucharPalabra(int numero) {
  pantalla(String("Palabra ") + numero, "Habla tras el pitido");
  pitido(1500, 80);
  digitalWrite(PIN_LED, HIGH);
  leerMic(NULL, DESCARTE);
  leerMic(audio, N_MUESTRAS);
  digitalWrite(PIN_LED, LOW);

  float rms = kws_rms(audio, N_MUESTRAS);
  if (rms < UMBRAL_RMS) {
    Serial.printf("  rms=%.0f -> silencio\n", rms);
    return "?";
  }

  uint32_t t0 = micros();
  float conf;
  int clase = kws_clasificar(audio, N_MUESTRAS, &conf, NULL);
  uint32_t ms = (micros() - t0) / 1000;
  String palabra = KWS_ETIQUETAS[clase];
  Serial.printf("  rms=%.0f  -> %s (%.0f%%)  inferencia %u ms\n",
                rms, palabra.c_str(), conf * 100, ms);

  if (conf < CONFIANZA_MIN || palabra.startsWith("_")) palabra = "?";
  pantalla(String("Palabra ") + numero, "Escuche:", palabra);
  delay(400);
  return palabra;
}

// Manda la frase reconocida al servidor. Respuesta: "OK <zona>" o "NO"
String validar(const String& frase) {
  if (WiFi.status() != WL_CONNECTED) return "ERROR sin WiFi";
  HTTPClient http;
  http.begin(URL_SERVIDOR);
  http.addHeader("Content-Type", "text/plain");
  int codigo = http.POST(frase);
  String r = codigo > 0 ? http.getString() : String("ERROR servidor ") + codigo;
  http.end();
  r.trim();
  return r;
}

void abrir(int zona) {
  pantalla("Abierto", String("Zona: ") + ZONAS[zona], "Se cierra en 5 s");
  digitalWrite(PIN_LED, HIGH);
  pitido(1500, 100); delay(60); pitido(2000, 150);
  servos[zona].write(ANG_ABIERTO);
  delay(TIEMPO_ABIERTO_MS);
  servos[zona].write(ANG_CERRADO);
  digitalWrite(PIN_LED, LOW);
  pitido(1000, 100);
}

void denegar(const String& frase) {
  pantalla("Denegado", "Frase:", frase);
  for (int k = 0; k < 3; k++) {
    digitalWrite(PIN_LED, HIGH); pitido(400, 150);
    digitalWrite(PIN_LED, LOW);  delay(100);
  }
  delay(2000);
}

// ---------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  pinMode(PIN_BOTON, INPUT_PULLUP);
  pinMode(PIN_LED, OUTPUT);
  pinMode(PIN_BOCINA, OUTPUT);

  Wire.begin(21, 22);
  oledOk = oled.begin(SSD1306_SWITCHCAPVCC, 0x3C);

  for (int z = 0; z < 3; z++) {
    servos[z].setPeriodHertz(50);
    servos[z].attach(PIN_SERVOS[z], 500, 2400);
    servos[z].write(ANG_CERRADO);
  }

  audio = (int16_t*)malloc(N_MUESTRAS * sizeof(int16_t));
  if (!audio || !kws_iniciar()) {
    pantalla("Error", "Sin memoria");
    while (true) delay(1000);
  }

  i2s.setPins(PIN_I2S_SCK, PIN_I2S_WS, -1, PIN_I2S_SD);
  if (!i2s.begin(I2S_MODE_STD, 16000, I2S_DATA_BIT_WIDTH_32BIT,
                 I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT)) {
    pantalla("Error", "No inicio el I2S");
    while (true) delay(1000);
  }

  pantalla("WiFi", "Conectando a", WIFI_SSID);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  while (WiFi.status() != WL_CONNECTED) delay(300);
  Serial.print("IP del ESP32: "); Serial.println(WiFi.localIP());

  pantalla("Listo", "Presiona el boton", "y di tu frase");
  pitido(1200, 100);
}

void loop() {
  if (digitalRead(PIN_BOTON) != LOW) return;
  delay(30);
  if (digitalRead(PIN_BOTON) != LOW) return;
  while (digitalRead(PIN_BOTON) == LOW) delay(10);   // esperar a que suelte

  String frase = "";
  for (int k = 1; k <= PALABRAS_POR_FRASE; k++) {
    frase += escucharPalabra(k);
    if (k < PALABRAS_POR_FRASE) frase += " ";
  }
  Serial.println("Frase reconocida: " + frase);

  pantalla("Revisando", frase);
  String r = validar(frase);
  Serial.println("Servidor: " + r);

  if (r.startsWith("OK ")) {
    int zona = r.substring(3, 4).toInt();
    if (zona >= 0 && zona < 3) abrir(zona);
  } else if (r.startsWith("NO")) {
    denegar(frase);
  } else {
    pantalla("Error", r);
    pitido(300, 600);
    delay(2000);
  }
  pantalla("Listo", "Presiona el boton", "y di tu frase");
}
