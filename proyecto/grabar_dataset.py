import os
import sys
import time

import numpy as np
import serial
from scipy.io import wavfile

ETIQUETAS = ["one", "four", "seven", "nine", "zero",
             "house", "happy", "marvin", "sheila", "bird",
             "_silencio_", "_desconocido_"]
N_BYTES = 24000 * 2
CARPETA = "mis_grabaciones"


def grabar_una(puerto):
    puerto.reset_input_buffer()
    puerto.write(b"R")
    while True:
        linea = puerto.readline()
        if not linea:
            raise TimeoutError("El ESP32 no respondió. ¿Cargaste grabadora.ino?")
        if linea.strip() == b"AUDIO":
            break
    datos = puerto.read(N_BYTES)
    if len(datos) != N_BYTES:
        raise IOError("Audio incompleto")
    return np.frombuffer(datos, dtype="<i2")


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return
    puerto = serial.Serial(sys.argv[1], 921600, timeout=5)
    time.sleep(2)
    persona = input("Tu nombre (sin espacios): ").strip() or "anonimo"

    while True:
        print("\nEtiquetas:")
        for i, e in enumerate(ETIQUETAS):
            carpeta = os.path.join(CARPETA, e)
            n = len(os.listdir(carpeta)) if os.path.isdir(carpeta) else 0
            print(f"  {i:2d}) {e:14s} ({n} grabaciones)")
        op = input("Número de etiqueta (Enter para salir): ").strip()
        if not op:
            break
        etiqueta = ETIQUETAS[int(op)]
        veces = int(input("¿Cuántas repeticiones? [30]: ") or 30)
        carpeta = os.path.join(CARPETA, etiqueta)
        os.makedirs(carpeta, exist_ok=True)

        if etiqueta == "_silencio_":
            print("Quédate callado; se graba el ruido del ambiente.")
        elif etiqueta == "_desconocido_":
            print("Di cualquier palabra que NO esté en el banco (cambia cada vez).")
        else:
            print(f"Di «{etiqueta}» justo después de cada pitido. Varía tono y distancia.")
        input("Enter para empezar...")

        for k in range(veces):
            audio = grabar_una(puerto)
            rms = float(np.sqrt(np.mean(audio.astype(float) ** 2)))
            pico = int(np.abs(audio).max())
            nombre = f"{persona}_{int(time.time() * 1000)}.wav"
            wavfile.write(os.path.join(carpeta, nombre), 16000, audio)
            aviso = ""
            if pico >= 32767:
                aviso = "  <- SATURÓ, aléjate un poco"
            elif etiqueta[0] != "_" and pico < 1500:
                aviso = "  <- muy bajo, acércate"
            print(f"  {k + 1:2d}/{veces}  rms={rms:7.0f}  pico={pico:6d}{aviso}")
            time.sleep(0.6)
    puerto.close()


if __name__ == "__main__":
    main()
