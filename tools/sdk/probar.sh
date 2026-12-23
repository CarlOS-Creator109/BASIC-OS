#!/bin/sh
# probar.sh - abre BASIC-OS en QEMU, con el mismo comando que usa Carlos (KVM, 2 nucleos, 4 GB, red e1000,
# sonido HDA y pantalla virtio). Uso: ./probar.sh [super-basicos.img]
# Sin KVM (maquina virtual adentro de otra, o sin permisos de /dev/kvm) quita -enable-kvm: va mas lento pero va.
IMG=${1:-super-basicos.img}
[ -f "$IMG" ] || { echo "no encuentro $IMG"; exit 1; }
KVM=-enable-kvm
[ -w /dev/kvm ] || { echo "(sin /dev/kvm: va sin KVM, mas lento)"; KVM=; }
exec qemu-system-x86_64 -machine pc $KVM -smp 2 -m 4096 \
    -drive file="$IMG",format=raw,if=ide,index=0 \
    -device e1000,netdev=n0 -netdev user,id=n0 \
    -device intel-hda -device hda-duplex -vga virtio -boot c
