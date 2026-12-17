#!/usr/bin/env python3
"""qemutest.py - arranca una imagen de BASIC-OS en QEMU, teclea solo y saca capturas. GPL-2.0-or-later.

Sirve para probar cambios sin estar delante: QEMU sin ventana, el teclado por QMP (send-key) y la pantalla
por screendump. Es lo que use para comprobar el anillo 3, el cambio de consola y los graficos.

    import sys; sys.path.insert(0, "tools")
    from qemutest import Q
    q = Q("basic-os-bfs.img")
    q.wait_ready()                       # espera al READY. y pone el teclado en US
    q.type('RING 3\n'); time.sleep(4)    # abre el BASIC de anillo 3
    q.type('PLOT 10,10,1\n')
    q.key('f1')                          # F1 / F2: cambiar de consola
    q.shot("/tmp/pantalla.ppm")          # deja tambien el .png si hay ImageMagick
    q.kill()

Hace falta: qemu-system-x86_64 y, para el .png, 'convert' (imagemagick).
El mapa de teclas de aqui es US, por eso wait_ready() hace KEYB US en el sistema."""
import json, os, socket, subprocess, sys, time

SOCK = "/tmp/qmp.sock"

# scancodes set 1 -> nombres de QEMU (lo que acepta send-key)
KEY = {' ':'spc','\n':'ret','.':'dot',',':'comma','-':'minus','=':'equal',';':'semicolon',
       '/':'slash','\\':'backslash',"'":'apostrophe','[':'bracket_left',']':'bracket_right'}
def keys(s):
    out=[]
    for ch in s:
        if ch in KEY: out.append([KEY[ch]])
        elif ch.isdigit(): out.append([ch])
        elif ch.isalpha(): out.append([ch.lower()])
        elif ch=='"': out.append(['shift','apostrophe'])
        elif ch=='(': out.append(['shift','9'])
        elif ch==')': out.append(['shift','0'])
        elif ch=='*': out.append(['shift','8'])
        elif ch=='+': out.append(['shift','equal'])
        elif ch==':': out.append(['shift','semicolon'])
        elif ch=='?': out.append(['shift','slash'])
        elif ch=='$': out.append(['shift','4'])
        else: out.append(['spc'])
    return out

class Q:
    def __init__(self, img, mem="512", extra=None):
        if os.path.exists(SOCK): os.unlink(SOCK)
        cmd = ["qemu-system-x86_64"] + (["-drive","format=raw,file="+img] if img else []) + ["-m",mem,
               "-display","none","-qmp","unix:%s,server,nowait"%SOCK,"-no-reboot"]
        if extra: cmd += extra
        self.p = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        for _ in range(100):
            try:
                self.s = socket.socket(socket.AF_UNIX); self.s.connect(SOCK); break
            except OSError: time.sleep(0.1)
        else: raise SystemExit("no se pudo conectar al QMP: " + self.p.stderr.read().decode()[-500:])
        self.f = self.s.makefile("rw")
        self.f.readline()
        self.cmd("qmp_capabilities")
    def cmd(self, ex, **args):
        m = {"execute": ex}
        if args: m["arguments"] = args
        self.f.write(json.dumps(m)+"\n"); self.f.flush()
        while True:
            r = json.loads(self.f.readline())
            if "return" in r or "error" in r: return r
    def wait_ready(self, secs=20):
        """espera al READY. del arranque y deja el teclado en US (asi vale el mapa de aqui)"""
        time.sleep(secs)
        self.key('ret'); time.sleep(0.5)
        for _ in range(3):
            self.type("KEYB US\n", delay=0.08); time.sleep(1.0)
            self.shot("/tmp/_rdy.ppm")
            txt = open("/tmp/_rdy.ppm","rb").read()
            if txt: return
    def us(self): self.wait_ready()
    def type(self, text, delay=0.04):
        for k in keys(text):
            self.cmd("send-key", keys=[{"type":"qcode","data":x} for x in k])
            time.sleep(delay)
    def key(self, *names, delay=0.15):
        self.cmd("send-key", keys=[{"type":"qcode","data":n} for n in names]); time.sleep(delay)
    def shot(self, path):
        self.cmd("screendump", filename=path)
        for _ in range(60):
            if os.path.exists(path) and os.path.getsize(path) > 1000: break
            time.sleep(0.1)
        subprocess.run(["convert",path,path.replace(".ppm",".png")],capture_output=True)
        return path.replace(".ppm",".png")
    def kill(self):
        try: self.cmd("quit")
        except Exception: pass
        try: self.p.wait(5)
        except Exception: self.p.kill()
