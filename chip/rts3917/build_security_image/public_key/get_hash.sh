#!/bin/bash

sdk_dir=../../sdk/rts39xx_sdk_v5.3.1

openssl genrsa -out verity_key0_fake.key 2048

#openssl rsa -in ../private_key/verity_key1.key -pubout > verity_key1.pem
#openssl rsa -in ../private_key/verity_key2.key -pubout > verity_key2.pem
#openssl rsa -in ../private_key/verity_key0.key -pubout > verity_key0.pem

cp rts3917_sec_boot.pem verity_key0.pem
cp rts3917_sec_boot.pem verity_key1.pem
cp rts3917_sec_boot.pem verity_key2.pem


openssl rsa -pubin -in verity_key2.pem -inform PEM -RSAPublicKey_out -outform DER > verity_key2.der
openssl rsa -pubin -in verity_key0.pem -inform PEM -outform DER > verity_key0.der


openssl dgst -sha256 -binary verity_key0.der  > verity_key0_pub.der.sha256.bin

cp verity_key2.der ../../fw/rootfs/rootfs_ipcrt//etc/keys/verity_key2.der



# Function to create mkimage wrapper script
create_mkimage_wrapper() {
    local platform_path=$1
    local mkimage_dir="${platform_path}/host/bin"
    local current_dir=$(pwd)


    # Create the mkimage wrapper script
    echo '#!/bin/bash' > "${mkimage_dir}/mkimage"
    echo "export LD_LIBRARY_PATH=${current_dir}/../host_libs" >> "${mkimage_dir}/mkimage"
    echo "${current_dir}/../tools/mkimage_rts \"\$@\"" >> "${mkimage_dir}/mkimage"

    # Make it executable
    chmod +x "${mkimage_dir}/mkimage"

    echo "Created mkimage wrapper at: ${mkimage_dir}/mkimage"
}

# Create mkimage wrapper scripts for the selected platforms
for platform in ${*:-rts3917n rts3918n}; do
    platform_path="${sdk_dir}/out/${platform}_base"
    [ -d "${platform_path}" ] || continue
    mkdir -p "${platform_path}/target-mini/etc/keys" "${platform_path}/rtskey"
    cp verity_key2.der "${platform_path}/target-mini/etc/keys/"
    cp verity_key1.pem "${platform_path}/rtskey/"
    create_mkimage_wrapper "${platform_path}"
done
