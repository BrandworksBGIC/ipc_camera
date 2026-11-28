#!/bin/sh


source /etc/profile

ulimit -s 256

echo 1 >/proc/sys/vm/overcommit_memory
# Keep dirty data bounded on this low-memory device, while avoiding a
# writeback wake-up every 500 ms during continuous recording.
echo 1048576 >/proc/sys/vm/dirty_background_bytes
echo 3145728 >/proc/sys/vm/dirty_bytes
echo 100 >/proc/sys/vm/dirty_writeback_centisecs
echo 300 >/proc/sys/vm/dirty_expire_centisecs
echo 200 >/proc/sys/vm/vfs_cache_pressure
echo 1 >/proc/sys/kernel/panic_on_oops


# Keep direct compaction available for CMA/video buffers, but stop the
# background kcompactd work that can steal CPU from streaming workloads.
if [ -w /proc/sys/vm/compaction_proactiveness ]; then
    echo 0 >/proc/sys/vm/compaction_proactiveness
fi

# Do not put zswap in front of zram: that compresses the same page twice and
# creates large system-CPU spikes under memory pressure.
if [ -w /sys/module/zswap/parameters/enabled ]; then
    echo 0 >/sys/module/zswap/parameters/enabled
fi

echo 20 >/proc/sys/vm/swappiness
if [ -w /proc/sys/vm/page-cluster ]; then
    echo 0 >/proc/sys/vm/page-cluster
fi
if [ -w /sys/block/zram0/disksize ]; then
    # LZO-RLE trades a little compression ratio for much lower CPU latency
    # than ZSTD on this single-core, low-memory IPC platform.
    if grep -q "lzo-rle" /sys/block/zram0/comp_algorithm; then
        echo lzo-rle >/sys/block/zram0/comp_algorithm
    fi
    echo 15728640 >/sys/block/zram0/disksize
    mkswap /dev/zram0
    swapon /dev/zram0
fi


#drivers insmod
insmod /app/drivers/ipc-gpio.ko
insmod /app/drivers/m433_driver.ko

#/app/rt/load.sh

otp_mfg --ipc_verify
if [ $? -ne 0 ]; then
    echo start write otp
    otp_mfg --ipc_write
    otp_mfg --ipc_lock

    otp_mfg --ipc_verify
    if [ $? -ne 0 ]; then
        echo "OTP verification failed, aborting..."
    fi
    reboot -f
fi


otp_mfg -r --pg --loglv=3

sleep 3

echo 0 >/proc/sys/kernel/printk

dmsetup info -c

if [ -d /app/firmware ] && [ ! -e /tmp/firmware ] && [ ! -L /tmp/firmware ]; then
    ln -s /app/firmware/ /tmp/firmware
fi

cp /app/bin/daemon /tmp/
chmod +x /tmp/daemon
/tmp/daemon @ipc

