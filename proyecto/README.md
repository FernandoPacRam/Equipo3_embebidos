# Cerradura activada por palabras clave de voz (ESP32)

Proyecto integrador de **Aplicaciones de Inteligencia Artificial en Sistemas Embebidos** (7BM1, ESCOM-IPN).

Cerradura de tres zonas (Laboratorio, Bóveda, Servidores) que se abre con una frase de tres palabras de **un solo uso**. La frase la genera un servidor, vence en 60 s y se invalida al usarse. El ESP32 reconoce cada palabra **localmente** con una red neuronal (MFCC + CNN) escrita en C sin librerías: el audio nunca sale del dispositivo y solo se envía el texto reconocido.

**Equipo:** Barrita Segundo Eduardo · Martínez Granados Axel Eduardo · Pacheco Ramos Fernando
**Profesor:** Rodrigo Ojeda Santillán

## Estructura

```
entrenar.py              Entrena la CNN (Speech Commands + grabaciones propias) y genera modelo.h
grabar_dataset.py        Graba el dataset propio desde la laptop por USB
grabadora/grabadora.ino  Sketch del ESP32 para grabar clips de 1.5 s con el INMP441
cerradura_kws/
  cerradura_kws.ino      Firmware de la cerradura (micrófono, servos, OLED, WiFi)
  kws.h                  Motor de inferencia en C: FFT, MFCC, convolución, pooling, densas
  modelo.h               Modelo entrenado (pesos y matrices de MFCC), generado por entrenar.py
servidor.py              Servidor Flask: genera frases de un solo uso, valida y registra accesos
```
## Hardware

| Componente | Conexión |
|---|---|
| INMP441 | VDD 3.3 V, GND, SCK GPIO 26, WS GPIO 25, SD GPIO 33, L/R a GND |
| OLED SSD1306 128×64 | VCC 3.3 V, GND, SDA GPIO 21, SCL GPIO 22 |
| Servos (Laboratorio, Bóveda, Servidores) | Señal GPIO 18 / 19 / 23; 5 V y GND de fuente externa |
| Push button | GPIO 4 a GND (pull-up interno) |
| LED | GPIO 2 con resistencia de 220 Ω |
| Bocina 8 Ω | GPIO 27 con resistencia de 220 Ω |

La GND de la fuente de los servos debe estar unida a la GND del ESP32.

## Modelo

- Banco léxico: one, four, seven, nine, zero, house, happy, marvin, sheila, bird, más silencio y desconocido (12 clases).
- Datos: Speech Commands v0.02 (Google) + 720 grabaciones propias con el INMP441 (60 por clase, 3 hablantes).
- Características: 49 tramas × 13 MFCC por segundo de audio.
- Red: Conv 3×3 (16) → MaxPool → Conv 3×3 (32) → MaxPool → Dense 32 → Dense 12. 42 092 parámetros (164 KB en float32).
- Exactitud en el conjunto de prueba: **85.2 %** (87.6 % en las 10 palabras del banco).

## Cómo reproducirlo

1. **Arduino IDE:** paquete de tarjetas "esp32" 3.x y librerías ESP32Servo, Adafruit SSD1306 y Adafruit GFX. Placa "ESP32 Dev Module" con Partition Scheme **"Huge APP (3MB No OTA)"**.
2. **Dataset propio (opcional):** cargar `grabadora/grabadora.ino` y ejecutar
   `python grabar_dataset.py <puerto>`.
3. **Entrenamiento:** subir `entrenar.py` (y `mis_grabaciones.zip`) a Google Colab y ejecutar `!python entrenar.py`. Copiar el `modelo.h` resultante a `cerradura_kws/`.
4. **Firmware:** en `cerradura_kws.ino` poner la red WiFi y `URL_SERVIDOR`, y cargarlo al ESP32.
5. **Servidor:** `pip install -r requirements.txt` y `python servidor.py`. Abrir en el celular la dirección que imprime (misma red que el ESP32).

Si se cambia el banco léxico, debe cambiarse igual en `entrenar.py`, `grabar_dataset.py` y `servidor.py`.

## Uso de IA

Se usó Claude (Anthropic) como apoyo para proponer la arquitectura, generar el primer borrador del código, verificar el motor en C contra Keras y redactar la documentación. El equipo revisó, probó y ajustó todo el código.
