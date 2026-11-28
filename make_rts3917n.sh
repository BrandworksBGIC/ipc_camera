#!/bin/bash
set -e

cd "$(dirname "$0")"
cd chip/rts3917/sdk/rts39xx_sdk_v5.3.1/
./launch.sh rts3917n_base_defconfig
cd out/rts3917n_base
mkdir -p build/uboot-custom/ram_init
make rtskey

cd ../../../../build_security_image/public_key
./get_hash.sh rts3917n

cd ../../sdk/rts39xx_sdk_v5.3.1/out/rts3917n_base
key_sync_files=(
    rtskey/verity_key1.pem
    target-mini/etc/keys/verity_key2.der
    host/bin/mkimage
    ../../../../fw/rootfs/rootfs_ipcrt/etc/keys/verity_key2.der
)
key_sync_state=$(sha256sum "${key_sync_files[@]}")
make secure_boot M=1

# SDK package installation can replace the public keys or mkimage wrapper.
if [ "$key_sync_state" != "$(sha256sum "${key_sync_files[@]}" 2>/dev/null)" ]; then
    echo "SDK changed public-key files; running get_hash.sh a second time."
    (
        cd ../../../../build_security_image/public_key
        ./get_hash.sh rts3917n
    )
else
    echo "Public-key files unchanged; skipping the second get_hash.sh."
fi

make
if [ "$key_sync_state" != "$(sha256sum "${key_sync_files[@]}" 2>/dev/null)" ]; then
    echo "Public-key files changed again; refusing to package firmware." >&2
    exit 1
fi

cd ../../../../fw
jmake "$@"
