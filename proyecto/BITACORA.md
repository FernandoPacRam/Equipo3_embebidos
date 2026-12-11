# Bitácora del proyecto — Cerradura activada por palabras clave de voz

Equipo 1 · Aplicaciones de IA en Sistemas Embebidos · 7BM1 · ESCOM-IPN
Integrantes: Barrita Segundo Eduardo · Martínez Granados Axel Eduardo · Pacheco Ramos Fernando


| Fecha | Responsable | Actividad | Resultado / decisión |
|---|---|---|---|
| 2026-09-14 | Equipo | Registro del equipo y propuesta de 1 cuartilla.
| 2026-11-03 | Equipo | Avance 1: hardware, firmware y datos.
| 2026-11-25 | Fernando | Análisis de la propuesta «Cerradura o asistente activado por palabras clave de voz» | Se definió la arquitectura: servidor que genera frases de un solo uso, ESP32 con micrófono y actuador. Se identificó que el ESP32 no transcribe habla libre, así que la frase se arma con un banco léxico fijo de palabras (keyword spotting). |
| 2026-12-06 | Equipo | Revisión del hardware disponible: ESP32 WROOM, servo MG90S, LED, botón, sensor KY-038 y bocina de 8 Ω | Se descartó el KY-038 para reconocer voz porque solo detecta nivel de ruido. La bocina se usará como buzzer pasivo con resistencia en serie. Se decidió comprar un micrófono digital INMP441. |
| 2026-12-08 | Fernando | Primer prototipo con el INMP441: grabación por I2S y reconocimiento en la laptop (Vosk) con servidor Flask | Funcionó el flujo completo, pero la inferencia no ocurría en el dispositivo, como pide el proyecto. Se decidió entrenar un modelo propio para correr dentro del ESP32. |
| 2026-12-08 | Equipo | Diseño del modelo embebido | Banco de 10 palabras de Speech Commands más silencio y desconocido. MFCC de 49 × 13 y CNN pequeña (42 092 parámetros). La frase se dice palabra por palabra, un pitido por palabra. |
| 2026-12-08 | Axel | Motor de inferencia en C (`kws.h`): FFT, MFCC, convolución, max pooling, densas y softmax | Se verificó contra Keras con los mismos audios: misma clase en todos los casos, diferencia máxima de probabilidad 6 × 10⁻⁷. Se redujo la RAM a ≈ 105 KB con buffers ping-pong y sin copiar el audio a float. |
| 2026-12-08 | Eduardo | Script de entrenamiento (`entrenar.py`) y herramienta de grabación (`grabadora.ino`, `grabar_dataset.py`) | Probados con un dataset sintético de la misma estructura que Speech Commands. |
| 2026-12-08 | Fernando | Servidor de frases (`servidor.py`): frases de 3 palabras por zona, vigencia de 60 s, uso único y bloqueo tras 3 fallos | Probado con un reconocedor simulado: acepta la frase correcta, rechaza la incorrecta y la reutilizada. |
| 2026-12-08 | Fernando | Borradores del reporte final y de la presentación | Estructura según el documento del proyecto integrador. |
| 2026-12-09 | Equipo | Integración del hardware: 3 servos, OLED, botón, LED y bocina | Se decidió no usar el PCA9685: el ESP32 genera el PWM de los 3 servos. Diagrama de conexiones con tierra común entre la fuente de 5 V y el ESP32. |
| 2026-12-09 | Axel | Modo de prueba en el firmware (frase escrita por el Monitor Serie) | Permitió probar servidor, servos, OLED y WiFi antes de tener el modelo entrenado. |
| 2026-12-09 | Eduardo | Primer entrenamiento en Google Colab | Exactitud de 85.2 % en el conjunto de prueba (3 772 clips). Palabras más débiles: marvin (72.6 %) y la clase desconocido (53.8 %). |
| 2026-12-09 | Equipo | Grabación del dataset propio con el INMP441 | 720 clips: 60 por clase, 3 hablantes. |
| 2026-12-09 | Eduardo | Reentrenamiento con las grabaciones propias y exportación de `modelo.h` | exactitud del modelo final: 85.2 %] |
| 2026-12-09 | Axel | Compilación del firmware final | El programa (1.36 MB) no cabía en la partición por defecto de 1.25 MB. Se resolvió con el esquema «Huge APP (3 MB)». RAM estática: 54 KB (16.7 %). |
| 2026-12-09 | Equipo | Alimentación | ESP32 alimentado por USB de la laptop. Servos con fuente de 5 V separada y tierra común. Bocina con resistencia de 220 Ω. Para la demo se usará el hotspot del celular, porque las redes escolares suelen bloquear la comunicación entre dispositivos. |
| 2026-12-10 | Equipo | Subida al repositorio | Commits de los tres integrantes (entrenamiento, firmware, servidor y documentación). README con pasos de reproducción. |

## Problemas y soluciones

| Problema | Causa | Solución |
|---|---|---|
| El KY-038 no sirve para reconocer palabras | Solo entrega nivel de sonido, con mucho ruido | Micrófono digital INMP441 por I2S |
| La primera versión reconocía la voz en la laptop | Vosk no corre en el ESP32 | CNN propia y motor de inferencia en C dentro del ESP32 |
| Riesgo de que los MFCC de Python y del ESP32 no coincidan | Diferencias de implementación | Ventana, banco Mel y DCT exportados desde Python en `modelo.h`; verificación contra Keras |
| Archivos en la carpeta equivocada de Colab | Se subieron a `/` en lugar de `/content` | Mover los archivos a `/content` |
| «Sketch too big» al compilar | La partición por defecto es de 1.25 MB | Partition Scheme «Huge APP (3 MB No OTA)» |
