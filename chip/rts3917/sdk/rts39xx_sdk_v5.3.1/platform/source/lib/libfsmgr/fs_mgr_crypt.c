#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <sys/mount.h>
#include <stdio.h>
#include <fcntl.h>

#include "fs_mgr_priv.h"
#include "fs_mgr_priv_crypt.h"

#define ARRAY_SIZE(a) (sizeof(a) / sizeof(*(a)))

#define DMSETUP_BIN		"/usr/sbin/dmsetup"
#define START_SECTOR		0
#define DEV_SECTOR_SIZE(s)		((s) / 512)
#define TARGET_NAME		"crypt"
#define CIPHER_MODE_IV		"aes-cbc-plain64"
#define IV_OFFSET		0
#define ENCRYPTED_OFFSET	0
#define OPTIONAL_PARAMS_NUMS	2
#define OPTIONAL_PARAMS		"sector_size:4096 iv_large_sectors"

#define AES_KEY_MAX_BYTES 32

#define RTS_OTP_SYS		"/sys/bus/nvmem/devices/rts-otp0/nvmem"
#define SD_MOUNT_DIR_KEY	"/media/sdcard/ipcam_crypto.bin"
#define MMC_DEV			"/dev/mmcblk0p1"
#define READ_BYTES		16
#define OTP_FLAG_BYTE		13
#define OTP_SD_BYTE		12
#define OTP_FLAG_MASK		0x02
#define OTP_SD_MASK		0x80
#define ERR_NO_DEVICE		1
#define ERR_READ_FAIL		2

static int otp_flag_is_written(void)
{
	int fd = -1;
	size_t ret = 0;
	uint8_t buf[16] = {0};
	uint8_t otp_value = 0;

	fd = open(RTS_OTP_SYS, O_RDWR);
	if (fd < 0) {
		ERROR("Open device fail!\n");
		return -ERR_NO_DEVICE;
	}

	ret = read(fd, buf, READ_BYTES);
	if (ret == -1 || ret != READ_BYTES) {
		ERROR("read failed, errno = %d\n", errno);
		close(fd);
		return -ERR_READ_FAIL;
	}

	otp_value = buf[OTP_FLAG_BYTE - 1];
	if (otp_value & OTP_FLAG_MASK) {
		INFO("otp flag is not write. otp_value[%02x]\n", otp_value);
		close(fd);
		return 0;
	}

	INFO("otp flag has been write. otp_value[%02x]\n", otp_value);

	if (fd > 0)
		close(fd);
	return 1;
}

static int check_file_exists_beread(const char *path)
{
	if (path == NULL)
		return 0;

	if (access(path, F_OK | R_OK) == 0)
		return 1;

	return 0;
}

static int mount_sdcard_with_system(void)
{
	const char *source = "/dev/mmcblk0p1";
	const char *target = "/media/sdcard";
	const char *fs_type = "vfat";
	int ret, sleep_time = 100;

	while (sleep_time) {
		ret = access(MMC_DEV, F_OK);
		if (ret == 0) {
			if (access(target, F_OK) != 0) {
				ret = mkdir(target, 0755);
				if (ret != 0) {
					ERROR("can not create dir %s, ret=%d\n", target, ret);
					return -1;
				}
			}

			ret = mount(source, target, fs_type, 0, NULL);
			if (ret != 0) {
				ERROR("mount %s to %s fail, ret=%d\n", source, target, ret);
				ERROR("error_num: %d, info: %s\n", errno, strerror(errno));
				return -1;
			}

			DEBUG("mount %s to %s success.\n", source, target);
			break;
		}

		sleep_time--;
		usleep(50 * 1000);
	}

	return ret;
}

static int unmount_sdcard_with_system(void)
{
	const char *target = "/media/sdcard";
	int ret = 0;

	ret = umount(target);
	if (ret != 0)
		ERROR("umount %s fail\n", target);
	else {
		ret = rmdir(target);
		if (ret != 0)
			ERROR("umount %s fail, info: %s\n", target, strerror(errno));
	}

	return ret;
}

static int read_key_from_sdcard(char *key)
{
	int ret;
	char filename[64];
	FILE *fp = NULL;
	char *tmp = NULL;
	int len = AES_KEY_MAX_BYTES;
	int ch;

	if (key == NULL) {
		ERROR("Parameter error.\n");
		return -1;
	}

	ret = check_file_exists_beread(SD_MOUNT_DIR_KEY);
	if (!ret) {
		ERROR("key file %s is not exist.\n", SD_MOUNT_DIR_KEY);
		return -1;
	}

	strcpy(filename, SD_MOUNT_DIR_KEY);
	fp = fopen(filename, "rb");
	if (fp == NULL) {
		ERROR("error: can not open file %s\n", filename);
		return -1;
	}

	tmp = key;

	while ((ch = fgetc(fp)) != EOF) {
		if (!len) {
			ERROR("AES key length exceeds maximum : %d\n",
						AES_KEY_MAX_BYTES);
			fclose(fp);
			return -1;
		}
		--len;
		sprintf(tmp, "%02X", ch);
		tmp += 2;
	}
	tmp = '\0';

	DEBUG("key=0x%s\n", key);

	if (fp != NULL)
		fclose(fp);
	return 0;
}

