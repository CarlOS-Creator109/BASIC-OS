# Rendimiento: medir y optimizar BASIC-OS

La regla: **nada se optimiza sin medirlo antes y después.** Para eso están estas herramientas (todas en el BASIC del
kernel de 64 bits; el de 32 bits va al límite de sectores y no las trae).

## Herramientas

| Comando | Qué hace |
|---|---|
| `PERFIL ON` | Empieza a muestrear: cada tic del reloj (1000 por segundo y por núcleo) se anota dónde estaba la CPU. |
| `PERFIL [n]` | Para y muestra las `n` funciones (de serie 20) donde más tiempo se fue, más el tiempo dentro de la BIOS, en programas de ring 3 y en cada programa con bancos (C64, DOOM...). |
| `MEDIR ["archivo"]` | Pruebas fijas: el disco (el mismo archivo en frío y otra vez, comparando que los datos sean iguales), la memoria (128 MB copiados) y el BASIC (un `FOR` de 100000 vueltas; usa las variables Y y Z). Sin archivo, busca `DOOM1.WAD` o `BZIMAGE`. |
| `CACHE` | Estado de la caché de disco. `CACHE VACIAR`, `CACHE OFF`, `CACHE ON`. |
| `TIMER` | Función del BASIC: milisegundos desde el arranque (`T=TIMER: ... : PRINT TIMER-T`). |

Los nombres de las funciones de `PERFIL` salen de `KSYMS.TXT`, que arma `tools/ksyms.py` al compilar (kernel + módulos
de `/SYS` en su ranura) y va a la raíz de la partición. Sin ese archivo salen direcciones. El tiempo dentro de la BIOS
no lo ve el reloj (la BIOS lo apaga), así que `irq_bios_leave()` lo anota aparte.

## Línea base (QEMU sin KVM, 1 GB, antes de optimizar)

Son números de emulación pura: sirven para comparar entre sí, no para comparar con hardware real. En la Vaio con KVM
todo va mucho más rápido; lo que importa es la proporción.

| Prueba | Antes | Con caché de disco |
|---|---|---|
| Disco, DOOM1.WAD (4 MB), primera vez | 430 ms (≈ 9,5 MB/s) | 446 ms (igual: la primera siempre va al disco) |
| Disco, la misma otra vez | 433 ms | **2-5 ms (≈ 90 veces más rápido)** |
| Memoria (128 MB) | ≈ 200 MB/s | igual |
| BASIC, `FOR` de 100000 vueltas | ≈ 870 ms | igual (es lo siguiente) |

## Qué se hizo

1. **Caché de bloques** (`blk.c`): un banco de RAM de 32 MB, líneas de 4 KB, asociativa de 4 vías; sale la menos
   usada. Las escrituras van al disco al momento y actualizan las líneas que pisan (si una escritura falla, se vacía
   entera). Solo para discos fijos por BIOS (HD*) con sectores de 512: los USB, CD y disquetes se pueden cambiar sin
   avisar. Se enciende sola si hay 12 bancos o más (~400 MB de RAM).

## Qué sigue (de más a menos impacto)

1. **Tokenizar el BASIC.** Hoy cada sentencia se busca comparando el texto con hasta 137 palabras clave (`kw()`), y
   `GOTO` recorre el programa desde el principio. En el perfil de `MEDIR`, `kw`, `exec_statement` y `skip_ws` se llevan
   la mayor parte del tiempo del BASIC.
2. **Driver de disco propio (IDE y AHCI con DMA).** Cada lectura por la BIOS baja a modo real, reprograma el PIC y el
   PIT, pasa por un búfer de 64 KB y para a todos los núcleos (el candado del kernel). La caché lo esconde para lo que se
   repite; la primera lectura sigue igual de lenta.
3. **Candados por subsistema** en vez del candado grande, cuando el disco ya no dependa de la BIOS.
4. **`-O2` en los caminos calientes** que hoy van con `-Os` para caber.
