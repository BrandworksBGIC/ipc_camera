const path = require('path')



const drivers = ['ipc_driver_motor', 'ipc_gpio_driver', 'm433_driver', 'rtl8188FU'];
if (config.get('instaview_product') === 'wifi') {
    drivers.push('rtl8733bu');
}
const allDriver = createTarget('allDriver', ...drivers);
allDriver.setTargetType('void')