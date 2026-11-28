# NimBLE for RTL8733BU

This is the Linux HCI User Channel port used by the RTL8733BU Bluetooth
controller. The vendored Apache Mynewt NimBLE source is based on tag
`nimble_1_8_0_tag`.

The adapter binds to `hci0` on `HCI_CHANNEL_USER`; no BlueZ daemon is required.
