# ISO live de BASIC-OS

`make live` arma `basicos-live.iso` (unos 160 MB): el sistema, DOOM, COSMOS, la red (BN, iPXE de reserva y las raices
de TLS) e INSTALL. Todo lo demas se baja con PKG. Cabe de sobra en un CD de 700 MB.

    make live HUB_URL=https://basic-os.onrender.com HUB_KEY=$(cat ~/BASIC-OS/hub.key)
    qemu-system-x86_64 -cdrom basicos-live.iso -m 1024 -nic user,model=e1000

En los releases de GitHub va comprimida (`basic-os-VERSION-live.iso.xz`, unos 2.5 MB): `xz -d` antes de grabarla o de
usarla con Ventoy.

Necesita `xorriso` (Arch: `sudo pacman -S libisoburn`). `LIVE_MB=256` cambia el tamano del disco del sistema (lo que
quede libre es para lo que bajes con PKG mientras corre).

## Como arranca

* La ISO usa la **emulacion de disco duro** de El Torito: la BIOS presenta la imagen del CD (`BASICOS.IMG`, el mismo
  formato que `basic-os-bfs.img`) como la unidad 0x80. El MBR, stage2 y el kernel arrancan igual que desde un USB.
* El kernel le pregunta a la BIOS (INT 13h AX=4B01h) si la unidad de arranque es emulada. Si lo es, copia el disco
  **entero a RAM** (`blk_live` en blk.c) y desde entonces HD0 se lee y escribe en memoria. La copia va directo por el
  driver ATAPI del kernel (en QEMU, menos de 15 s aun sin KVM); si no hay lectora IDE (SATA en AHCI), por la BIOS.
* Se puede guardar (SAVE, KEYB, PKG, carpetas), pero **nada se queda al apagar**. Al arrancar lo avisa:
  `LIVE: EL SISTEMA CORRE EN RAM`.
* `INSTALL` pasa el sistema a un disco de verdad. En modo live no ofrece la copia en RAM como destino (se perderia).
* `K->blk(nombre, 3, ...)` suma la bandera 4: "esta unidad es la copia en RAM de la ISO live".

## RAM

La imagen va entera a RAM: con `LIVE_MB=160` hacen falta unos 160 MB para el disco mas lo que use el sistema.
Con 512 MB o mas va bien.
