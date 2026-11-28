const path = require('path');

// Build and package the RTL8733BU Wi-Fi/Bluetooth combo module.
const rtl8733bu = createTarget('rtl8733bu');
rtl8733bu.setTargetType('void');

const wifiDriverDir = path.resolve(
    '.',
    'rtl8733BU_WiFi_linux_v5.15.12-264-gdd9219782.20250922_COEX20241204-390f'
);
const bluetoothDriverDir = path.resolve('.', 'bluetooth_usb_driver');
const firmwareDir = path.resolve('.', 'rtkbt-firmware/lib/firmware');

const kernelDir = config.get('kernelDir');
const chipArch = config.get('compiler.chipArch');
const hostPrefix = config.get('compiler.prefix');

// Keep the vendor low-memory profile while retaining USB aggregation. Without
// aggregation, weak links generate enough USB traffic/interrupts to starve
// media threads.
let makeResult = shell.run(
    `cd ${wifiDriverDir}; make ARCH=${chipArch} KSRC=${kernelDir} CROSS_COMPILE=${hostPrefix} INSTALL_MOD_STRIP=1 USER_EXTRA_CFLAGS='-DCONFIG_IOCTL_CFG80211 -DRTW_USE_CFG80211_STA_EVENT -DCONFIG_LITTLE_ENDIAN -DCONFIG_MINIMAL_MEMORY_USAGE -DCONFIG_USB_TX_AGGREGATION -DCONFIG_USB_RX_AGGREGATION'`
);

if (!makeResult) {
    console.error('rtl8733bu Wi-Fi driver build failed:', makeResult);
    process.exit(1);
}

console.log('rtl8733bu Wi-Fi driver build successful');
rtl8733bu.addInstallFiles('drivers', `${wifiDriverDir}/8733bu.ko`);

makeResult = shell.run(
    `cd ${bluetoothDriverDir}; make ARCH=${chipArch} KDIR=${kernelDir} CROSS_COMPILE=${hostPrefix}`
);

if (!makeResult) {
    console.error('rtl8733bu Bluetooth driver build failed:', makeResult);
    process.exit(1);
}

console.log('rtl8733bu Bluetooth driver build successful');
rtl8733bu.addInstallFiles('drivers', `${bluetoothDriverDir}/rtk_btusb.ko`);
rtl8733bu.addInstallFiles('firmware', `${firmwareDir}/rtl8733bu_*`);
