const fs = require('fs')
const path = require('path')

const arch = config.get('arch')
const product = config.get('instaview_product')

if (!['wifi', '4g'].includes(product)) {
    throw new Error('instaview_product must be wifi or 4g')
}

const sdkDir = `sdk/${arch}/${product}`
const sdkRoot = path.resolve(sdkDir)
const manifestPath = path.join(sdkRoot, 'sdk-manifest.json')
const requiredHeaders = [
    'iv_callback_type.h',
    'iv_error_code.h',
    'iv_interface.h',
    'iv_log.h',
    'iv_types.h',
]

if (!fs.existsSync(manifestPath)) {
    throw new Error(`Missing InstaView SDK manifest: ${manifestPath}`)
}

const manifest = JSON.parse(fs.readFileSync(manifestPath, 'utf8'))
if (manifest.product !== product) {
    throw new Error(`SDK manifest product mismatch: expected ${product}, got ${manifest.product}`)
}

for (const header of requiredHeaders) {
    const headerPath = path.join(sdkRoot, 'sdk_inc', header)
    if (!fs.existsSync(headerPath)) {
        throw new Error(`Missing InstaView SDK header: ${headerPath}`)
    }
}

const sdkLibrary = path.join(sdkRoot, manifest.library)
if (!fs.existsSync(sdkLibrary)) {
    throw new Error(`Missing InstaView SDK library: ${sdkLibrary}`)
}

const checksumResult = shell.execSync(`sha256sum "${sdkLibrary}"`)
if (!checksumResult.success) {
    throw new Error(`Failed to calculate InstaView SDK library checksum: ${checksumResult.stderr}`)
}

const librarySha256 = checksumResult.stdout.trim().split(/\s+/)[0]
if (librarySha256 !== manifest.library_sha256) {
    throw new Error(`InstaView SDK library checksum mismatch for ${product}`)
}

// Keep JMake object and library caches separate for the two incompatible SDK
// ABIs. JMake does not include custom config values in its cache key.
const targetName = `instaview_${product}`
const targetBuildDir = path.resolve('build', arch, `t_${targetName}`)
fs.mkdirSync(path.join(targetBuildDir, '.deps', 'src'), { recursive: true })
fs.mkdirSync(path.join(targetBuildDir, 'objs', 'src'), { recursive: true })

// Keep both target names as string literals so prepare_jmake_dirs.sh can
// discover and prepare them during a clean workspace setup.
const t = product === '4g'
    ? createTarget("instaview_4g", "../../ipc_middleware/", "../../../third/vo-aacenc/")
    : createTarget("instaview_wifi", "../../ipc_middleware/", "../../../third/vo-aacenc/", "../../../third/mynewt-nimble/")
t.setTargetType('static')
t.addFiles("src/*.c")
t.addIncludeDirs("include")

t.addCflags(`-DINSTAVIEW_PRODUCT_NAME="${product}"`)
if (product === '4g') {
    t.addCflags('-DPRODUCT_4G', '-DINSTAVIEW_PRODUCT_4G')
    t.removeFiles('src/ipc_iv_ble.c')
}

t.addIncludeDirs(`${sdkDir}/sdk_inc`)
t.addLdfiles(`${sdkDir}/sdk_lib/*.so`)

t.build()
