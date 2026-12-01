git.cloneTag('https://git.w1.fi/hostap.git', 'hostap_2_11', "src")



const path = require('path');
const fs = require('fs');



const hostap = createTarget('hostap', "../libnl", "../wolfssl");

const baseDir = 'src';
const libnlDir = path.resolve('.', '../libnl');


const curArch = config.get('arch') || 'arm';
const toolchainPrefix = config.get('compiler.host');
const buildConfig = [curArch, config.get('compiler.path'), config.get('compiler.prefix'), toolchainPrefix].join(':');

// Check configuration file
let perArch = '';
const configFile = '.config';
if (fs.existsSync(configFile)) {
    perArch = fs.readFileSync(configFile, 'utf8').trim();
}

// hostap configuration content
const hostapConfig = `CONFIG_LIBNL32=y
CONFIG_DRIVER_NL80211=y
CONFIG_TLS=wolfssl
CONFIG_INTERNAL_LIBTOMMATH=y
CONFIG_WEP=n
CONFIG_AP=y
CONFIG_IEEE80211R=y
CONFIG_IEEE80211W=y
CONFIG_NO_CONFIG_WRITE=y
CONFIG_CTRL_IFACE=y
CONFIG_SAE=y
CONFIG_P2P=y

CONFIG_NO_STDOUT_DEBUG=y
CONFIG_NO_WPA_MSG=y
CONFIG_NO_HOSTAPD_LOGGER=y
`;

// Build command arguments
const buildArgs = `cd ${baseDir}/wpa_supplicant; make all -j 4`;

// If architecture or toolchain changes, clean and reconfigure
if (perArch !== buildConfig || config.get('rebuild')) {
    
    if (perArch.length > 0) {
        console.log('Build configuration changed, cleaning previous build');
        const cleanResult = shell.run(`cd ${baseDir}/wpa_supplicant; make distclean`);
        if (!cleanResult) {
            console.warn('Clean failed:', cleanResult.stderr);
        }
    }
    
    // Write wpa_supplicant configuration file
    const wpaConfigPath = path.join(baseDir, 'wpa_supplicant', '.config');
    fs.writeFileSync(wpaConfigPath, hostapConfig, 'utf8');
    
    // Add OpenSSL path
    const sslBaseDir =  path.resolve('../wolfssl/install/');
    const additionalConfig = `CC=${toolchainPrefix}-gcc\nCFLAGS += -I${sslBaseDir}/include/ -ffunction-sections -fdata-sections \nLIBS +=  -Wl,--gc-sections  -L${sslBaseDir}/lib -lpthread -L${libnlDir}/install/lib\nLIBNL_INC=${libnlDir}/install/include/libnl3\n`;
    fs.appendFileSync(wpaConfigPath, additionalConfig, 'utf8');

    
    // Execute build
    console.log('Building hostap wpa_supplicant');
    const buildResult = shell.run(buildArgs);
    if (!buildResult) {
        console.error('Build failed:', buildResult.stderr);
        process.exit(1);
    }
    
    
    fs.writeFileSync(configFile, buildConfig, 'utf8');
} else {
    console.log('Configuration unchanged, skipping rebuild');
}

// Set target type (hostap is built via make, marked as complete here)
hostap.setTargetType('void');
// Create installation directory and copy binary files
const installDir = path.resolve('.', 'install');
fs.mkdirSync(path.join(installDir, 'bin'), { recursive: true });

console.log('Installing wpa_supplicant tools');
const tools = ['wpa_supplicant', 'wpa_cli'];
for (const tool of tools) {
    if (!shell.run(`${toolchainPrefix}-strip ${baseDir}/wpa_supplicant/${tool}`)) {
        throw new Error(`Failed to strip ${tool}`);
    }

    hostap.addInstallFiles('bin', `${baseDir}/wpa_supplicant/${tool}`)
}

console.log('hostap WiFi hotspot library build completed');