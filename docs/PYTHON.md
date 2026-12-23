# Python en BASIC-OS (0007)

**MicroPython 1.24.1** (el port de Unix) compilado con musl corre como programa de **anillo 3**, igual que BusyBox:
`/BIN/PYTHON.ELF`. Es Python 3.4 con muchas cosas de las versiones de después (f-strings, `async`/`await`...).

```
PYTHON                       Python interactivo (>>>); Ctrl+D para salir
PYTHON "HOLA.PY"             corre un programa
PYTHON "WEB.PY 10.0.2.2 8000"   con argumentos (llegan a sys.argv)
RUN3 "HD0.1:/BIN/PYTHON.ELF","-c 'print(1)'"    a mano
```

- `PYTHON "X.PY"` busca el programa en la carpeta actual y, si no está, en `/HOME/BOS` (ahí van los ejemplos
  `HOLA.PY`, `ADIVINA.PY` y `WEB.PY`).
- Funciona en la consola y en una **TERMINAL** del escritorio. En la terminal de anillo 3 el teclado escribe en
  minúsculas (Shift o Bloq Mayús para mayúsculas), así que el interactivo se usa normal. Lo que va en la línea de
  BASIC (`PYTHON "..."`) sale en MAYÚSCULAS: el nombre del archivo no importa, pero si un argumento debe ir en
  minúsculas, el programa lo baja (como `WEB.PY`).
- **Trae:** `sys`, `os` (listdir, remove, mkdir, getcwd...), `time`, `math`, `cmath`, `random`, `json`, `re`, `struct`,
  `collections`, `heapq`, `binascii`, `hashlib`, `io`, `select`, `socket` (TCP por BN, con la conexión que se queda
  abierta de la 0007, y DNS), `asyncio`, `errno`, `array`, `framebuf`, `deflate`... y los archivos con `open()`
  (rutas de Unix: `/TMP/X.TXT`, o con unidad `HD1.1:/X.TXT`).
- **No trae:** `ssl` (para HTTPS están BN y COSMOS), hilos, `ffi`. No hay ventanas desde Python todavía (desde Ruby
  sí: `docs/RUBY-WTK.md`).
- **Compilar:** `make python` (necesita `musl-gcc`, `git` y `make`; la primera vez baja MicroPython a
  `tools/python/micropython`). Sale `user/bin/PYTHON.ELF` (~660 KB), que ya va en el repo y en `/BIN` de las imágenes.
- Solo en el sistema de 64 bits (el anillo 3 no existe en el de 32).
