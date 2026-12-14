// Partition table configuration for RTS3917 firmware builds
const fs = require('fs');

/**
 * Get partition table for RTS3917N chip with encryption and signing
 * @param {string} chipName - The chip name (rts3917n or rts3918n)
 * @returns {Object} UpdatePackage partitions configuration
 */
function getEncryptSignedTable(chipName) {
    const partitions = UpdatePackage.NewPartitions(256, 64 * 1024);

    partitions.addPartition(`../build_security_image/${chipName}/release/fip.bin`, "uboot", 0, 5, 1);
    partitions.addPartition(``, "bootdtb", 0, 1, 2);
    partitions.addPartition(`../build_security_image/${chipName}/release/linux.crypted.itb`, "kernel", 1, 49, 3);
    partitions.addPartition(`../build_security_image/${chipName}/release/rootfs.squashfs.signed.crypted`, "rootfs", 1, 25, 4);
    partitions.addPartition(`../build_security_image/${chipName}/release/app.bin.signed.crypted`, "app", 2, 170, 5);
    partitions.addPartition("", "config", -1, 6, 6);

    return partitions;
}

function getSignedTable(chipName) {
    const partitions = UpdatePackage.NewPartitions(256, 64 * 1024);

    partitions.addPartition(`../build_security_image/${chipName}/release/fip.bin`, "uboot", 0, 5, 1);
    partitions.addPartition(``, "bootdtb", 0, 1, 2);
    partitions.addPartition(`../build_security_image/${chipName}/release/linux.itb`, "kernel", 1, 49, 3);
    partitions.addPartition(`../build_security_image/${chipName}/release/rootfs.squashfs.signed`, "rootfs", 1, 25, 4);
    partitions.addPartition(`../build_security_image/${chipName}/release/app.bin.signed`, "app", 2, 170, 5);
    partitions.addPartition("", "config", -1, 6, 6);

    return partitions;
}



/**
 * Create firmware package with the specified chip configuration
 * @param {string} chipName - The chip name
 * @param {string} version - The firmware version
 * @param {string} outputDir - Output directory for the package
 * @param {string} firmwarePlatform - Directory containing the signed partition images
 */
function createFirmwarePackage(chipName, version, outputDir, firmwarePlatform = chipName) {
    const partitions = getSignedTable(firmwarePlatform);

    // Create package with the selected partition table
    const pkg = partitions.newPackage(chipName, outputDir, "./sign_update_pkg.sh", "ipc_upgrade_key", "ippa");

    pkg.flash(version);
    pkg.ota();

    // JMake logs OTA failures without throwing an error.
    const otaFile = `${outputDir}/${chipName}all.ippa`;
    if (!fs.existsSync(otaFile) || fs.statSync(otaFile).size === 0) {
        throw new Error(`Failed to create OTA package: ${otaFile}`);
    }

    console.log(`Firmware package created: ${outputDir}`);
    return pkg;
}

// Export functions for use in build.js
if (typeof module !== 'undefined' && module.exports) {
    module.exports = {
        getEncryptSignedTable,
        createFirmwarePackage
    };
}