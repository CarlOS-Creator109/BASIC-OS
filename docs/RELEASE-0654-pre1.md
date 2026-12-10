# BASIC-OS 0654 — Pre-Release 1

**C64-UnixLike:** arranca como una Commodore (`READY.`, BASIC, colores del C64) y por dentro tiene procesos, pipes, shell y permisos como un Unix.

Esta es una **pre-release**: es para probar. Si algo falla, abre un issue con lo que hiciste, en qué máquina (o QEMU) y una foto de la pantalla.

## Qué bajar

| Archivo | Qué es |
|---|---|
| `basic-os-0654-pre1-super.img.xz` | **El BOS completo** (descomprimido: 1 GB). Menú de arranque con la versión de 64 y la de 32 bits, escritorio, DOOM, COSMOS, red, BASHTERM (Linux). Es el que hay que probar. |
| `basic-os-0654-pre1-bos-kernel.img.xz` | **BOS Kernel**: el kernel solo, sin el BASIC dentro; arranca `init` en ring 3 (BASIC3, shell, PKG...). |
| `basic-os-0654-pre1-disquete-64.img` / `-32.img` | Los disquetes de 1.44 MB (el de 32 bits corre en v86, en el navegador). |
| `SHA256SUMS` | Sumas para comprobar las descargas. |

```
xz -d basic-os-0654-pre1-super.img.xz
qemu-system-x86_64 -drive format=raw,file=basic-os-0654-pre1-super.img -m 512 -nic user,model=e1000
```

En una PC de verdad (BIOS legacy / CSM): `sudo dd if=basic-os-0654-pre1-super.img of=/dev/sdX bs=4M conv=fsync` (**borra la USB**).

## Lo nuevo en la 0654

- **Ruby en PKG:** el metapaquete `RUBY` trae mruby 3.3 + IRB + el módulo `BOS` (la kapi en Ruby). En BASIC: `IRB` y `RUBY "PROG.RB"`.
- **PKG:** paquetes comprimidos `.PKG` (tar.gz; MPLAY baja de 6.7 a 2.5 MB), dependencias y metapaquetes dentro del propio `.BIN`, y caché en `/.CACHEPKG` que se vacía al arrancar.
- **Audio por procesos (IPA)** y el gestor **MEZCLA**: cada programa con su volumen; abrir DOOM ya no calla a MPLAY.
- **Ventanas:** el foco sigue al ratón, un clic sube la ventana, y las ventanas reciben teclas crudas (pulsar y soltar).
- **DOOM y COSMOS** como ELF con memoria dinámica.
- **BASHTERM** arranca Linux también desde el escritorio, y antes de saltar apaga el DMA de sonido, USB y red.
- **Red (BN):** certificados ECDSA P-384 (116 de 120 raíces de Mozilla) y hasta 4 reintentos si el servidor falla o no contesta. COSMOS y NetSurf muestran el avance de las descargas.
- **EEGS:** los mensajes secretos de la pantalla de la B (`EEGS LISTA` los escribe).
- De la bitácora de Nomura: MPLAY ya no corta los nombres largos, el audio ya no se muere al abrir DOOM, y ya no existe el camino de COSMOS que reiniciaba la máquina al bajar un OGG.

Lista completa: [`docs/NOVEDADES.md`](NOVEDADES.md). Kapi: versión 17 ([`KAPI.md`](../KAPI.md)).

## Lo que se sabe que falta

- IRB y RUBY corren en la consola de BASIC, no en la TERMINAL del escritorio, y un bucle infinito de Ruby no se corta con ESC.
- BASHTERM desde el escritorio está probado en QEMU; en hardware real falta confirmarlo.
- Desde BOS, PKG sube paquetes de hasta 2 MB (los más grandes se publican desde Linux con `git push` o `tools/hubsync.sh`).
- Sin Wi-Fi ni USB 3 (xHCI): la red es por cable (e1000) y el USB nativo es EHCI.
