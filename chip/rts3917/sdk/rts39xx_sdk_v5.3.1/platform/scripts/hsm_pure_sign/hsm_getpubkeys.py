#!/usr/bin/env python3
# -*- coding:utf-8 -*-

import subprocess
import json
import sys
import os
import re
import pathlib

global key0_uuid
global key1_uuid
global key2_uuid

def mk_dir(path):
    if not os.path.exists(path):
        os.makedirs(path)
        print("create %s" % (path))
    else:
        cmd = "rm %s/*" % path
        os.system(cmd)

def get_der_sha256(kye_der, key_sha256):
    sha256_cmd = "openssl dgst -sha256 -binary %s > %s" % (kye_der, key_sha256)
    #print("get sha256 cmd:", sha256_cmd)
    p = subprocess.Popen(sha256_cmd, shell=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    stderr = p.communicate()
    if p.returncode != 0:
        print("get sha256 fail:", stderr)
        sys.exit(1)
        return False

    return True

def trans_der_to_pem(pem_name, der_name):
    sha256_cmd = "openssl pkey -pubin -inform der -in %s -outform pem -out %s" % (der_name, pem_name)
    #print("der trans pem cmd:", sha256_cmd)
    p = subprocess.Popen(sha256_cmd, shell=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    stderr = p.communicate()
    if p.returncode != 0:
        print("get sha256 fail:", stderr)
        sys.exit(1)
        return False

    return True

def save_der(filename, der_data):
    pubkey_bytes = bytes.fromhex(der_data)
    #print("filename:", filename)
    with open(filename, 'wb') as f:
        f.write(pubkey_bytes)
    #with open(filename, "rb") as f:
    #    public_key = RSA.import_key(f.read())

    #print("公钥加载成功：", public_key)

def get_public_key(uuid, filename, header):
    cmd = "%s -server %s -user_name %s -user_token %s get-public-key --uuid %s" % (hsm_cli_path, hsm_sever, user_name, user_token, uuid)
    p = subprocess.Popen(cmd, shell=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    stdout, stderr = p.communicate()
    if p.returncode != 0:
        print("get public key fail:", stderr)
        sys.exit(1)
        return False

    #print(f"get public key: {stdout}")
    out_dict = json.loads(stdout)

    if header == 1:
        pubKeyWithHeader = out_dict["data"]["pubKeyWithHeader"]
        #print(pubKeyWithHeader)
        pub_der_filename = hsmkey_dir + "/" + filename + ".der"
        save_der(pub_der_filename, pubKeyWithHeader)
        pub_pem_filename = hsmkey_dir + "/" + filename + ".pem"
        trans_der_to_pem(pub_pem_filename, pub_der_filename)
    else:
        pubKey = out_dict["data"]["pubKey"]
        #print(pubKey)
        pub_der_filename = hsmkey_dir + "/" + filename + ".der"
        save_der(pub_der_filename, pubKey)
        pubKeyWithHeader = out_dict["data"]["pubKeyWithHeader"]
        pub_der_header_filename = hsmkey_dir + "/" + filename + "_header.der"
        save_der(pub_der_header_filename, pubKeyWithHeader)
        pub_pem_filename = hsmkey_dir + "/" + filename + ".pem"
        trans_der_to_pem(pub_pem_filename, pub_der_header_filename)
        cmd = "rm %s" % (pub_der_header_filename)
        os.system(cmd)
    return True

def get_pubkey_list():
    global key0_uuid
    global key1_uuid
    global key2_uuid
    key0_uuid = ""
    key1_uuid = ""
    key2_uuid = ""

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
    print("have", group_cnt, "group data")

    for i in range(group_cnt):
        #print(out_dict[i])
        if out_dict[i]["signType"] == "PURE SIGN":
            if out_dict[i]["algoName"] == key0_name:
                key0_uuid = out_dict[i]["hsmSettingUuid"]
            if out_dict[i]["algoName"] == key1_name:
                key1_uuid = out_dict[i]["hsmSettingUuid"]
            if out_dict[i]["algoName"] == key2_name:
                key2_uuid = out_dict[i]["hsmSettingUuid"]

    if key0_uuid != "":
        #print(key0_uuid)
        get_public_key(key0_uuid, "verity_key0", 1)
        key0_der = hsmkey_dir + "/" + "verity_key0" + ".der"
        key0_sha256 = hsmkey_dir + "/" + "verity_key0_pub.der.sha256.bin"
        get_der_sha256(key0_der, key0_sha256)
    if key1_uuid != "":
        #print(key1_uuid)
        get_public_key(key1_uuid, "verity_key1", 0)
    if key2_uuid != "":
        #print(key2_uuid)
        get_public_key(key2_uuid, "verity_key2", 0)

    print("get hsm pub key success")

    return True

if __name__ == "__main__":
    scripts_directory,scripts_name = os.path.split(sys.argv[0])
    output_directory = os.path.normpath(sys.argv[1])
    hsmkey_dir = output_directory + "/rtskey"
    hsm_cli_path = scripts_directory + "/hsm_cli_tool/hsm-cli"
    target_min = output_directory + "/target-mini/etc/keys/"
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

    mk_dir(hsmkey_dir)
    get_pubkey_list()