static int read_key_from_actual_path(const char *filename, char *key)
{
	FILE *fp = NULL;
	char *tmp = NULL;
	int len = AES_KEY_MAX_BYTES;
	int ch;

	fp = fopen(filename, "rb");
	if (!fp) {
		ERROR("fail to open keyfile: %s\n", filename);
		return -1;
	}

	tmp = key;

	while ((ch = fgetc(fp)) != EOF) {
		if (!len) {
			ERROR("AES key length exceeds maximum : %d\n",
						AES_KEY_MAX_BYTES);
			fclose(fp);
			return -1;
		}
		--len;

		sprintf(tmp, "%02X", ch);
		tmp += 2;
	}
	tmp = '\0';

	DEBUG("key=0x%s\n", key);

	if (fp != NULL)
		fclose(fp);
	return 0;
}

int fs_mgr_setup_crypt(struct fstab_rec *fsrec)
{
	int ret = FS_MGR_SETUP_CRYPT_SUCCESS;
	char *cmd = NULL, *crypt_blk_name = NULL;
	char *mount_point = basename(fsrec->mount_point);
	char key[2 * AES_KEY_MAX_BYTES + 1] = {0};
	uint64_t size;
	int otp_flag_is_write;

	if (!fsrec->key_loc)
		return FS_MGR_SETUP_CRYPT_FAIL;

	if (!mount_point) {
		ERROR("Failed to get mount point name\n");
		return FS_MGR_SETUP_CRYPT_FAIL;
	}

	otp_flag_is_write = otp_flag_is_written();
	if (strcmp(mount_point, "newroot") == 0) {
		if (otp_flag_is_write == 0) {
			ret = mount_sdcard_with_system();
			if (ret != 0) {
				ERROR("mount SD card fail.\n");
				return FS_MGR_SETUP_CRYPT_FAIL;
			}

			ret = check_file_exists_beread(SD_MOUNT_DIR_KEY);
			if (!ret) {
				ERROR("key file %s is not exist.\n", SD_MOUNT_DIR_KEY);
				return FS_MGR_SETUP_CRYPT_FAIL;
			}

			ret = read_key_from_sdcard(key);
			if (ret != 0) {
				ERROR("read key from SD card fail.\n");
				return FS_MGR_SETUP_CRYPT_FAIL;
			}

			usleep(1000 * 50);

			ret = unmount_sdcard_with_system();
			if (ret != 0) {
				ERROR("umount SD card fail.\n");
				return FS_MGR_SETUP_CRYPT_FAIL;
			}
		} else {
			DEBUG("read key from actual path: %s\n", fsrec->key_loc);
			ret = read_key_from_actual_path(fsrec->key_loc, key);
			if (ret < 0) {
				ERROR("read key from actual path %s fail.\n", fsrec->key_loc);
				return FS_MGR_SETUP_CRYPT_FAIL;
			}
		}
	} else {
		INFO("other filesystem read key from actual path: %s\n", fsrec->key_loc);
		ret = read_key_from_actual_path(fsrec->key_loc, key);
		if (ret < 0) {
			ERROR("read key from actual path %s fail.\n", fsrec->key_loc);
			return FS_MGR_SETUP_CRYPT_FAIL;
		}
	}

	DEBUG("key=0x%s\n", key);

	ret = asprintf(&crypt_blk_name, "/dev/mapper/dm-crypt-%s",
				!strcmp(mount_point, "/") ?
				"root" : mount_point);
	if (ret < 0) {
		ERROR("Error getting crypt block device name (%s)",
					strerror(errno));
		ret = FS_MGR_SETUP_CRYPT_FAIL;
		goto out;
	}

	ret = fs_mgr_get_blk_size(fsrec->blk_device, &size);
	if (ret < 0) {
		ret = FS_MGR_SETUP_CRYPT_FAIL;
		goto out;
	}

	ret = asprintf(&cmd,
			"%s create dm-crypt-%s --table \"%d %llu %s %s %s %d %s %d %d %s\"",
			DMSETUP_BIN, mount_point,
			START_SECTOR, DEV_SECTOR_SIZE(size), TARGET_NAME,
			CIPHER_MODE_IV, key, IV_OFFSET,
			fsrec->blk_device, ENCRYPTED_OFFSET,
			OPTIONAL_PARAMS_NUMS, OPTIONAL_PARAMS);
	DEBUG("cmd: %s\n", cmd);
	if (ret < 0) {
		ERROR("Error getting crypt cmd (%s)", strerror(errno));
		ret = FS_MGR_SETUP_CRYPT_FAIL;
		goto out;
	}

	ret = execle_cmd(cmd);
	if (ret != 0) {
		ERROR("execle cmd: '%s' failed, status=%d\n", cmd, ret);
		ret = FS_MGR_SETUP_CRYPT_FAIL;
		goto out;
	}

	INFO("Enabling dm-crypt for %s\n",  fsrec->mount_point);

	// assign the new crypt block device as the block device
	SAFE_FREE(fsrec->blk_device);
	fsrec->blk_device = crypt_blk_name;
	crypt_blk_name = NULL;

	ret = FS_MGR_SETUP_CRYPT_SUCCESS;
out:
	SAFE_FREE(crypt_blk_name);
	SAFE_FREE(cmd);

	return ret;
}
