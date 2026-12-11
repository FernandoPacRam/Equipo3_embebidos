/*
 * kws.h -- Reconocedor de palabras clave en C puro (sin librerías)
 *
 *   audio int16 -> mejor segundo -> MFCC (49x13) -> CNN -> probabilidades
 *
 * Hace EXACTAMENTE lo mismo que entrenar.py. Todo lo que depende del
 * entrenamiento (ventana, banco Mel, DCT, normalización y pesos) viene de modelo.h.
 *
 * Uso:
 *   kws_iniciar();                                  // una vez, en setup()
 *   int clase = kws_clasificar(audio, n, &confianza);
 *   KWS_ETIQUETAS[clase]                            // nombre de la palabra
 */
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "modelo.h"

// Tamaños derivados de la arquitectura
#define KWS_H1 KWS_N_TRAMAS          // 49
#define KWS_W1 KWS_N_MFCC            // 13
#define KWS_H2 (KWS_H1 / 2)          // 24
#define KWS_W2 (KWS_W1 / 2)          // 6
#define KWS_H3 (KWS_H2 / 2)          // 12
#define KWS_W3 (KWS_W2 / 2)          // 3
#define KWS_PLANO (KWS_H3 * KWS_W3 * KWS_C2)

#define KWS_MAX(a, b) ((a) > (b) ? (a) : (b))
#define KWS_TAM_A KWS_MAX(KWS_H1 * KWS_W1 * KWS_C1, KWS_H2 * KWS_W2 * KWS_C2)
#define KWS_TAM_B KWS_MAX(KWS_H2 * KWS_W2 * KWS_C1, KWS_H1 * KWS_W1)

// Buffers (se piden con malloc para no llenar la RAM estática)
static float* kws_re;       // FFT parte real
static float* kws_im;       // FFT parte imaginaria
static float* kws_cos;      // tabla de giros (twiddles)
static float* kws_sin;
static float* kws_pot;      // espectro de potencia
static float* kws_A;        // activaciones (ping)
static float* kws_B;        // activaciones (pong)

static int kws_iniciar(void) {
  kws_re  = (float*)malloc(sizeof(float) * KWS_NFFT);
  kws_im  = (float*)malloc(sizeof(float) * KWS_NFFT);
  kws_cos = (float*)malloc(sizeof(float) * KWS_NFFT / 2);
  kws_sin = (float*)malloc(sizeof(float) * KWS_NFFT / 2);
  kws_pot = (float*)malloc(sizeof(float) * KWS_N_BINS);
  kws_A   = (float*)malloc(sizeof(float) * KWS_TAM_A);
  kws_B   = (float*)malloc(sizeof(float) * KWS_TAM_B);
  if (!kws_re || !kws_im || !kws_cos || !kws_sin || !kws_pot || !kws_A || !kws_B)
    return 0;
  for (int k = 0; k < KWS_NFFT / 2; k++) {
    kws_cos[k] = (float)cos(2.0 * M_PI * k / KWS_NFFT);
    kws_sin[k] = (float)-sin(2.0 * M_PI * k / KWS_NFFT);
  }
  return 1;
}

// ------------------------------------------------------------------
// 1) Elegir el segundo con más energía (igual que mejor_ventana() en Python)
static int kws_mejor_inicio(const int16_t* audio, int n) {
  if (n <= KWS_LARGO) return 0;
  int bloques = n / KWS_SALTO;
  int por_ventana = KWS_LARGO / KWS_SALTO;
  int mejor = 0;
  double suma_mejor = -1, suma = 0;
  // energía por bloque, ventana deslizante
  double* e = (double*)malloc(sizeof(double) * bloques);
  for (int b = 0; b < bloques; b++) {
    double s = 0;
    for (int i = 0; i < KWS_SALTO; i++) {
      double v = audio[b * KWS_SALTO + i];
      s += v * v;
    }
    e[b] = s;
  }
  for (int b = 0; b + por_ventana <= bloques; b++) {
    if (b == 0) { for (int j = 0; j < por_ventana; j++) suma += e[j]; }
    else suma += e[b + por_ventana - 1] - e[b - 1];
    if (suma > suma_mejor + 1e-9) { suma_mejor = suma; mejor = b; }
  }
  free(e);
  return mejor * KWS_SALTO;
}

