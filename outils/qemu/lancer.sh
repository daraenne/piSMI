#!/bin/bash
# Compile le module pour arm64 et l'essaie dans une VM QEMU raspi4b (jamais sur l'hôte).
# Usage : outils/qemu/lancer.sh   (compile d'abord le noyau de la VM s'il manque, voir noyau.sh)
#         KBUILD=<dossier> pour utiliser un autre noyau arm64 déjà compilé
# Le SMI n'est pas émulé par QEMU : seule l'interface avec le noyau est testée.
set -euo pipefail
ici=$(cd "$(dirname "$0")" && pwd); racine=$(cd "$ici/../.." && pwd)
if [ -z "${KBUILD:-}" ]; then
	KBUILD="$ici/noyau/build"
	# « make clean » à la racine du projet efface aussi des fichiers de ce dossier : on complète si besoin
	[ -f "$KBUILD/arch/arm64/boot/Image" ] && [ -f "$KBUILD/arch/arm64/boot/dts/broadcom/bcm2711-rpi-4-b.dtb" ] \
		&& [ -f "$KBUILD/scripts/module.lds" ] || "$ici/noyau.sh"
fi
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
mkdir -p "$t/mod/bin" "$t/racine"
cp -r "$racine/src" "$racine/inc" "$racine/Makefile" "$t/mod/"
make -C "$KBUILD" M="$t/mod" ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- KBUILD_MODPOST_WARN=1 modules
# Le noyau standard n'a pas de nœud SMI : on l'ajoute, tel qu'il est dans celui de Raspberry Pi
dtc="$KBUILD/scripts/dtc/dtc"
"$dtc" -q -I dtb -O dts "$KBUILD/arch/arm64/boot/dts/broadcom/bcm2711-rpi-4-b.dtb" > "$t/pi.dts"
cat >> "$t/pi.dts" <<'FIN'
/ { soc { smi@7e600000 { compatible = "brcm,bcm2835-smi"; reg = <0x7e600000 0x100>;
	dmas = <&{/soc/dma-controller@7e007000} 4>; dma-names = "rx-tx"; status = "disabled"; }; }; };
FIN
"$dtc" -q -I dts -O dtb "$t/pi.dts" > "$t/pi.dtb"
aarch64-linux-gnu-gcc -static -O1 -Wall "$ici/init.c" -o "$t/racine/init"
cp "$t/mod/bin/KpiSMI.ko" "$t/racine/"
(cd "$t/racine" && find . | cpio -o -H newc --quiet) > "$t/initrd"
qemu-system-aarch64 -M raspi4b -kernel "$KBUILD/arch/arm64/boot/Image" \
	-dtb "$t/pi.dtb" -initrd "$t/initrd" \
	-append "console=ttyAMA1,115200 keep_bootcon earlycon=pl011,mmio32,0xfe201000 loglevel=${LOGLEVEL:-5} printk.devkmsg=on" \
	-d unimp -D "$t/unimp" -display none -no-reboot -monitor none -serial "file:$t/sortie" < /dev/null &
vm=$!
for _ in $(seq "${DELAI:-90}"); do
	grep -qE 'FIN DES TESTS|Kernel panic' "$t/sortie" 2>/dev/null && break
	kill -0 $vm 2>/dev/null || break
	sleep 1
done
kill $vm 2>/dev/null || true; wait $vm 2>/dev/null || true
cat "$t/sortie"
echo "Accès aux registres SMI, non émulés par QEMU : $(grep -c -i smi "$t/unimp" || true)"
grep -q 'FIN DES TESTS' "$t/sortie" || { echo "ECHEC : la VM n'est pas allée au bout"; exit 1; }
! grep -qE 'TEST ECHEC|ne se termine pas|BUG:|WARNING:|Oops' "$t/sortie"
