import os
import random
import tarfile
import urllib.request

import numpy as np
from scipy.io import wavfile

PALABRAS = ["one", "four", "seven", "nine", "zero",
            "house", "happy", "marvin", "sheila", "bird"]
SILENCIO = "_silencio_"
DESCONOCIDO = "_desconocido_"
ETIQUETAS = PALABRAS + [SILENCIO, DESCONOCIDO]

MAX_POR_CLASE = 3000
REPETIR_PROPIAS = 8
EPOCAS = 25
DIR_DATOS = "speech_commands"
DIR_PROPIAS = "mis_grabaciones"
URL = "http://download.tensorflow.org/data/speech_commands_v0.02.tar.gz"
SEMILLA = 42
random.seed(SEMILLA)
np.random.seed(SEMILLA)

FS = 16000
LARGO = 16000
NFFT = 512
SALTO = 320 
N_TRAMAS = 1 + (LARGO - NFFT) // SALTO 
N_BINS = NFFT // 2 + 1 
N_MEL = 40
N_MFCC = 13
F_MIN, F_MAX = 20.0, 7600.0
EPS_LOG = 1e-6

def hz_a_mel(f):
    return 2595.0 * np.log10(1.0 + f / 700.0)


def mel_a_hz(m):
    return 700.0 * (10.0 ** (m / 2595.0) - 1.0)


def banco_mel():
    """Matriz (N_MEL, N_BINS) de filtros triangulares."""
    puntos = mel_a_hz(np.linspace(hz_a_mel(F_MIN), hz_a_mel(F_MAX), N_MEL + 2))
    freqs = np.linspace(0, FS / 2, N_BINS)
    M = np.zeros((N_MEL, N_BINS))
    for m in range(N_MEL):
        izq, centro, der = puntos[m], puntos[m + 1], puntos[m + 2]
        subida = (freqs - izq) / (centro - izq)
        bajada = (der - freqs) / (der - centro)
        M[m] = np.maximum(0, np.minimum(subida, bajada))
    return M.astype(np.float32)


def matriz_dct():
    """DCT-II ortonormal, solo los primeros N_MFCC coeficientes: (N_MFCC, N_MEL)."""
    n = np.arange(N_MEL)
    D = np.array([np.cos(np.pi * k * (2 * n + 1) / (2 * N_MEL)) for k in range(N_MFCC)])
    D[0] *= np.sqrt(1.0 / N_MEL)
    D[1:] *= np.sqrt(2.0 / N_MEL)
    return D.astype(np.float32)


VENTANA = np.hanning(NFFT + 1)[:NFFT].astype(np.float32)
MEL = banco_mel()
DCT = matriz_dct()


def mejor_ventana(x):
    """De un audio más largo que 1 s, elige el segundo con más energía
    (bloques de SALTO muestras). El ESP32 hace exactamente lo mismo."""
    x = np.asarray(x, dtype=np.float32)
    if len(x) <= LARGO:
        return np.pad(x, (0, LARGO - len(x)))
    n_bloques = len(x) // SALTO
    e = np.array([np.sum(x[b * SALTO:(b + 1) * SALTO] ** 2) for b in range(n_bloques)])
    por_ventana = LARGO // SALTO
    sumas = [e[b:b + por_ventana].sum() for b in range(n_bloques - por_ventana + 1)]
    ini = int(np.argmax(sumas)) * SALTO
    return x[ini:ini + LARGO]


def mfcc(x):
    """x: 16000 muestras (cualquier escala). Devuelve (N_TRAMAS, N_MFCC) SIN normalizar."""
    x = np.asarray(x, dtype=np.float32)
    x = x - x.mean()
    x = x / (np.max(np.abs(x)) + 1e-6)
    tramas = np.stack([x[t * SALTO:t * SALTO + NFFT] for t in range(N_TRAMAS)])
    espectro = np.fft.rfft(tramas * VENTANA, n=NFFT)
    potencia = (espectro.real ** 2 + espectro.imag ** 2).astype(np.float32)
    log_mel = np.log(potencia @ MEL.T + EPS_LOG)
    return (log_mel @ DCT.T).astype(np.float32)


def leer_wav(ruta):
    fs, x = wavfile.read(ruta)
    assert fs == FS, f"{ruta}: se esperaba {FS} Hz y tiene {fs}"
    if x.ndim > 1:
        x = x[:, 0]
    return x.astype(np.float32)

def descargar():
    if os.path.isdir(DIR_DATOS):
        return
    print("Descargando Speech Commands (2.3 GB)...")
    urllib.request.urlretrieve(URL, "sc.tar.gz")
    os.makedirs(DIR_DATOS)
    with tarfile.open("sc.tar.gz") as t:
        t.extractall(DIR_DATOS)
    os.remove("sc.tar.gz")


def listas_oficiales():
    def leer(nombre):
        with open(os.path.join(DIR_DATOS, nombre)) as f:
            return set(l.strip() for l in f)
    return leer("validation_list.txt"), leer("testing_list.txt")


