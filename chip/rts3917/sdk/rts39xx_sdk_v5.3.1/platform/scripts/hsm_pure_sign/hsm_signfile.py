#!/usr/bin/env python3
# -*- coding:utf-8 -*-

import subprocess
import json
import sys
import os
import re
import shutil
import pathlib

global key0_uuid
global key1_uuid
global key2_uuid

BLKSZ = 16384
ALIGN = 4

# ---------- 工具函数 ----------
def mk_dir(path):
    if not os.path.exists(path):
        os.makedirs(path)
        print("create %s" % (path))

def run(cmd, **kw):
    """打印并执行外部命令,check=True 时失败抛异常"""
    print(f"+ {' '.join(map(str, cmd))}")
    subprocess.run(list(map(str, cmd)), check=True, **kw)

def filesize(p: pathlib.Path) -> int:
    return p.stat().st_size

def LD_LIB_PATH():
    OUTPUT_DIR       = pathlib.Path(output_directory)
    OPENSSL_LIB = OUTPUT_DIR / "build/arm-trusted-firmware-custom/tools/cert_create/openssl1.1.1f/lib/"
    HOST_LIB = OUTPUT_DIR / "host/lib/"

    # 1. 先看旧的
    print("old LD_LIBRARY_PATH =", os.environ.get("LD_LIBRARY_PATH"))

    # 2. 设置（覆盖或追加）
    #os.environ["LD_LIBRARY_PATH"] = str(new_lib)
    # 追加:
    os.environ["LD_LIBRARY_PATH"] = f"{OPENSSL_LIB}:{os.environ.get('LD_LIBRARY_PATH','')}"
    os.environ["LD_LIBRARY_PATH"] = f"{HOST_LIB}:{os.environ.get('LD_LIBRARY_PATH','')}"
    # 3. 确认
    print("new LD_LIBRARY_PATH =", os.environ["LD_LIBRARY_PATH"])

    # 4. 后续 run/openssl/cert_create_rts 都会继承
    subprocess.run(["openssl", "version"], check=True)

def get_sha265(input_file, hash_file):
    cmd = "openssl dgst -sha256 -binary -out %s %s" % (hash_file, input_file)
    os.system(cmd)

