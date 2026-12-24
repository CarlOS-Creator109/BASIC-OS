# La Purple Display

La pantalla de error del kernel, desde la 0008. Sustituye al `*** BASIC-OS: ERROR GRAVE ***`. Solo 64 bits: el kernel de
32 bits no atiende excepciones.

## Cuándo sale

- **Falla el kernel, un módulo de `/SYS` o un `.BIN` en ring 0**: Purple Display. No se puede seguir con seguridad.
- **Falla un programa de ring 3**: no sale. Muere ese proceso y el sistema sigue (`user_fault`).

Para verla: `CRASH 0` (división), `CRASH 6` (instrucción), `CRASH 13` (protección) o `CRASH 14` (memoria). Solo root.

## Cómo se ve

```
 ?SYSTEM ERROR
 NOT READY.

 SE USO MEMORIA QUE NO EXISTE O NO ES SUYA
 EXCEPCION 14 (#PF)   DIRECCION 00007F0000000000  (AL ESCRIBIR)

 VERSION   BASIC-OS 0008 DESARROLLO (64-BIT)
 PROGRAMA  KERNEL
 DONDE     plat_crash+0x0037
 LLAMADO DESDE
   exec_statement+0x214A
   ...

 REGISTROS
 RIP ...  RSP ...  RBP ...

 TOMALE UNA FOTO Y MANDALA CON LO QUE ESTABAS HACIENDO.
 PULSA UNA TECLA PARA REINICIAR
```

Letras blancas sobre el morado de la C64 (color 4), incluido el anillo.

- **PROGRAMA**: KERNEL, MODULO DE /SYS o el nombre del programa. Si es un programa, al lado va la dirección para `addr2line`.
- **LLAMADO DESDE** se saca mirando la pila, no recorriendo `RBP`: los primeros son buenos, pero pueden colarse restos de
  llamadas viejas.

## Cómo está hecha

| Parte | Dónde |
|---|---|
| Texto, puerto serie y espera de la tecla | `irq.c`: `exc_handler`, `panico_puts`, `panico_tecla` |
| Dejar la consola sola, sin escritorio ni capas | `vga.c`: `vga_panico` |
| Nombres de función | `perf.c`: `perf_precarga` al arrancar, `perf_panico` |
| Parar los demás núcleos | `smp.c`: `smp_panico` manda un NMI; `nmi_entry` se queda parado si `nmi_alto` vale 1 |

- No pide memoria, no toma candados y dibuja directo en el framebuffer. Con 768 MB de RAM o más tampoco lee el disco:
  `KSYMS.TXT` ya está cargado. Con menos, lo lee en ese momento, salvo que se cayera a media lectura.
- Si falla la propia pantalla, se detiene sin borrar lo que ya salió.
- El mismo texto sale por COM1 a 115200 (en QEMU, `-serial stdio`).

## Después

- En el escritorio, una ventana cuando muere un programa de ring 3: `COSMOS DEJO DE FUNCIONAR`.
- Un código QR con todo el informe.
