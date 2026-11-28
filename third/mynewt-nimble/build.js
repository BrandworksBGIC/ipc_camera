const path = require('path')

const baseDir = 'vendor'
const nimble = createTarget('mynewt_nimble', '../../cam/ipc_core/')

nimble.setTargetType('static')
nimble.addFiles('sources/*.c')

nimble.addFiles(path.join(baseDir, 'porting/npl/linux/src/*.c'))
nimble.addFiles(path.join(baseDir, 'porting/npl/linux/src/*.cc'))
nimble.addFiles(path.join(baseDir, 'ext/tinycrypt/src/*.c'))
nimble.addFiles(path.join(baseDir, 'nimble/host/src/*.c'))
nimble.addFiles(path.join(baseDir, 'porting/nimble/src/*.c'))
nimble.addFiles(path.join(baseDir, 'nimble/host/util/src/*.c'))
nimble.addFiles(path.join(baseDir, 'nimble/host/services/ans/src/*.c'))
nimble.addFiles(path.join(baseDir, 'nimble/host/services/bas/src/*.c'))
nimble.addFiles(path.join(baseDir, 'nimble/host/services/dis/src/*.c'))
nimble.addFiles(path.join(baseDir, 'nimble/host/services/gap/src/*.c'))
nimble.addFiles(path.join(baseDir, 'nimble/host/services/gatt/src/*.c'))
nimble.addFiles(path.join(baseDir, 'nimble/host/services/ias/src/*.c'))
nimble.addFiles(path.join(baseDir, 'nimble/host/services/lls/src/*.c'))
nimble.addFiles(path.join(baseDir, 'nimble/host/services/tps/src/*.c'))
nimble.addFiles(path.join(baseDir, 'nimble/host/store/ram/src/*.c'))
nimble.addFiles(path.join(baseDir, 'nimble/transport/src/*.c'))

nimble.removeFiles(path.join(baseDir, 'porting/nimble/src/hal_timer.c'))
nimble.removeFiles(path.join(baseDir, 'porting/nimble/src/os_cputime.c'))
nimble.removeFiles(path.join(baseDir, 'porting/nimble/src/os_cputime_pwr2.c'))
nimble.removeFiles(path.join(baseDir, 'porting/nimble/src/nimble_port.c'))

nimble.addIncludeDirs('include', true)
nimble.addIncludeDirs('sources')
nimble.addIncludeDirs(path.join(baseDir, 'ext/tinycrypt/include'))
nimble.addIncludeDirs(path.join(baseDir, 'nimble/include'), true)
nimble.addIncludeDirs(path.join(baseDir, 'porting/npl/linux/include'), true)
nimble.addIncludeDirs(path.join(baseDir, 'nimble/host/include'), true)
nimble.addIncludeDirs(path.join(baseDir, 'nimble/host/services/ans/include'), true)
nimble.addIncludeDirs(path.join(baseDir, 'nimble/host/services/bas/include'), true)
nimble.addIncludeDirs(path.join(baseDir, 'nimble/host/services/dis/include'), true)
nimble.addIncludeDirs(path.join(baseDir, 'nimble/host/services/gap/include'), true)
nimble.addIncludeDirs(path.join(baseDir, 'nimble/host/services/gatt/include'), true)
nimble.addIncludeDirs(path.join(baseDir, 'nimble/host/services/ias/include'), true)
nimble.addIncludeDirs(path.join(baseDir, 'nimble/host/services/lls/include'), true)
nimble.addIncludeDirs(path.join(baseDir, 'nimble/host/services/tps/include'), true)
nimble.addIncludeDirs(path.join(baseDir, 'nimble/host/store/ram/include'), true)
nimble.addIncludeDirs(path.join(baseDir, 'nimble/host/util/include'), true)
nimble.addIncludeDirs(path.join(baseDir, 'nimble/transport/include'), true)
nimble.addIncludeDirs(path.join(baseDir, 'porting/nimble/include'), true)

nimble.addCflags(
    '-DINT32_MAX=2147483647',
    '-Wno-unused-but-set-variable',
    '-Wno-maybe-uninitialized',
    '-Wno-pointer-to-int-cast',
    '-Wno-unused-function'
)

nimble.build()
