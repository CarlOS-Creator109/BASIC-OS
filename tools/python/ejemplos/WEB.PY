# WEB.PY - pide una pagina por HTTP con socket (la conexion la lleva BN). En BASIC:
#   PYTHON "WEB.PY example.com"        o con IP y puerto:  PYTHON "WEB.PY 10.0.2.2 8000"
import sys, socket
host = sys.argv[1].lower() if len(sys.argv) > 1 else "example.com"
puerto = int(sys.argv[2]) if len(sys.argv) > 2 else 80
ip = socket.getaddrinfo(host, puerto)[0][-1]
print("Conectando a", host, "puerto", puerto)
s = socket.socket()
s.connect(ip)
s.write(b"GET / HTTP/1.0\r\nHost: " + host.encode() + b"\r\nConnection: close\r\n\r\n")
datos = b""
while True:
    trozo = s.read(4096)
    if not trozo:
        break
    datos += trozo
s.close()
cab, _, cuerpo = datos.partition(b"\r\n\r\n")
print(cab.decode().split("\r\n")[0])
print(len(cuerpo), "bytes de pagina")
print(cuerpo[:300].decode("utf-8", "ignore"))
