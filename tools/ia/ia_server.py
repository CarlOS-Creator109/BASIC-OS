#!/usr/bin/env python3
"""ia_server.py - puente entre BASIC-OS (IA.APP, por BNM) y ollama, para correr en la Dell.

BASIC-OS manda  POST /ask  con el cuerpo  "BOSIA 1\\nCLAVE\\npregunta"  y recibe la respuesta de la IA en texto ASCII.
Como un modelo en CPU tarda, el servidor manda las cabeceras de inmediato y un espacio cada 5 s mientras piensa
(BN da por muerta una conexion que pasa ~20 s sin datos). IA.APP ignora los espacios del inicio.

Uso:   python3 ia_server.py                       (puerto 8088, modelo delu3.0)
       IA_MODEL=qwen3:4b IA_KEY=secreto IA_PORT=8088 python3 ia_server.py
Por HTTPS desde fuera de casa:  tailscale funnel --bg 8088   (da https://<maquina>.<tailnet>.ts.net)
En la LAN basta http://192.168.1.87:8088 (IA.CFG: 1a linea la URL, 2a la clave si pusiste IA_KEY).
Variables: IA_MODEL (delu3.0), IA_PORT (8088), IA_KEY (vacia = sin clave), IA_MAXTOK (300), IA_OLLAMA (http://127.0.0.1:11434),
           IA_SYSTEM (instruccion para responder corto y en ASCII), IA_GAP (segundos minimos entre preguntas por IP, 3).
"""
import json, os, re, threading, time, unicodedata, urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

MODEL = os.environ.get("IA_MODEL", "delu3.0")
PORT = int(os.environ.get("IA_PORT", "8088"))
KEY = os.environ.get("IA_KEY", "")
MAXTOK = int(os.environ.get("IA_MAXTOK", "300"))
OLLAMA = os.environ.get("IA_OLLAMA", "http://127.0.0.1:11434")
GAP = float(os.environ.get("IA_GAP", "3"))
SYSTEM = os.environ.get("IA_SYSTEM", "Responde en espanol, claro y breve (maximo 6 renglones). Sin markdown, sin emojis, sin listas largas.")
lock = threading.Lock()          # una pregunta a la vez: la CPU de la Dell no da para mas
last = {}


def ascii_clean(s):
    s = re.sub(r"<think>.*?</think>", "", s, flags=re.S)
    s = unicodedata.normalize("NFKD", s)
    s = "".join(c for c in s if not unicodedata.combining(c))
    s = s.replace("’", "'").replace("“", '"').replace("”", '"').replace("–", "-").replace("—", "-")
    s = s.replace("¿", "?").replace("¡", "!")
    s = re.sub(r"[*#`_]{1,3}", "", s)
    return "".join(c if (c == "\n" or 32 <= ord(c) < 127) else "" for c in s)


def ask_ollama(q):
    body = json.dumps({"model": MODEL, "stream": False, "think": False,
                       "options": {"num_predict": MAXTOK},
                       "messages": [{"role": "system", "content": SYSTEM}, {"role": "user", "content": q}]}).encode()
    req = urllib.request.Request(OLLAMA + "/api/chat", body, {"Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=600) as r:
        return json.load(r)["message"]["content"]


class H(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.0"      # sin Content-Length ni chunked: el cuerpo termina al cerrar

    def log_message(self, fmt, *a):
        print("%s %s" % (self.client_address[0], fmt % a), flush=True)

    def do_GET(self):
        self.send_response(200); self.send_header("Content-Type", "text/plain"); self.end_headers()
        self.wfile.write(("IA de BASIC-OS lista. Modelo: %s\n" % MODEL).encode())

    def do_POST(self):
        n = int(self.headers.get("Content-Length", "0") or 0)
        raw = self.rfile.read(min(n, 4000)).decode("utf-8", "replace")
        parts = raw.split("\n", 2)
        if self.path != "/ask" or len(parts) < 3 or parts[0].strip() != "BOSIA 1":
            self.send_response(400); self.end_headers(); self.wfile.write(b"formato no valido\n"); return
        if KEY and parts[1].strip() != KEY:
            self.send_response(403); self.end_headers(); self.wfile.write(b"clave equivocada\n"); return
        q = parts[2].strip()
        ip = self.client_address[0]
        if time.time() - last.get(ip, 0) < GAP:
            self.send_response(429); self.end_headers(); self.wfile.write(b"muy seguido, espera unos segundos\n"); return
        self.send_response(200); self.send_header("Content-Type", "text/plain; charset=us-ascii"); self.end_headers()
        res = {}

        def work():
            with lock:
                try:
                    res["a"] = ask_ollama(q)
                except Exception as e:
                    res["a"] = "error del servidor de IA: %s" % e
        t = threading.Thread(target=work, daemon=True); t.start()
        while t.is_alive():
            t.join(5)
            if t.is_alive():
                try:
                    self.wfile.write(b" "); self.wfile.flush()
                except Exception:
                    return
        last[ip] = time.time()
        self.wfile.write(ascii_clean(res.get("a", "")).strip().encode("ascii") + b"\n")
        print("  P: %s\n  R: %s" % (q[:80], res.get("a", "")[:80].replace("\n", " ")), flush=True)


if __name__ == "__main__":
    print("IA de BASIC-OS en el puerto %d, modelo %s%s" % (PORT, MODEL, ", con clave" if KEY else ", SIN clave"), flush=True)
    ThreadingHTTPServer(("0.0.0.0", PORT), H).serve_forever()