// RMS del segundo elegido (sirve para detectar silencio antes de usar la red)
static float kws_rms(const int16_t* audio, int n) {
  int ini = kws_mejor_inicio(audio, n);
  int m = n - ini < KWS_LARGO ? n - ini : KWS_LARGO;
  double s = 0;
  for (int i = 0; i < m; i++) s += (double)audio[ini + i] * audio[ini + i];
  return (float)sqrt(s / KWS_LARGO);
}

// ------------------------------------------------------------------
// 2) FFT compleja radix-2 en el lugar (re, im de tamaño KWS_NFFT)
static void kws_fft(float* re, float* im) {
  const int N = KWS_NFFT;
  for (int i = 1, j = 0; i < N; i++) {           // reordenamiento bit-reverso
    int bit = N >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) {
      float t = re[i]; re[i] = re[j]; re[j] = t;
      t = im[i]; im[i] = im[j]; im[j] = t;
    }
  }
  for (int len = 2; len <= N; len <<= 1) {       // mariposas
    int paso = N / len;
    for (int i = 0; i < N; i += len) {
      for (int k = 0; k < len / 2; k++) {
        float wr = kws_cos[k * paso], wi = kws_sin[k * paso];
        int a = i + k, b = i + k + len / 2;
        float tr = re[b] * wr - im[b] * wi;
        float ti = re[b] * wi + im[b] * wr;
        re[b] = re[a] - tr; im[b] = im[a] - ti;
        re[a] += tr;        im[a] += ti;
      }
    }
  }
}

// 3) MFCC normalizados -> salida[N_TRAMAS * N_MFCC]
static void kws_mfcc(const int16_t* audio, int n, float* salida) {
  int ini = kws_mejor_inicio(audio, n);
  int m = n - ini < KWS_LARGO ? n - ini : KWS_LARGO;

  // Quitar DC y normalizar al pico, sin copiar el audio (ahorra 64 KB de RAM).
  // Las muestras después del final cuentan como 0, igual que el relleno de Python.
  double media = 0;
  for (int i = 0; i < m; i++) media += audio[ini + i];
  media /= KWS_LARGO;
  float fm = (float)media, pico = m < KWS_LARGO ? fabsf(fm) : 0;
  for (int i = 0; i < m; i++) {
    float v = fabsf((float)audio[ini + i] - fm);
    if (v > pico) pico = v;
  }
  float esc = 1.0f / (pico + 1e-6f);

  float log_mel[KWS_N_MEL];
  for (int t = 0; t < KWS_N_TRAMAS; t++) {
    for (int i = 0; i < KWS_NFFT; i++) {
      int j = t * KWS_SALTO + i;
      float v = ((j < m ? (float)audio[ini + j] : 0.0f) - fm) * esc;
      kws_re[i] = v * KWS_VENTANA[i];
      kws_im[i] = 0;
    }
    kws_fft(kws_re, kws_im);
    for (int k = 0; k < KWS_N_BINS; k++)
      kws_pot[k] = kws_re[k] * kws_re[k] + kws_im[k] * kws_im[k];

    for (int m2 = 0; m2 < KWS_N_MEL; m2++) {
      const float* fila = &KWS_MEL[m2 * KWS_N_BINS];
      float s = 0;
      for (int k = 0; k < KWS_N_BINS; k++) s += fila[k] * kws_pot[k];
      log_mel[m2] = logf(s + KWS_EPS_LOG);
    }
    for (int c = 0; c < KWS_N_MFCC; c++) {
      float s = 0;
      for (int m2 = 0; m2 < KWS_N_MEL; m2++) s += KWS_DCT[c * KWS_N_MEL + m2] * log_mel[m2];
      salida[t * KWS_N_MFCC + c] = (s - KWS_MEDIA[c]) / KWS_DESV[c];
    }
  }
}