def algo_rsapass(pad_algo, hash_file):
    global pure_sign_id
    global key_uuid
    with open(hash_file, "rb") as f:
        data = f.read()
        hex_str = data.hex()

    cmd = "%s pure-sign create --uuid %s --padding-algo %s --data %s" % (basecmd, key_uuid, pad_algo, hex_str)
    #print("pure-sign create cmd:", cmd)
    p = subprocess.Popen(cmd, shell=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    stdout, stderr = p.communicate()
    if p.returncode != 0:
        print("pure-sign create fail:", stderr)
        sys.exit(1)
        return False

    #print(f"pure-sign create: {stdout}")
    out_dict = json.loads(stdout)
    pure_sign_id = out_dict["id"]
    #print(pure_sign_id)

    return True

def algo_PKCSv1_5(pad_algo, input_file):
    global pure_sign_id
    global key_uuid
    with open(input_file, "rb") as f:
        data = f.read()
        hex_str = data.hex()

    hex_file = hsm_tmp_dir + "/hex_file.txt"
    with open(hex_file, "w", encoding="utf-8") as f:
        f.write(hex_str)

    cmd = "%s pure-sign create --uuid %s --padding-algo %s --file %s" % (basecmd, key_uuid, pad_algo, hex_file)
    #print("pure-sign create cmd:", cmd)
    p = subprocess.Popen(cmd, shell=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    stdout, stderr = p.communicate()
    if p.returncode != 0:
        print("pure-sign create fail:", stderr)
        sys.exit(1)
        return False

    #print(f"pure-sign create: {stdout}")
    out_dict = json.loads(stdout)
    pure_sign_id = out_dict["id"]
    #print(pure_sign_id)

    if os.path.isfile(hex_file):
        os.remove(hex_file)

    return True

def Create(pad_algo, input_file, hash_file):
    ret = False
    if pad_algo == "3":
        ret = algo_PKCSv1_5(pad_algo, input_file)
    elif pad_algo == "4":
        get_sha265(input_file, hash_file)
        ret = algo_rsapass(pad_algo, hash_file)

    if ret == False:
        sys.exit(1)
        return False

    return True

def Status():
    cmd = "%s pure-sign status --id %s" % (basecmd, pure_sign_id)
    #print("pure-sign status cmd:", cmd)
    p = subprocess.Popen(cmd, shell=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    stdout, stderr = p.communicate()
    if p.returncode != 0:
        print("pure-sign status fail:", stderr)
        sys.exit(1)
        return False

    #print(f"pure-sign status: {stdout}")
    out_dict = json.loads(stdout)
    return out_dict["status"] == "SUCCESS"

def Download(dl_file, dl_file_bin):
    cmd = "%s pure-sign download --id %s --output %s" % (basecmd, pure_sign_id, dl_file)
    #print("pure-sign download cmd:", cmd)
    p = subprocess.Popen(cmd, shell=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    stdout, stderr = p.communicate()
    if p.returncode != 0:
        print("pure-sign download fail:", stderr)
        sys.exit(1)
        return False

    #print("pure-sign download:", stdout)

    with open(dl_file, 'r') as f:
        signed_data = f.read()
    #print("from hsm signed data:", signed_data)

    cmd = "tr -d '\r' < %s | tr -d '[:space:]' | base64 -d > %s" % (dl_file, dl_file_bin)
    #print("trans base64 cmd:", cmd)
    os.system(cmd)
    return True

def get_uuid_from_algo_Name(algo_Name):
    global key_uuid
    key_uuid = ""
    cmd = "%s -server %s -user_name %s -user_token %s setting list" % (hsm_cli_path, hsm_sever, user_name, user_token)
    #print("get public key cmd:", cmd)
    p = subprocess.Popen(cmd, shell=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    stdout, stderr = p.communicate()
    if p.returncode != 0:
        print("get public key fail:", stderr)
        sys.exit(1)
        return False

    #print(f"get public key: {stdout}")
    out_dict = json.loads(stdout)
    group_cnt = len(out_dict)

    for i in range(group_cnt):
        #print(out_dict[i])
        if out_dict[i]["signType"] == "PURE SIGN":
            if out_dict[i]["algoName"] == algo_Name:
                key_uuid = out_dict[i]["hsmSettingUuid"]

    if key_uuid != "":
        print(f"find {algo_Name} success.")
    else:
        sys.exit(1)
        return False

    return True

def get_hsm_sign(partition):
    hash_file = hsm_sha_dir + "/" + partition + ".sha256"
    dl_file = hsm_tmp_dir + "/" + partition + ".txt"

    if partition == "uboot":
        input_file = hsm_sign_file_dir + "/tb_fw_to_sig.crt"
        dl_file_bin = hsm_signed_dir + "/uboot.signature"
        algo_Name = key0_name
        pad_algo = "4"
    elif partition == "kernel":
        input_file = hsm_images_dir + "/zImage"
        dl_file_bin = hsm_signed_dir + "/kernel.signature"
        algo_Name = key1_name
        pad_algo = "3"
    elif partition == "rootfs":
        input_file = hsm_images_dir + "/rootfs.squashfs.table"
        dl_file_bin = hsm_signed_dir + "/rootfs.squashfs.signature"
        algo_Name = key2_name
        pad_algo = "3"
    else:
        print("Error,not support type")

    if os.path.isfile(dl_file):
        os.remove(dl_file)
    if os.path.isfile(hash_file):
        os.remove(hash_file)
    if os.path.isfile(dl_file_bin):
        os.remove(dl_file_bin)

    if get_uuid_from_algo_Name(algo_Name) == True:
        if Create(pad_algo, input_file, hash_file) == True:
            if Status() == True:
                if Download(dl_file, dl_file_bin) == True:
                    print(f"hsm pure sign {partition} success.")
                else:
                    print(f"hsm pure sign {partition} file.")


def get_sig_value(sig_file):
    TOOLS_DIR      = pathlib.Path(hsm_tool)
    """调用外部脚本拿到签名值"""
    out = subprocess.check_output([TOOLS_DIR / "get_sig_value.py", sig_file])
    return out.decode().strip()

def load_addr():
    BASE_DIR       = pathlib.Path(hsm_base_dir)
    IMAGE_DIR      = BASE_DIR / "images"

    """从 Makefile.boot 提取 loadaddr"""
    mk = IMAGE_DIR / "Makefile.boot"
    for line in mk.read_text().splitlines():
        if "loadaddr" in line:
            return line.split()[2]   # awk '{print $3}'
    raise RuntimeError("loadaddr not found in Makefile.boot")


def gen_kernel(BUILD_DIR, RELEASE_DIR, SIG_DIR, TEMPLATE_DIR, IMAGE_DIR, MKIMAGE_TOOL):
    print("Create linux FIT image")

    # 1. 读模板
    template = TEMPLATE_DIR / "hsm_linux.its.template"
    content = template.read_text()

    # 2. 替换占位符
    kernel_bin = IMAGE_DIR / "zImage"
    sig_val    = get_sig_value(SIG_DIR / "kernel.signature")
    loadaddr   = load_addr()

    content = re.sub(r"TAG_KERNEL_BIN", str(kernel_bin), content)
    content = re.sub(r"TAG_LOAD_ADDR",  loadaddr, content)
    content = re.sub(r"TAG_ENTRY_ADDR", loadaddr, content)
    content = re.sub(r"SIG_KERNEL",     sig_val,  content)

    # 3. 写出中间文件
    its_file = BUILD_DIR / "linux.its"
    its_file.write_text(content)

    # 4. mkimage 生成最终 .itb
    itb_file = RELEASE_DIR / "linux.itb"
    run([MKIMAGE_TOOL / "mkimage", "-f", its_file, "-r", itb_file])


def gen_rootfs(RELEASE_DIR, SIG_DIR, IMAGE_DIR, TOOLS_DIR):
    run([
        TOOLS_DIR / "rootfs_verity_img.py", "build",
        TOOLS_DIR,
        IMAGE_DIR / "rootfs.squashfs",
        RELEASE_DIR / "rootfs.squashfs.signed",
        SIG_DIR
    ])

def get_uboot_image(BUILD_DIR, RELEASE_DIR, SIG_DIR, FIP_TOOL):
    # 1. cp tb_fw_no_sig.crt tb_fw.crt
    tb_fw_crt = BUILD_DIR / "tb_fw.crt"
    shutil.copy(BUILD_DIR / "tb_fw_no_sig.crt", tb_fw_crt)

    # 2. cat uboot.signature >> tb_fw.crt
    with open(tb_fw_crt, "ab") as f:
        f.write((SIG_DIR / "uboot.signature").read_bytes())

    # 3. fiptool create
    fip_bin = RELEASE_DIR / "fip.bin"
    run([FIP_TOOL / "fiptool", "create",
         "--tb-fw-cert", tb_fw_crt,
         "--tb-fw", BUILD_DIR / "bl2.bin",
         fip_bin])

    # 4. 4 字节补齐（不足补 0xFF）
    size = filesize(fip_bin)
    pad = (4 - (size % 4)) % 4
    if pad:
        with open(fip_bin, "ab") as f:
            f.write(b"\xff" * pad)

def get_part_image():
    BASE_DIR       = pathlib.Path(hsm_base_dir)
    BUILD_DIR      = BASE_DIR / "build"
    RELEASE_DIR    = BASE_DIR / "release"
    SIG_DIR        = BASE_DIR / "signature"
    TOOLS_DIR      = pathlib.Path(hsm_tool)
    IMAGE_DIR      = BASE_DIR / "images"
    OUTPUT_DIR     = pathlib.Path(output_directory)
    TEMPLATE_DIR   = OUTPUT_DIR / "build" / "rtskey"
    MKIMAGE_TOOL   = OUTPUT_DIR / "host" / "bin"
    FIP_TOOL       = OUTPUT_DIR / "build" / "arm-trusted-firmware-custom"\
                    / "atf.bin" / "tools" / "fiptool"
    get_uboot_image(BUILD_DIR, RELEASE_DIR, SIG_DIR, FIP_TOOL)
    #gen_dtb(BUILD_DIR, RELEASE_DIR, SIG_DIR, TEMPLATE_DIR, IMAGE_DIR, MKIMAGE_TOOL)
    gen_kernel(BUILD_DIR, RELEASE_DIR, SIG_DIR, TEMPLATE_DIR, IMAGE_DIR, MKIMAGE_TOOL)
    gen_rootfs(RELEASE_DIR, SIG_DIR, IMAGE_DIR, TOOLS_DIR)

def gen_pubkey_dtb(BUILD_DIR, IMAGE_DIR, TOOLS_DIR):
    print("Generate public key dtb")
    OUTPUT_DIR     = pathlib.Path(output_directory)
    TEMPLATE_DIR   = OUTPUT_DIR / "build" / "rtskey"
    # 创建 dummy_image 文件
    dummy_image_path = os.path.join(BUILD_DIR, 'dummy_image')
    with open(dummy_image_path, 'w') as f:
        f.write('')

    # 生成 linux.its 文件
    its_template_path = os.path.join(TEMPLATE_DIR, 'linux.its.template')
    its_output_path = os.path.join(BUILD_DIR, 'linux.its')
    with open(its_template_path, 'r') as template_file, open(its_output_path, 'w') as output_file:
        content = template_file.read()
        content = content.replace('TAG_KERNEL_BIN', dummy_image_path)
        content = content.replace('TAG_LOAD_ADDR', '0x00000000')
        content = content.replace('TAG_ENTRY_ADDR', '0x00000000')
        output_file.write(content)

    # 复制 u-boot_pubkey.dtb 文件
    dtb_src_path = os.path.join(IMAGE_DIR, 'rts3917n_evb.dtb')
    dtb_dest_path = os.path.join(BUILD_DIR, 'u-boot_pubkey.dtb')
    shutil.copy(dtb_src_path, dtb_dest_path)

    # 调用 mkimage_rts 工具
    mkimage_cmd = [
        os.path.join(TOOLS_DIR, 'mkimage_rts'),
        '-f', os.path.join(BUILD_DIR, 'linux.its'),
        '-K', os.path.join(BUILD_DIR, 'u-boot_pubkey.dtb'),
        '-k', hsm_pubkey_dir,
        '-r', os.path.join(BUILD_DIR, 'dummy.img')
    ]
    subprocess.run(mkimage_cmd, check=True)

    # 将 dtb 文件转换为 dts
    dtc_cmd = [
        'dtc', '-I', 'dtb',
        os.path.join(BUILD_DIR, 'u-boot_pubkey.dtb'),
        '-o', os.path.join(BUILD_DIR, 'u-boot_pubkey.dts')
    ]
    subprocess.run(dtc_cmd, check=True)

def get_uboot_sha256(BUILD_DIR, IMAGE_DIR, SHA_DIR, SIG_FILE_DIR):
    # 1. dd 对齐 16 KiB
    src_s1 = IMAGE_DIR / "u-boot_s1.bin"
    align_file = BUILD_DIR / "u-boot_s1.bin.align"
    run(["dd", f"if={src_s1}", f"of={align_file}", "bs=16384", "conv=sync"])

    # 2. 拷贝并拼接 dtb
    nodtb = BUILD_DIR / "u-boot-nodtb.bin"
    shutil.copy(IMAGE_DIR / "u-boot-nodtb.bin", nodtb)
    with open(nodtb, "ab") as f:
        f.write((BUILD_DIR / "u-boot_pubkey.dtb").read_bytes())
    with open(align_file, "ab") as f:
        f.write(nodtb.read_bytes())

    # 3. 4 字节补齐（不足补 0xFF）
    size = filesize(align_file)
    pad = (4 - (size % 4)) % 4
    if pad:
        with open(align_file, "ab") as f:
            f.write(b"\xff" * pad)

    # 4. 生成 bl2.bin
    bl2 = BUILD_DIR / "bl2.bin"
    shutil.copy(align_file, bl2)

    # 5. cert_create_rts 生成带假私钥的证书
    cmd = "%s/cert_create_rts -n --tfw-nvctr 31 --ntfw-nvctr 223 \
                --key-alg rsa --rot-key %s/verity_key0.key \
		        --rot-public-key %s/verity_key0.pem \
                --tb-fw %s/bl2.bin \
                --tb-fw-cert %s/tb_fw_fake.crt" % (hsm_tool, hsm_pubkey_dir, hsm_pubkey_dir, hsm_build_dir, hsm_build_dir)
    os.system(cmd)

    crt_fake = BUILD_DIR / "tb_fw_fake.crt"

    # 6. 剥离签名（去掉尾部 256 字节）
    cert_size = filesize(crt_fake)
    crt_no_sig = BUILD_DIR / "tb_fw_no_sig.crt"
    run(["dd", f"if={crt_fake}", f"of={crt_no_sig}", "bs=1", f"count={cert_size - 256}"])

    # 7. 截取待签区域：ASN.1 长度段 + 4 字节头
    data = crt_fake.read_bytes()
    sha_bytes = int.from_bytes(data[6:8], 'big')
    length = sha_bytes + 4
    tb_fw_to_sig = SIG_FILE_DIR / "tb_fw_to_sig.crt"
    run(["dd", f"if={crt_fake}", f"of={tb_fw_to_sig}", "bs=1", "skip=4", f"count={length}"])

    # 8. 计算 SHA256
    sha_out = SHA_DIR / "uboot.sha256"
    run(["openssl", "dgst", "-sha256", "-binary",
         "-out", sha_out, tb_fw_to_sig])

def gen_dtb_sha():
    cmd = "cp %s/rts3917n_evb.dtb %s" % (hsm_images_dir, hsm_sign_file_dir)
    os.system(cmd)
    cmd = "openssl dgst -sha256 -binary \
            -out %s/dtb.sha256 \
            %s/rts3917n_evb.dtb" % (hsm_sha_dir, hsm_sign_file_dir)
    os.system(cmd)

def gen_kernel_sha():
    cmd = "cp %s/zImage %s" % (hsm_images_dir, hsm_sign_file_dir)
    os.system(cmd)
    cmd = "openssl dgst -sha256 -binary \
            -out %s/kernel.sha256 \
            %s/zImage" % (hsm_sha_dir, hsm_sign_file_dir)
    os.system(cmd)

def gen_rootfs_sha(TOOLS_DIR, IMAGE_DIR, SHA_DIR, SIG_FILE_DIR, RELEASE_DIR):
    # 1. 调用 rootfs_verity_img.py sha 生成哈希树  签名文件
    run([
        TOOLS_DIR / "rootfs_verity_img.py", "sha",
        TOOLS_DIR,
        IMAGE_DIR / "rootfs.squashfs",
        "/newroot",
        "/dev/mtdblock3",
        RELEASE_DIR / "rootfs.squashfs.signed",
        SHA_DIR
    ])

    # 2. 拷贝 table 文件到待签目录
    src_table = IMAGE_DIR / "rootfs.squashfs.table"
    dst_table = SIG_FILE_DIR / "rootfs.squashfs.table"
    shutil.copy(src_table, dst_table)
    print(f"cp {src_table} -> {dst_table}")

def get_file_sha256():
    BASE_DIR       = pathlib.Path(hsm_base_dir)
    BUILD_DIR      = BASE_DIR / "build"
    IMAGE_DIR      = BASE_DIR / "images"
    RELEASE_DIR    = BASE_DIR / "release"
    SHA_DIR        = BASE_DIR / "sha256"
    SIG_FILE_DIR   = BASE_DIR / "file_to_sign"
    TOOLS_DIR      = pathlib.Path(hsm_tool)

    gen_pubkey_dtb(BUILD_DIR, IMAGE_DIR, TOOLS_DIR)
    get_uboot_sha256(BUILD_DIR, IMAGE_DIR, SHA_DIR, SIG_FILE_DIR)
    gen_kernel_sha()
    gen_rootfs_sha(TOOLS_DIR, IMAGE_DIR, SHA_DIR, SIG_FILE_DIR, RELEASE_DIR)

def get_datafile():
    OUTPUT_DIR       = pathlib.Path(output_directory)
    image_directory  = OUTPUT_DIR / "images"
    uboot_directory  = OUTPUT_DIR / "build/uboot-custom"
    linux_directory  = OUTPUT_DIR / "build/linux-custom"
    BASE_DIR         = pathlib.Path(hsm_base_dir)
    hsm_images_dir   = BASE_DIR / "images"

    hsm_images_dir.mkdir(parents=True, exist_ok=True)

    # 1. uboot
    uboot_files = [
        uboot_directory / "u-boot-nodtb.bin",
        uboot_directory / "ram_init/u-boot_s1.bin"
    ]
    for src in uboot_files:
        if not src.exists():
            raise RuntimeError(f"uboot file missing: {src}")
        shutil.copy2(src, hsm_images_dir)

    # 2. dtb
    dtb_files = [
        image_directory / "u-boot_pubkey.dtb",
        linux_directory / "arch/arm/boot/dts/realtek/rts3917n_evb.dtb"
    ]
    for src in dtb_files:
        if not src.exists():
            raise RuntimeError(f"dtb file missing: {src}")
        shutil.copy2(src, hsm_images_dir)

    # 3. kernel
    kernel_files = [
        linux_directory / "arch/arm/boot/zImage.dtb",
        linux_directory / "arch/arm/mach-realtek/Makefile.boot"
    ]
    for src in kernel_files:
        if not src.exists():
            raise RuntimeError(f"kernel file missing: {src}")
        shutil.copy2(src, hsm_images_dir)

    src = os.path.join(hsm_images_dir, 'zImage.dtb')
    dst = os.path.join(hsm_images_dir, 'zImage')
    if os.path.exists(dst):
        os.remove(dst)

    shutil.move(src, dst)

    # 4. rootfs
    rootfs = image_directory / "rootfs.squashfs"
    if not rootfs.exists():
        raise RuntimeError(f"rootfs missing: {rootfs}")
    shutil.copy2(rootfs, hsm_images_dir)

    print(f"success all images copied -> {hsm_images_dir}")

if __name__ == "__main__":
    scripts_directory,scripts_name = os.path.split(sys.argv[0])
    output_directory = os.path.normpath(sys.argv[1])
    images_directory = output_directory + "/images"
    hsm_base_dir = output_directory + "/hsm_tmp"
    hsm_images_dir = hsm_base_dir + "/images"
    hsm_build_dir = hsm_base_dir + "/build"
    hsm_release_dir = hsm_base_dir + "/release"
    hsm_sha_dir = hsm_base_dir + "/sha256"
    hsm_sign_file_dir = hsm_base_dir + "/file_to_sign"
    hsm_signed_dir = hsm_base_dir + "/signature"
    hsm_pubkey_dir = hsm_base_dir + "/public_key"
    hsm_tmp_dir = hsm_base_dir + "/tmp"
    hsmkey_dir = output_directory + "/rtskey"
    hsm_cli_path = scripts_directory + "/hsm_cli_tool/hsm-cli"
    hsm_tool= scripts_directory + "/tools"
    SCRIPT_DIR = pathlib.Path(scripts_directory)
    hsm_conf_path = SCRIPT_DIR / "hsm_config.ini"

    # 一次性读取全部内容
    content = pathlib.Path(hsm_conf_path).read_text(encoding='utf-8')
    #print(content)

    # 正则：一行开头关键字 + 冒号 + 可选空格 + 值
    pattern = re.compile(r'^(SERVER|USER_NAME|USER_TOKEN|UBOOT_ALG|KERNEL_ALG|ROOTFS_ALG)\s*:\s*(.+)$', re.M)

    cfg = {k: v.rstrip() for k, v in pattern.findall(content)}
    #print(cfg)

    hsm_sever  = cfg['SERVER']
    user_name  = cfg['USER_NAME']
    user_token = cfg['USER_TOKEN']
    key0_name  = cfg['UBOOT_ALG']
    key1_name  = cfg['KERNEL_ALG']
    key2_name  = cfg['ROOTFS_ALG']

    #print("user_name:", user_name)
    #print("user_token:", user_token)
    #print("key0_name:", key0_name)
    #print("key1_name:", key1_name)
    #print("key2_name:", key2_name)
    basecmd = "%s -server %s -user_name %s -user_token %s" % (hsm_cli_path, hsm_sever, user_name, user_token)

    LD_LIB_PATH()
    if os.path.exists(hsm_base_dir):
        shutil.rmtree(hsm_base_dir)
        print("delete ", hsm_base_dir)

    mk_dir(hsm_base_dir)
    mk_dir(hsm_images_dir)
    mk_dir(hsm_build_dir)
    mk_dir(hsm_pubkey_dir)
    mk_dir(hsm_release_dir)
    mk_dir(hsm_sha_dir)
    mk_dir(hsm_sign_file_dir)
    mk_dir(hsm_signed_dir)
    mk_dir(hsm_tmp_dir)

    shutil.copytree(hsmkey_dir, hsm_pubkey_dir, dirs_exist_ok=True)

    get_datafile()

    get_file_sha256()

    # get hsm signed for image
    get_hsm_sign("uboot")
    get_hsm_sign("kernel")
    get_hsm_sign("rootfs")

    # get partitong images
    get_part_image()
    shutil.copytree(hsm_release_dir, images_directory, dirs_exist_ok=True)

    if os.path.exists(hsm_base_dir):
        shutil.rmtree(hsm_base_dir)
        print("delete ", hsm_base_dir)