def armar_listas():
    """Devuelve {'train': [(ruta, etiqueta)], 'val': [...], 'test': [...]}"""
    val, test = listas_oficiales()
    otras = [d for d in os.listdir(DIR_DATOS)
             if os.path.isdir(os.path.join(DIR_DATOS, d))
             and not d.startswith("_") and d not in PALABRAS]
    conjuntos = {"train": [], "val": [], "test": []}

    def agregar(ruta_rel, etiqueta):
        destino = "val" if ruta_rel in val else "test" if ruta_rel in test else "train"
        conjuntos[destino].append((os.path.join(DIR_DATOS, ruta_rel), etiqueta))

    for p in PALABRAS:
        archivos = sorted(os.listdir(os.path.join(DIR_DATOS, p)))
        random.shuffle(archivos)
        for a in archivos[:int(MAX_POR_CLASE * 1.25)]:
            agregar(f"{p}/{a}", p)

    todas = [f"{d}/{a}" for d in otras for a in os.listdir(os.path.join(DIR_DATOS, d))]
    random.shuffle(todas)
    for r in todas[:int(MAX_POR_CLASE * 1.25)]:
        agregar(r, DESCONOCIDO)
    return conjuntos


def ruidos_de_fondo():
    carpeta = os.path.join(DIR_DATOS, "_background_noise_")
    return [leer_wav(os.path.join(carpeta, f)) for f in os.listdir(carpeta) if f.endswith(".wav")]


def recorte_de_ruido(ruidos):
    r = random.choice(ruidos)
    i = random.randint(0, len(r) - LARGO)
    return r[i:i + LARGO]


def aumentar(x, ruidos):
    """Desplazamiento en el tiempo + ruido de fondo a volumen bajo."""
    x = mejor_ventana(x)
    corrimiento = random.randint(-1600, 1600)
    x = np.roll(x, corrimiento)
    if corrimiento > 0:
        x[:corrimiento] = 0
    elif corrimiento < 0:
        x[corrimiento:] = 0
    if random.random() < 0.8:
        ruido = recorte_de_ruido(ruidos)
        nivel = random.uniform(0, 0.1) * (np.max(np.abs(x)) + 1) / (np.max(np.abs(ruido)) + 1)
        x = x + nivel * ruido
    return x


def grabaciones_propias():
    """mis_grabaciones/<etiqueta>/*.wav  (etiqueta = palabra, _silencio_ o _desconocido_)"""
    datos = []
    if not os.path.isdir(DIR_PROPIAS):
        return datos
    for etiqueta in os.listdir(DIR_PROPIAS):
        if etiqueta not in ETIQUETAS:
            print("Ignoro carpeta", etiqueta)
            continue
        carpeta = os.path.join(DIR_PROPIAS, etiqueta)
        for f in sorted(os.listdir(carpeta)):
            if f.endswith(".wav"):
                datos.append((os.path.join(carpeta, f), etiqueta))
    return datos

# %%
def construir_conjuntos():
    descargar()
    listas = armar_listas()
    ruidos = ruidos_de_fondo()
    propias = grabaciones_propias()
    random.shuffle(propias)
    corte = int(len(propias) * 0.8)
    print(f"Grabaciones propias: {len(propias)}")

    X = {k: [] for k in ("train", "val", "test")}
    Y = {k: [] for k in ("train", "val", "test")}

    def meter(conj, x, etiqueta):
        X[conj].append(mfcc(x))
        Y[conj].append(ETIQUETAS.index(etiqueta))

    for conj, lista in listas.items():
        print(f"Procesando {conj}: {len(lista)} audios")
        for ruta, etiqueta in lista:
            x = leer_wav(ruta)
            meter(conj, aumentar(x, ruidos) if conj == "train" else mejor_ventana(x), etiqueta)
        n_sil = MAX_POR_CLASE if conj == "train" else MAX_POR_CLASE // 8
        for _ in range(n_sil):
            meter(conj, recorte_de_ruido(ruidos) * random.uniform(0, 1), SILENCIO)

    for i, (ruta, etiqueta) in enumerate(propias):
        x = leer_wav(ruta)
        if i < corte:
            meter("val" if i % 10 == 0 else "train", mejor_ventana(x), etiqueta)
            for _ in range(REPETIR_PROPIAS - 1):
                meter("train", aumentar(x, ruidos), etiqueta)
        else:
            meter("test", mejor_ventana(x), etiqueta)

    return {k: (np.array(X[k])[..., None], np.array(Y[k])) for k in X}

import tensorflow as tf