// ------------------------------------------------------------------
// 4) Capas de la red (formato de Keras: [alto][ancho][canal])
static void kws_conv3x3_relu(const float* in, int H, int W, int Cin,
                             const float* w, const float* b, int Cout, float* out) {
  for (int h = 0; h < H; h++)
    for (int x = 0; x < W; x++)
      for (int co = 0; co < Cout; co++) {
        float s = b[co];
        for (int kh = 0; kh < 3; kh++) {
          int ih = h + kh - 1;
          if (ih < 0 || ih >= H) continue;
          for (int kw = 0; kw < 3; kw++) {
            int iw = x + kw - 1;
            if (iw < 0 || iw >= W) continue;
            const float* pin = &in[(ih * W + iw) * Cin];
            const float* pw = &w[((kh * 3 + kw) * Cin) * Cout + co];
            for (int ci = 0; ci < Cin; ci++) s += pin[ci] * pw[ci * Cout];
          }
        }
        out[(h * W + x) * Cout + co] = s > 0 ? s : 0;
      }
}

static void kws_maxpool2(const float* in, int H, int W, int C, float* out) {
  int Ho = H / 2, Wo = W / 2;
  for (int h = 0; h < Ho; h++)
    for (int x = 0; x < Wo; x++)
      for (int c = 0; c < C; c++) {
        float m = in[((2 * h) * W + 2 * x) * C + c];
        float v;
        v = in[((2 * h) * W + 2 * x + 1) * C + c];     if (v > m) m = v;
        v = in[((2 * h + 1) * W + 2 * x) * C + c];     if (v > m) m = v;
        v = in[((2 * h + 1) * W + 2 * x + 1) * C + c]; if (v > m) m = v;
        out[(h * Wo + x) * C + c] = m;
      }
}

static void kws_densa(const float* in, int N, const float* w, const float* b,
                      int M, float* out, int relu) {
  for (int j = 0; j < M; j++) {
    float s = b[j];
    for (int i = 0; i < N; i++) s += in[i] * w[i * M + j];
    out[j] = (relu && s < 0) ? 0 : s;
  }
}

// ------------------------------------------------------------------
// 5) Todo junto: devuelve la clase y llena probs[N_CLASES] (puede ser NULL)
static int kws_clasificar(const int16_t* audio, int n, float* confianza, float* probs) {
  float oculta[KWS_D1];
  float salida[KWS_N_CLASES];

  kws_mfcc(audio, n, kws_B);                                             // 49x13x1
  kws_conv3x3_relu(kws_B, KWS_H1, KWS_W1, 1, KWS_C1_W, KWS_C1_B, KWS_C1, kws_A);
  kws_maxpool2(kws_A, KWS_H1, KWS_W1, KWS_C1, kws_B);                    // 24x6x16
  kws_conv3x3_relu(kws_B, KWS_H2, KWS_W2, KWS_C1, KWS_C2_W, KWS_C2_B, KWS_C2, kws_A);
  kws_maxpool2(kws_A, KWS_H2, KWS_W2, KWS_C2, kws_B);                    // 12x3x32
  kws_densa(kws_B, KWS_PLANO, KWS_D1_W, KWS_D1_B, KWS_D1, oculta, 1);
  kws_densa(oculta, KWS_D1, KWS_D2_W, KWS_D2_B, KWS_N_CLASES, salida, 0);

  // softmax
  float maximo = salida[0];
  for (int i = 1; i < KWS_N_CLASES; i++) if (salida[i] > maximo) maximo = salida[i];
  float suma = 0;
  for (int i = 0; i < KWS_N_CLASES; i++) { salida[i] = expf(salida[i] - maximo); suma += salida[i]; }
  int mejor = 0;
  for (int i = 0; i < KWS_N_CLASES; i++) {
    salida[i] /= suma;
    if (probs) probs[i] = salida[i];
    if (salida[i] > salida[mejor]) mejor = i;
  }
  if (confianza) *confianza = salida[mejor];
  return mejor;
}
