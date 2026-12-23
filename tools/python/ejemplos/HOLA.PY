# HOLA.PY - Python (MicroPython) en BASIC-OS. En BASIC:  PYTHON "HOLA.PY"   (o PYTHON solo, para el interactivo)
import sys, os, time, math, json

print("Hola desde Python", sys.version.split(";")[0], "en BASIC-OS")
print("Plataforma:", sys.platform, "- implementacion:", sys.implementation.name)

print("\nLo que hay en la raiz del disco:")
for nombre in sorted(os.listdir("/"))[:10]:
    print("  ", nombre)

print("\nUn poco de matematicas:")
print("  pi =", math.pi, " raiz de 2 =", math.sqrt(2))
print("  primos menores que 50:", [n for n in range(2, 50) if all(n % d for d in range(2, int(n ** 0.5) + 1))])

datos = {"sistema": "BASIC-OS", "version": "0007", "lenguajes": ["BASIC", "Ruby", "Python", "C"]}
texto = json.dumps(datos)
print("\nJSON:", texto)
print("de vuelta:", json.loads(texto)["lenguajes"])

t0 = time.ticks_ms()
s = sum(i * i for i in range(100000))
print("\nsuma de cuadrados hasta 99999 =", s, "en", time.ticks_diff(time.ticks_ms(), t0), "ms")

# escribir y leer un archivo
with open("/TMP/PRUEBA.TXT", "w") as f:
    f.write("escrito desde Python\n")
with open("/TMP/PRUEBA.TXT") as f:
    print("\n/TMP/PRUEBA.TXT dice:", f.read().strip())
