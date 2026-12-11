"""
Servidor central de la cerradura (versión con reconocimiento en el ESP32).

- Genera una frase de un solo uso por zona (3 palabras del banco, vence en 60 s).
- El usuario la consulta desde su celular: http://IP_LAPTOP:5000
- El ESP32 manda SOLO el texto reconocido a /verificar; el servidor responde
  "OK <zona>" o "NO". El audio nunca sale de la cerradura.
- Registro de accesos en /registro

    pip install flask
    python servidor.py
"""
import random
import socket
import threading
import time

from flask import Flask, request

# Debe coincidir con PALABRAS de entrenar.py
BANCO = ["one", "four", "seven", "nine", "zero",
         "house", "happy", "marvin", "sheila", "bird"]
ZONAS = ["Laboratorio", "Boveda", "Servidores"]   # mismo orden que los servos
PALABRAS_POR_FRASE = 3
VIGENCIA_S = 60
MAX_FALLOS = 3

app = Flask(__name__)
candado = threading.Lock()
frases = {}      # zona -> (lista_de_palabras, vencimiento)
fallos = 0
registro = []


def anotar(evento):
    linea = (time.strftime("%H:%M:%S"), evento)
    registro.append(linea)
    print(*linea)


ESTILO = """<meta name="viewport" content="width=device-width,initial-scale=1">
<style>body{font-family:sans-serif;text-align:center;padding:2em;background:#111;color:#eee}
a{color:#7cf;display:block;margin:1em;font-size:1.3em}.frase{font-size:2.2em;margin:1em 0}
.chico{color:#999}td{padding:.2em .8em}</style>"""


@app.get("/")
def inicio():
    enlaces = "".join(f'<a href="/frase/{z}">Pedir frase: {n}</a>' for z, n in enumerate(ZONAS))
    return f"{ESTILO}<h1>Cerradura por voz</h1>{enlaces}<a href='/registro'>Registro</a>"


@app.get("/frase/<int:zona>")
def pedir_frase(zona):
    if not 0 <= zona < len(ZONAS):
        return "Zona inválida", 404
    palabras = random.sample(BANCO, PALABRAS_POR_FRASE)
    with candado:
        frases[zona] = (palabras, time.time() + VIGENCIA_S)
    anotar(f"Frase generada para {ZONAS[zona]}")
    return f"""{ESTILO}<h2>{ZONAS[zona]}</h2>
<div class="frase">{' &middot; '.join(palabras)}</div>
<p>Vence en <span id="t">{VIGENCIA_S}</span> s &mdash; solo sirve una vez</p>
<p class="chico">Presiona el botón y di una palabra después de cada pitido</p>
<a href="/">Volver</a>
<script>let t={VIGENCIA_S};setInterval(()=>{{if(t>0)t--;
document.getElementById('t').textContent=t;
if(t==0)document.querySelector('.frase').textContent='VENCIDA';}},1000)</script>"""


@app.get("/registro")
def ver_registro():
    filas = "".join(f"<tr><td>{h}</td><td>{e}</td></tr>" for h, e in reversed(registro))
    return f"{ESTILO}<h2>Registro</h2><table style='margin:auto;text-align:left'>{filas}</table><a href='/'>Volver</a>"


@app.post("/verificar")
def verificar():
    global fallos
    palabras = request.get_data(as_text=True).strip().lower().split()
    escuchado = " ".join(palabras) or "(nada)"
    with candado:
        ahora = time.time()
        for z in [z for z, (_, v) in frases.items() if v < ahora]:
            del frases[z]
        for zona, (frase, _) in frases.items():
            if palabras == frase:
                del frases[zona]                  # un solo uso
                fallos = 0
                anotar(f"ACCESO {ZONAS[zona]} ({escuchado})")
                return f"OK {zona}"
        fallos += 1
        anotar(f"DENEGADO: {escuchado} (fallo {fallos}/{MAX_FALLOS})")
        if fallos >= MAX_FALLOS:
            frases.clear()
            fallos = 0
            anotar("Demasiados fallos: se invalidaron todas las frases")
        return "NO"


def ip_local():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(("8.8.8.8", 80))
        return s.getsockname()[0]
    except OSError:
        return "127.0.0.1"
    finally:
        s.close()


if __name__ == "__main__":
    ip = ip_local()
    print(f"\nEn el ESP32 usa: URL_SERVIDOR = \"http://{ip}:5000/verificar\"")
    print(f"Abre en el celular (misma red): http://{ip}:5000\n")
    app.run(host="0.0.0.0", port=5000)
