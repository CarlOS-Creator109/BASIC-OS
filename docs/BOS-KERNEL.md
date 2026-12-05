# BOS Kernel y BOS

Desde el ring 3 se pueden armar dos sistemas con el mismo codigo:

| | **BOS** (el de siempre) | **BOS Kernel** |
|---|---|---|
| Imagen | `make super` -> `super-basicos.img` | `make boskernel` -> `bos-kernel.img` (64 MB, disperso: ~3 MB reales) |
| Kernel | con el BASIC de ring 0 dentro (157 KB) | sin BASIC (126 KB): `nobasic.c` en lugar de `basic.c` y `store.c` |
| Al arrancar | `READY.` del BASIC de ring 0 (NPA 2) | lanza **init en ring 3**, como Linux |
| Escritorio, DOOM, COSMOS, PKG de ring 0... | si | no (solo `BN.APP` en /SYS, para la red de `pkg`) |
| /BIN (BUSYBOX, SH, SUDO, PKG, BASIC3...) | si | si |

## El init del BOS Kernel

1. Si existe `HD0.1:/ETC/INIT`, su primera linea: ruta y argumentos (p. ej. `HD0.1:/BIN/BUSYBOX.ELF sh`).
2. Si no, `HD0.1:/BIN/BASIC3.ELF`: el mismo BASIC, pero en ring 3 (usuario bos). `SUDO` da un BASIC de root;
   `RUN3 "/BIN/BUSYBOX.ELF","SH"` una shell de Unix; `KEYB` cambia el teclado.
3. Si no, `HD0.1:/BIN/BUSYBOX.ELF sh`.

Si init termina (`EXIT`), el kernel lo vuelve a lanzar. `NPA` muestra el kernel (1), init (su hijo) y lo demas;
BASIC y ESCRITORIO salen como "NO EN EL BOS KERNEL".

## Como se arma

`kernel.c` se compila con `-DBOS_MINI` (en `build-mini/`, sin tocar los .o del BOS completo): en vez del bucle de
BASIC llama a `mini_init_loop()` (nobasic.c). `user.c` cambia el padre de init a 1 y lo que dice `uname`.