def crear_modelo(n_clases):
    return tf.keras.Sequential([
        tf.keras.layers.Input((N_TRAMAS, N_MFCC, 1)),
        tf.keras.layers.Conv2D(16, 3, padding="same", activation="relu"),
        tf.keras.layers.MaxPooling2D(2),                       # 24 x 6
        tf.keras.layers.Conv2D(32, 3, padding="same", activation="relu"),
        tf.keras.layers.MaxPooling2D(2),                       # 12 x 3
        tf.keras.layers.Flatten(),
        tf.keras.layers.Dropout(0.3),
        tf.keras.layers.Dense(32, activation="relu"),
        tf.keras.layers.Dense(n_clases, activation="softmax"),
    ])


def entrenar(datos):
    Xtr, ytr = datos["train"]
    Xva, yva = datos["val"]
    media = Xtr.mean(axis=(0, 1, 3)).astype(np.float32)
    desv = (Xtr.std(axis=(0, 1, 3)) + 1e-6).astype(np.float32)
    norm = lambda X: (X - media[None, None, :, None]) / desv[None, None, :, None]

    modelo = crear_modelo(len(ETIQUETAS))
    modelo.compile(optimizer=tf.keras.optimizers.Adam(1e-3),
                   loss="sparse_categorical_crossentropy", metrics=["accuracy"])
    modelo.summary()
    modelo.fit(norm(Xtr), ytr, validation_data=(norm(Xva), yva),
               epochs=EPOCAS, batch_size=64,
               callbacks=[tf.keras.callbacks.EarlyStopping(patience=5, restore_best_weights=True)])
    return modelo, media, desv, norm


def evaluar(modelo, norm, datos):
    Xte, yte = datos["test"]
    pred = modelo.predict(norm(Xte), verbose=0).argmax(1)
    print(f"\nExactitud en prueba: {(pred == yte).mean() * 100:.1f}%\n")
    print("Matriz de confusión (filas = real, columnas = predicho)")
    print(" " * 14 + " ".join(f"{e[:5]:>5}" for e in ETIQUETAS))
    for i, e in enumerate(ETIQUETAS):
        fila = [(pred[yte == i] == j).sum() for j in range(len(ETIQUETAS))]
        print(f"{e[:13]:>13} " + " ".join(f"{v:5d}" for v in fila))

def arreglo_c(nombre, valores):
    v = np.asarray(valores, dtype=np.float32).ravel()
    cuerpo = ",\n".join(", ".join(f"{x:.8e}f" for x in v[i:i + 8]) for i in range(0, len(v), 8))
    return f"static const float {nombre}[{len(v)}] = {{\n{cuerpo}\n}};\n\n"


def exportar(modelo, media, desv, ruta="modelo.h"):
    capas = [c for c in modelo.layers if c.get_weights()]
    (c1w, c1b), (c2w, c2b), (d1w, d1b), (d2w, d2b) = [c.get_weights() for c in capas]
    with open(ruta, "w") as f:
        f.write("// Generado por entrenar.py -- NO editar a mano\n#pragma once\n\n")
        for nombre, valor in [("FS", FS), ("LARGO", LARGO), ("NFFT", NFFT), ("SALTO", SALTO),
                              ("N_TRAMAS", N_TRAMAS), ("N_BINS", N_BINS), ("N_MEL", N_MEL),
                              ("N_MFCC", N_MFCC), ("N_CLASES", len(ETIQUETAS)),
                              ("C1", c1w.shape[3]), ("C2", c2w.shape[3]), ("D1", d1w.shape[1])]:
            f.write(f"#define KWS_{nombre} {valor}\n")
        f.write(f"#define KWS_EPS_LOG {EPS_LOG}f\n\n")
        f.write("static const char* KWS_ETIQUETAS[] = {"
                + ", ".join(f'"{e}"' for e in ETIQUETAS) + "};\n\n")
        f.write(arreglo_c("KWS_VENTANA", VENTANA))
        f.write(arreglo_c("KWS_MEL", MEL))
        f.write(arreglo_c("KWS_DCT", DCT))
        f.write(arreglo_c("KWS_MEDIA", media))
        f.write(arreglo_c("KWS_DESV", desv))
        f.write(arreglo_c("KWS_C1_W", c1w)); f.write(arreglo_c("KWS_C1_B", c1b))
        f.write(arreglo_c("KWS_C2_W", c2w)); f.write(arreglo_c("KWS_C2_B", c2b))
        f.write(arreglo_c("KWS_D1_W", d1w)); f.write(arreglo_c("KWS_D1_B", d1b))
        f.write(arreglo_c("KWS_D2_W", d2w)); f.write(arreglo_c("KWS_D2_B", d2b))
    n = sum(w.size for c in capas for w in c.get_weights())
    print(f"Exportado {ruta}: {n} parámetros (~{n * 4 / 1024:.0f} KB en flash)")

if __name__ == "__main__":
    datos = construir_conjuntos()
    modelo, media, desv, norm = entrenar(datos)
    evaluar(modelo, norm, datos)
    exportar(modelo, media, desv)
    modelo.save("modelo.keras")
    try:
        from google.colab import files
        files.download("modelo.h")
    except ImportError:
        pass
