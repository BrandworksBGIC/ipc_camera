#!/bin/sh

set -e

BUILD_DIR=$1
src_file="linux.its.template"
[ -f "${BUILD_DIR}/${src_file}" ] || { echo "${src_file} is exist"; exit 1; }

dst_file="hsm_${src_file}"

cp -- "${BUILD_DIR}/${src_file}" "${BUILD_DIR}/${dst_file}"

# 匹配 key-name-hint = "verity_key1"; 并在下一行插入 value = <SIG_KERNEL>;
sed -i '/key-name-hint = "verity_key1";/a\
\t\t\t\tvalue = <SIG_KERNEL>;' "${BUILD_DIR}/${dst_file}"

echo "write value = <SIG_KERNEL>; to $dst_file"
