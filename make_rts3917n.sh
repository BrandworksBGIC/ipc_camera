#!/bin/bash
set -e

cd "$(dirname "$0")"
mkdir -p chip/rts3917/fw/build
exec 9>chip/rts3917/fw/build/.rts3917n-build.lock
if ! flock -n 9; then
    echo "Another RTS3917N firmware build is using this workspace." >&2
    exit 1
fi

platform=rts3917n
if [ "${RTS3917N_NO_UART:-0}" = 1 ]; then
    platform=rts3917n_no_uart
fi

cd chip/rts3917/sdk/rts39xx_sdk_v5.3.1/
./launch.sh rts3917n_base_defconfig "${platform}_base"
cd "out/${platform}_base"
if [ "$platform" = rts3917n_no_uart ]; then
    ../../buildroot-dist/utils/config --file .config \
        --set-str TARGET_UBOOT_CONFIG_FRAGMENT_FILES "\$(BR2_EXTERNAL)/board/rts3917/uboot_3917n_no_uart.config" \
        --set-str LINUX_KERNEL_CONFIG_FRAGMENT_FILES "\$(BR2_EXTERNAL)/board/rts3917/linux_3917n_no_uart.config" \
        --set-str LINUX_KERNEL_INTREE_DTS_NAME realtek/rts3917n_evb_ipc_16m_no_uart
    make olddefconfig
fi

mkdir -p build/uboot-custom/ram_init
make rtskey

cd ../../../../build_security_image/public_key
./get_hash.sh "$platform"

cd "../../sdk/rts39xx_sdk_v5.3.1/out/${platform}_base"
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
        ./get_hash.sh "$platform"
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
