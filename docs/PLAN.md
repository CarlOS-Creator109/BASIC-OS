# Plan de la 0008

23 de diciembre de 2026, revisado contra el código de la 0007.

| Parte | Documento | Qué cambia |
|---|---|---|
| Sistema de archivos | [`BOSFS.md`](BOSFS.md) | BOSFS, la mejora de BFS: atributos, sumas y particiones que crecen |
| Logo | [`LOGO.md`](LOGO.md) | la B dentro de una ventana del sistema |
| Escritorio | [`98BOS.md`](98BOS.md) | tema 98BOS, fondo W98, zona horaria y textos que no se leen |
| Drivers | [`DRIVERS.md`](DRIVERS.md) | AHCI, qué escribir, qué portar y con qué licencias |
| Pantalla de error | [`PURPLE-DISPLAY.md`](PURPLE-DISPLAY.md) | el "ERROR GRAVE" ya es la Purple Display |

## Estado y orden

- [x] **Escritorio**: 98BOS, W98, zona horaria, textos y opciones redondas.
- [x] **Logo**: README, icono, escritorio, fondos y hub (ver `LOGO.md`).
- [x] **TLS**: fechas de los certificados y que solo firmen las autoridades.
- [x] **Pantalla de arranque** con el logo nuevo y el gorro de Navidad, y anillo de la pantalla por tema y por fondo.
- [x] **TLS**: si el certificado no llega a una autoridad conocida, se cancela. Excepciones con `BN "confiar servidor"`.
- [x] **Purple Display** y comando `CRASH`.
- [x] **AHCI que escriba**: `DISCO AHCI ESCRIBE`. Falta probarlo en la Vaio y la Dell.
- [x] **BOSFS en Linux**: `mkbfs --bosfs` y `make bosfs-test`, con apagones que reordenan.
- [x] **BOSFS en el kernel** (64 bits) e INSTALL. Es el de por defecto; el de 32 bits solo lo lee.
- [x] **Atributos en uso**: `ATTR`, `FIND`, PKG, ARCHIVOS y `CP`.

Pendiente después de la release (23 de diciembre de 2026):

- [ ] Probar en la Vaio y la Dell: AHCI, BOSFS y la Purple Display.
- [ ] Probar páginas reales por HTTPS (abajo).
- [x] BOSFS por defecto. Los discos BFS siguen funcionando igual.

## Red y navegador (después)

- **Probar en internet** `expired.badssl.com`, `wrong.host.badssl.com` y `self-signed.badssl.com`: las tres deben
  fallar. Si el servidor no habla TLS 1.3 fallará por eso y no cuenta. Y las páginas de siempre deben seguir abriendo: si
  una da "no llega a ninguna autoridad conocida", probablemente falta su raíz en `ROOTS.DER`.
- **Lista fija de páginas** para cada versión: `example.com`, `info.cern.ch`, Wikipedia, `lite.duckduckgo.com` y el
  repo de BASIC-OS. Se compara con NetSurf en Linux: si allá también se ve mal, no es culpa de BOS.
- **Varias conexiones a la vez** en anillo 3: la 0007 ya deja una abierta. Después, TLS en esos sockets.
- **C++, hilos y `mmap`** abren la puerta a motores más modernos.
- **WireGuard** en C (por ejemplo a partir de `wireguard-lwip`, BSD) en vez de Tailscale, que necesita portar Go.
  Mientras tanto, la Dell con Tailscale puede hacer de puente anunciando la IP de BOS.

## 32 bits por su lado (idea para la 0009)

Separar `super64` y `super32`, para PCs de los 90. Probado en QEMU: compilado con `-march=i486`, el de 32 bits llega al
escritorio en un 486 con 32 MB (con 16 MB, solo BASIC).

- Compilar para i486 y bajar las direcciones altas de memoria: la tienda carga en 144 MB y el diario está cerca de 192 MB.
- Un kernel de 32 bits más grande, con BOSFS completo.
- Drivers de la época (Sound Blaster, red ISA) y video sin VESA.
- Su tienda: el mismo hub con una carpeta `store32/`.

## Licencias y releases

- **Cada release con su código**: que la etiqueta y `main` lleven lo mismo que la imagen repartida.
- Meter `LICENSES.TXT` en `/SYS` y un comando `LICENSE`: quien solo tiene la imagen también debe ver los créditos.
- Decidir lo que `LICENSES.md` deja pendiente: unificar en GPL-2.0-or-later los archivos propios que dicen GPL-3.0.
- En la ficha de los paquetes (`BIN_META`), sumar `Licencia:` y `Codigo:` junto a `Dependences:`.
