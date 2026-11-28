# InstaView RTS3917 SDK variants

The Wi-Fi and 4G SDKs have different callback ABIs and pairing behavior. Treat
each variant's `sdk_inc` and `sdk_lib` directories as one indivisible vendor
release.

## Directory layout

- `wifi/`: Wi-Fi QR-code pairing SDK.
- `4g/`: 4G pairing SDK.

The firmware build must select exactly one variant with `jmake product=wifi`
or `jmake product=4g`. Option-style arguments require JMake's separator, for
example `jmake -- --product=4g`. Do not copy headers or libraries between
variants.

## Updating a variant

1. Replace both `sdk_inc` and `sdk_lib` from the same vendor package.
2. Update that variant's `sdk-manifest.json` with the vendor version and the
   SHA256 of `libhome_security_sdk.so`.
3. Keep the other variant unchanged.
4. Review SDK callback/interface differences before changing shared adapter
   code.
