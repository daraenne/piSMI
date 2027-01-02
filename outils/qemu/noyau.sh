#!/bin/bash
# Télécharge et compile le noyau arm64 de la VM dans outils/qemu/noyau/ (ignoré par git).
# Ce noyau n'est jamais installé sur l'hôte. Paquets nécessaires (Debian) :
#   qemu-system-arm gcc-aarch64-linux-gnu flex bison bc cpio xz-utils curl
set -euo pipefail
version=7.3.11
sha256=8113b22d40f3b971283e134e5c666b3ad7f3874d9c1e9bbc0356ca3ff6cfc65e
ici=$(cd "$(dirname "$0")" && pwd); d="$ici/noyau"; src="$d/linux-$version"
for p in aarch64-linux-gnu-gcc flex bison bc cpio xz curl; do
	command -v $p > /dev/null || { echo "Il manque la commande $p (voir l'en-tête de $0)"; exit 1; }
done
mkdir -p "$d/build"
if [ ! -f "$src/.complet" ]; then
	a="$d/linux-$version.tar.xz"
	curl -fL -o "$a" "https://cdn.kernel.org/pub/linux/kernel/v${version%%.*}.x/linux-$version.tar.xz"
	echo "$sha256  $a" | sha256sum -c -
	tar xf "$a" -C "$d" --exclude='*/tools/testing' --exclude='*/Documentation/translations'
	rm "$a"; touch "$src/.complet"
fi
m=(make -C "$src" ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- O="$d/build")
"${m[@]}" KCONFIG_ALLCONFIG="$ici/noyau.config" allnoconfig
"${m[@]}" -j"${TACHES:-$(nproc)}" Image modules_prepare broadcom/bcm2711-rpi-4-b.dtb
echo "Noyau prêt : $d/build"
