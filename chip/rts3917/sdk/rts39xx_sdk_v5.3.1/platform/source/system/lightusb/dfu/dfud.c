/*
 * Copyright (c) 2021 Realtek Semiconductor Corp. All rights reserved.
 *
 * SPDX-License-Identifier: LicenseRef-Realtek-Proprietary
 *
 * This software component is confidential and proprietary to Realtek
 * Semiconductor Corp. Disclosure, reproduction, redistribution, in whole
 * or in part, of this work and its derivatives without express permission
 * is prohibited.
 */
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <poll.h>
#include <string.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <linux/fs.h>
#include <stdint.h>
#include <mtd_swab.h>
#include <libmtd.h>
#include <mtd/mtd-user.h>
#include <pthread.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/reboot.h>
#include <linux/reboot.h>

#define SRC_DEVICE_DFU		"/dev/dfu"
#define DST_DEVICE_FLASH	"/dev/mtd0"
#define DST_DEVICE_EMMC		"/dev/mmcblk0"
#define DST_DEVICE_EMMC_BOOT0	"/dev/mmcblk0boot0"
#define EMMC_BOOT0_NAME		"mmcblk0boot0"
#define IMAGE_DIR		"/tmp/image"

struct dfu_head {
	__u8 reserved[76];
	__u64 kernel2_addr;
	__u64 rootfs2_addr;
	__u8 reserved2[164];
} __attribute__((__packed__));

#define TAG_OFF		0x60000
#define TAG_STEP	0x1000

#define print_dbg(fmt, arg...)				\
	printf("%s: " fmt, __func__, ##arg)
#define print_err(fmt, arg...)				\
	printf("%s: ERROR: " fmt, __func__, ##arg)

#define NEU_HEADER_LEN		256
#define NEU_CHECKSUM_ALIGN	0x100000000
#define MTD_MAGIC_FEOF		0x46454f46
#define MAX_READ_UNIT_SIZE	(1024 * 1024)
#define UBOOT_MAGIC		0x626f6f74

enum {
	STATE_INIT = 0,
	STATE_CHECKING,
	STATE_BURNING,
	STATE_UPDATE_DONE,
	STATE_UPDATE_READY,
	STATE_WRONG,
};

enum {
	FLASH_NOR = 0,
	FLASH_NAND,
	FLASH_EMMC,
	FLASH_TYPE_MAX
};

struct dfu_state {
	__u8 state;
};

enum dfu_ev {
	DFU_EVENT_DETACH = 0,
};

#define GDFU_EVENT_DATA_LEN	64
struct dfu_event {
	__u8			type;
	__u8			data[GDFU_EVENT_DATA_LEN];
};

#define DFU_IOC_MAGIC           0x77
#define DFU_IOC_SET_STATE       _IOW(DFU_IOC_MAGIC, 0x01, struct dfu_state)
#define DFU_IOC_GET_STATE       _IOW(DFU_IOC_MAGIC, 0x02, __u32)
#define DFU_IOC_GET_EVENT       _IOR(DFU_IOC_MAGIC, 0x03, struct dfu_event)
#define DFU_IOC_SOFT_RESET      _IOW(DFU_IOC_MAGIC, 0x04, __u32)

struct  section_head {
	__u32 magic;
	__u64 reserved;
	__u32 partition_size;
	__u64 burnaddr;
	__u64 burnlen;
} __attribute__((__packed__));

enum neu_status {
	NEU_STAT_PREPARE,
	NEU_STAT_CHECKING,
	NEU_STAT_BURNING,
	NEU_STAT_SUCCESS,
	NEU_STAT_FAILED = -1,
};

struct section_tail {
	__u32 checksum;
} __attribute__((__packed__));

struct dfu_data;
struct dfu_cache {
	unsigned char data[MAX_READ_UNIT_SIZE];
	struct section_head head;
	char __head[sizeof(struct section_head)];
	struct section_tail tail;
	char __tail[sizeof(struct section_tail)];
};

struct dfu_flash_info {
	const char *dst_dev_flash;
	int dst_fd_flash;
	libmtd_t mtd_desc;
	struct mtd_dev_info mtd;
};

struct dfu_emmc_info {
	const char *dst_dev_emmc;
	int dst_fd_emmc;
	__u64 emmc_size;
};

struct dfu_data {
	const char *src_dev;
	int src_fd;
	int burn_status;
	int checked_size;
	int burned_size;
	double burn_percentage;
	struct dfu_cache *cache;
	struct dfu_flash_info flash_info;
	struct dfu_emmc_info emmc_info;
	__u64 rootfs_burnaddr;
	__u64 kernel_burnaddr;
	int image_fd;
};

static struct dfu_data *g_data;
static int g_quit;
static int g_rauc_flag;

static int __execute_sh_cmd(const char *cmd)
{
	pid_t pid;
	int status = -1;

	pid = fork();
	if (pid < 0) {
		status = -1;
	} else if (pid == 0) {
		execle("/bin/sh", "sh", "-c", cmd, NULL, NULL);
		exit(1);
	} else {
		while (waitpid(pid, &status, 0) < 0) {
			if (errno != EINTR) {
				status = -1;
				break;
			}
		}
	}

	return status;
}

static int set_device_state(int fd, struct dfu_state *st)
{
	return ioctl(fd, DFU_IOC_SET_STATE, st);
}

static int get_device_state(int fd, int *st)
{
	return ioctl(fd, DFU_IOC_GET_STATE, st);
}

void emmc_info_free(struct dfu_emmc_info *emmc_info)
{
	if (emmc_info->dst_fd_emmc >= 0)
		close(emmc_info->dst_fd_emmc);
	emmc_info->dst_fd_emmc = -1;
}

void nor_nand_info_free(struct dfu_flash_info *flash_info)
{
	if (flash_info->mtd_desc) {
		libmtd_close(flash_info->mtd_desc);
		flash_info->mtd_desc = NULL;
	}
	if (flash_info->dst_fd_flash >= 0) {
		close(flash_info->dst_fd_flash);
		flash_info->dst_fd_flash = -1;
	}
}

void dfu_data_free(struct dfu_data *data)
{
	free(data->cache);
	data->cache = NULL;
	if (data->src_fd >= 0)
		close(data->src_fd);
	if (data->image_fd >= 0)
		close(data->image_fd);
	data = NULL;
}

static int get_emmc_info(struct dfu_emmc_info *emmc_info, const char *dst_emmc)
{
	struct stat st;

	emmc_info->dst_dev_emmc = dst_emmc;
	emmc_info->dst_fd_emmc = -1;

	if (emmc_info->dst_dev_emmc) {
		if (stat(emmc_info->dst_dev_emmc, &st) != 0) {
			printf("%s not exist\n", emmc_info->dst_dev_emmc);
			return 1;
		}
	}
	emmc_info->dst_fd_emmc = open(emmc_info->dst_dev_emmc,
			O_RDWR | O_LARGEFILE | O_DSYNC);
	if (emmc_info->dst_fd_emmc  < 0) {
		printf("open %s fail\n", emmc_info->dst_dev_emmc);
		return 1;
	}
	ioctl(emmc_info->dst_fd_emmc, BLKGETSIZE64,
		&emmc_info->emmc_size);

	return 0;
}

static int get_nor_nand_info(struct dfu_flash_info *flash_info,
				const char *dst_flash)
{
	flash_info->dst_dev_flash = dst_flash;
	flash_info->mtd_desc = libmtd_open();
	if (!flash_info->mtd_desc) {
		printf("can't initialize libmtd\n");
		return 1;
	}
	if (mtd_get_dev_info1(flash_info->mtd_desc, 0,
			&flash_info->mtd) < 0) {
		printf("mtd_get_dev_info failed\n");
		return 1;
	}
	flash_info->dst_fd_flash = open(flash_info->dst_dev_flash, O_RDWR);
	if (flash_info->dst_fd_flash  < 0) {
		printf("open %s fail\n", flash_info->dst_dev_flash);
		return 1;
	}
	return 0;
}

static struct dfu_data *dfu_data_alloc(const char *src_dev)
{
	struct dfu_data *data;
	struct stat st;

	data = calloc(1, sizeof(*data));
	if (!data)
		return NULL;

	memset(data, 0, sizeof(*data));

	data->src_dev = src_dev;
	data->src_fd = -1;
	data->image_fd = -1;

	if (data->src_dev) {
		if (stat(data->src_dev, &st) != 0) {
			printf("%s not exist\n", data->src_dev);
			goto err;
		}
	}

	data->src_fd = open(data->src_dev, O_RDWR);
	if (data->src_fd  < 0) {
		printf("open %s fail\n", data->src_dev);
		goto err;
	}

	return data;
err:
	dfu_data_free(data);
	return NULL;
}

void section_tail_dump(const struct section_tail *tail)
{
	print_dbg("checksum %08x\n", tail->checksum);
}

int section_tail_init(struct section_tail *tail, const void *data)
{
	const struct section_tail *t = data;

	tail->checksum = be32_to_cpu(t->checksum);
	section_tail_dump(tail);
	return 0;
}

static __u64 sum_buffer(const unsigned char *buf, __u64 len)
{
	__u64 sum = 0;
	__u64 i = 0;

	while (i++ < len)
		sum += *buf++;

	return sum;
}

static int align_ops_unit(struct dfu_data *data, int len)
{
	if (len % data->flash_info.mtd.eb_size)
		return (len + data->flash_info.mtd.eb_size)
			& ~(data->flash_info.mtd.eb_size - 1);
	return len;
}

static int dfu_set_emmc_device_rw(const char *name)
{
	int ret = -1, fd;
	char path[128] = {0}, val = '0';

	snprintf(path, 127, "/sys/class/block/%s/force_ro", name);
	fd = open(path, O_RDWR);

	if (fd >= 0) {
		ret = write(fd, &val, sizeof(char));
		close(fd);
	}

	return ret;
}

static int dfu_cache_do_burn(struct dfu_data *data)
{
	struct dfu_cache *cache = data->cache;
	int len, step, read_done;
	int read_unit;
	int flash_type, ret = 0, flag = 1;
	__u64 burnaddr_end;

	flash_type = cache->head.reserved & 0xF;

	if (flash_type >= FLASH_TYPE_MAX)
		return -1;

	if (flash_type == FLASH_EMMC)
		read_unit = MAX_READ_UNIT_SIZE;
	else
		read_unit = data->flash_info.mtd.eb_size;

	len = cache->head.burnlen > read_unit ?
		read_unit : cache->head.burnlen;
	read_done = 0;

	if (flash_type == FLASH_EMMC) {
		if (cache->head.magic == UBOOT_MAGIC) {
			ret = dfu_set_emmc_device_rw(EMMC_BOOT0_NAME);
			if (ret < 0)
				return -1;
			ret = get_emmc_info(&data->emmc_info,
					DST_DEVICE_EMMC_BOOT0);
		} else {
			ret = get_emmc_info(&data->emmc_info, DST_DEVICE_EMMC);
		}
		if (ret)
			return -1;
		lseek(data->emmc_info.dst_fd_emmc, cache->head.burnaddr,
			SEEK_SET);
	} else {
		ret = get_nor_nand_info(&data->flash_info, DST_DEVICE_FLASH);
		if (ret)
			return -1;
	}
	burnaddr_end = cache->head.burnaddr + cache->head.partition_size;

	while (len) {
read_again:
		if (flag) {
			step = read(data->image_fd,
					cache->data + read_done, len);
			if (step < 0) {
				ret = -1;
				goto out;
			} else if (step == 0) {
				break;
			}
			if (step < len) {
				len -= step;
				read_done += step;
				goto read_again;
			} else {
				read_done += step;
			}
		}

		if (flash_type == FLASH_NAND) {
			ret = mtd_is_bad(&data->flash_info.mtd,
					data->flash_info.dst_fd_flash,
					cache->head.burnaddr /
					data->flash_info.mtd.eb_size);
			if (ret < 0) {
				printf("MTD get bad block failed at 0x%llx\n",
					cache->head.burnaddr);
				goto out;
			} else if (ret == 1) {
				print_dbg("Skip bad block at %llx\n",
					cache->head.burnaddr);
				cache->head.burnaddr +=
					data->flash_info.mtd.eb_size;
				flag = 0;
				continue;
			}
		}
		flag = 1;

		if (flash_type != FLASH_EMMC) {
			if (mtd_erase(data->flash_info.mtd_desc,
				&data->flash_info.mtd,
				data->flash_info.dst_fd_flash,
				cache->head.burnaddr /
				data->flash_info.mtd.eb_size) < 0) {
				printf("erase 0x%llx, 0x%x failed\n",
				cache->head.burnaddr, read_done);
				ret = -1;
				goto out;
			}

			if (mtd_write(data->flash_info.mtd_desc,
				&data->flash_info.mtd,
				data->flash_info.dst_fd_flash,
				cache->head.burnaddr /
				data->flash_info.mtd.eb_size,
				0, cache->data, align_ops_unit(data, read_done),
				NULL, 0, 0) < 0) {
				printf("write 0x%llx, 0x%x failed\n",
					cache->head.burnaddr, read_done);
				ret = -1;
				goto out;
			}
		} else {
			if (write(data->emmc_info.dst_fd_emmc,
				cache->data, read_done) < 0) {
				printf("write 0x%llx, 0x%x failed\n",
					cache->head.burnaddr, read_done);
				ret = -1;
				goto out;
			}
		}
		cache->head.burnaddr += read_done;
		cache->head.burnlen -= read_done;
		data->burned_size += read_done;
		read_done = 0;

		len = cache->head.burnlen > read_unit ?
			read_unit : cache->head.burnlen;
	}

	if (flash_type == FLASH_NAND) {
		if (cache->head.burnaddr % data->flash_info.mtd.eb_size)
			cache->head.burnaddr += data->flash_info.mtd.eb_size -
				cache->head.burnaddr %
				data->flash_info.mtd.eb_size;
		while (cache->head.burnaddr < burnaddr_end) {
			ret = mtd_is_bad(&data->flash_info.mtd,
					data->flash_info.dst_fd_flash,
					cache->head.burnaddr /
					data->flash_info.mtd.eb_size);
			if (ret < 0) {
				printf("MTD get bad block failed at 0x%llx\n",
					cache->head.burnaddr);
				goto out;
			} else if (ret == 1) {
				print_dbg("Skip bad block at %llx\n",
					cache->head.burnaddr);
				cache->head.burnaddr +=
					data->flash_info.mtd.eb_size;
				continue;
			}
			if (mtd_erase(data->flash_info.mtd_desc,
				&data->flash_info.mtd,
				data->flash_info.dst_fd_flash,
				cache->head.burnaddr /
				data->flash_info.mtd.eb_size) < 0) {
				printf("erase 0x%llx, 0x%x failed\n",
				cache->head.burnaddr,
				data->flash_info.mtd.eb_size);
				ret = -1;
				goto out;
			}
			cache->head.burnaddr += data->flash_info.mtd.eb_size;
		}
	}

	if (read(data->image_fd, cache->__tail,
		sizeof(struct section_tail)) < 0) {
		printf("Read checksum error!\n");
		ret = -1;
	}
out:
	emmc_info_free(&data->emmc_info);
	nor_nand_info_free(&data->flash_info);
	return ret;
}

void section_head_dump(const struct section_head *head)
{
	print_dbg("section: %08x %016llx\n",
		head->magic, head->reserved);
	print_dbg("\t  %016llx %08x %016llx\n", head->burnaddr,
		head->partition_size, head->burnlen);
}


int section_head_init(struct section_head *head, const void *data)
{
	const struct section_head *h = data;

	memset(head, 0, sizeof(*head));
	head->magic = be32_to_cpu(h->magic);
	if (head->magic == MTD_MAGIC_FEOF)
		return 0;
	head->reserved = be64_to_cpu(h->reserved);
	head->partition_size = be32_to_cpu(h->partition_size);
	head->burnaddr = be64_to_cpu(h->burnaddr);
	head->burnlen = be64_to_cpu(h->burnlen);
	section_head_dump(head);
	return 0;
}

int cache_section_header(struct dfu_data *data)
{
	int len;
	struct dfu_cache *cache = data->cache;

	len = read(data->image_fd, cache->__head, sizeof(struct section_head));
	if (len < 0) {
		printf("Read section head error!");
		return -1;
	}

	section_head_init(&cache->head, cache->__head);
	return len;
}

int section_head_valid(struct dfu_data *data)
{
	struct section_head *head = &data->cache->head;
	int flash_type = head->reserved & 0xF;
	int ret;

	if (flash_type == FLASH_EMMC) {
		if (head->magic == UBOOT_MAGIC)
			ret = get_emmc_info(&data->emmc_info,
					DST_DEVICE_EMMC_BOOT0);
		else
			ret = get_emmc_info(&data->emmc_info, DST_DEVICE_EMMC);
		if (ret)
			return -1;
		if (head->burnaddr + head->burnlen >
			data->emmc_info.emmc_size) {
			printf("burn length out of emmc range\n");
			ret = -1;
		}
		emmc_info_free(&data->emmc_info);
	} else {
		ret = get_nor_nand_info(&data->flash_info, DST_DEVICE_FLASH);
		if (ret)
			return -1;
		if (head->burnaddr + head->burnlen >
			data->flash_info.mtd.size) {
			printf("burn length out of flash range\n");
			nor_nand_info_free(&data->flash_info);
			ret = -1;
		}
		if (flash_type == FLASH_NAND &&
				data->flash_info.mtd.type != MTD_NANDFLASH) {
			printf("Flash type mismatch\n");
			ret = -1;
		}
		if (flash_type == FLASH_NOR &&
				data->flash_info.mtd.type != MTD_NORFLASH) {
			printf("Flash type mismatch\n");
			ret = -1;
		}
		nor_nand_info_free(&data->flash_info);
	}

	return ret;
}

static int cached_feof(struct dfu_cache *cache)
{
	return cache->head.magic == MTD_MAGIC_FEOF;
}

int dfu_burn_status_set(struct dfu_data *data, int status)
{
	if (data->burn_status != status)
		print_dbg("%d -> %d\n", data->burn_status, status);
	data->burn_status = status;
	return status;
}

static int dfu_burn(struct dfu_data *data)
{
	int err = 0;

	if (!data->cache) {
		data->cache = calloc(1, sizeof(*data->cache));
		if (!data->cache)
			return -1;
	}

	lseek(data->image_fd, 0, SEEK_SET);
	err = read(data->image_fd, data->cache->data, NEU_HEADER_LEN);
	if (err < 0) {
		printf("read header error\n");
		return err;
	}

	while (1) {
		if (cache_section_header(data) < 0) {
			dfu_burn_status_set(data, NEU_STAT_FAILED);
			err = -1;
			break;
		}

		if (cached_feof(data->cache)) {
			dfu_burn_status_set(data, NEU_STAT_SUCCESS);
			err = 0;
			break;
		}

		if (section_head_valid(data) < 0) {
			dfu_burn_status_set(data, NEU_STAT_FAILED);
			err = -1;
			break;
		}

		if (dfu_cache_do_burn(data) < 0) {
			dfu_burn_status_set(data, NEU_STAT_FAILED);
			err = -1;
			break;
		}
	}

	return err;
}

static int dfu_do_check(struct dfu_data *data)
{
	struct dfu_cache *cache = data->cache;
	int len, step;
	struct section_tail tail;
	int read_unit = MAX_READ_UNIT_SIZE;

	len = cache->head.burnlen > read_unit ?
		read_unit : cache->head.burnlen;

	while (1) {
		step = read(data->image_fd, cache->data, len);
		if (step < 0)
			return -1;
		else if (step == 0)
			break;
		cache->tail.checksum += sum_buffer(cache->data, step);
		cache->head.burnaddr += step;
		cache->head.burnlen -= step;
		data->checked_size += step;
		len = cache->head.burnlen > read_unit ?
			read_unit : cache->head.burnlen;
	}

	cache->tail.checksum %= NEU_CHECKSUM_ALIGN;
	cache->tail.checksum = NEU_CHECKSUM_ALIGN -
		cache->tail.checksum;
	if (read(data->image_fd, cache->__tail,
		sizeof(struct section_tail)) < 0) {
		printf("Read checksum error!\n");
		return -1;
	}

	section_tail_init(&tail, cache->__tail);

	if (cache->tail.checksum != tail.checksum) {
		printf("checksum 0x%x != 0x%x\n",
			cache->tail.checksum, tail.checksum);
		return -1;
	}
	cache->tail.checksum = 0;
	return 0;
}

static int dfu_check(struct dfu_data *data)
{
	int err = 0;

	if (!data->cache) {
		data->cache = calloc(1, sizeof(*data->cache));
		if (!data->cache)
			return -1;
	}

	lseek(data->image_fd, 0, SEEK_SET);
	err = read(data->image_fd, data->cache->data, NEU_HEADER_LEN);
	if (err < 0) {
		printf("read header error\n");
		return err;
	}

	while (1) {
		if (cache_section_header(data) < 0) {
			dfu_burn_status_set(data, NEU_STAT_FAILED);
			err = -1;
			break;
		}

		if (cached_feof(data->cache))
			break;

		if (section_head_valid(data) < 0) {
			dfu_burn_status_set(data, NEU_STAT_FAILED);
			err = -1;
			break;
		}

		if (dfu_do_check(data) < 0) {
			dfu_burn_status_set(data, NEU_STAT_FAILED);
			err = -1;
			break;
		}
	}

	return err;
}

static int dfu_receive(struct dfu_data *data)
{
	char buf[4096];
	int ret, len = 0;

	data->image_fd = open(IMAGE_DIR, O_RDWR | O_CREAT);
	if (data->image_fd < 0) {
		perror("open image");
		return -1;
	}
	while (1) {
		ret = read(data->src_fd, buf, 4096);
		if (ret < 0) {
			perror("receive image");
			return -1;
		}
		len += ret;
		write(data->image_fd, buf, ret);
		lseek(data->image_fd, -4, SEEK_END);
		read(data->image_fd, buf, 4);
		if (strncmp(buf, "FEOF", 4) == 0)
			break;
	}
	if (g_rauc_flag) {
		ftruncate(data->image_fd, len - 4);
		close(data->image_fd);
		data->image_fd = -1;
	}
	return 0;
}

static void *update_thread(void *arg)
{
	struct dfu_state st = {0};
	struct pollfd fds[1] = {0};
	int ret;
	char cmd[128] = {0};

	while (!g_quit) {
		fds[0].fd = g_data->src_fd;
		fds[0].events = POLLIN;

		ret = poll((struct pollfd *)&fds, 1, 1000);
		if (ret < 0)
			break;
		else if (ret == 0)
			continue;
		if (!(fds[0].revents & POLLIN))
			continue;
		printf("===============================\n");
		printf("Step 2: receive image\n");
		ret = dfu_receive(g_data);
		if (ret < 0)
			goto out;
		if (g_rauc_flag) {
			printf("===============================\n");
			printf("Step 3: burning\n");
			snprintf(cmd, sizeof(cmd),
				 "/bin/rauc --mount=/tmp -d install %s",
				 IMAGE_DIR);
			ret = system(cmd);
		} else {
			printf("===============================\n");
			printf("Step 3: check image\n");
			ret = dfu_check(g_data);
			if (ret < 0)
				goto out;
			printf("===============================\n");
			printf("Step 4: burning\n");
#ifdef UBOOT_DFU_SUPPORT
			snprintf(cmd, sizeof(cmd),
					"fw_setenv uboot_dfu_enable 1");
			system(cmd);
#endif
			ret = dfu_burn(g_data);
		}
out:
		if (ret) {
			st.state = STATE_WRONG;
		} else {
			st.state = STATE_UPDATE_DONE;
			if (g_rauc_flag) {
				memset(cmd, 0, sizeof(cmd));
				snprintf(cmd, sizeof(cmd),
					 "/etc/init.d/S60mdfenv rauc_done");
				__execute_sh_cmd(cmd);
			}
#ifdef UBOOT_DFU_SUPPORT
			snprintf(cmd, sizeof(cmd),
				 "chgroot.sh uboot_dfu_enable_done");
			system(cmd);
#endif
		}
		set_device_state(g_data->src_fd, &st);
		break;
	}

	return NULL;
}

static int open_dfu_device(void)
{
	int dfu_fd;

	while (1) {
		dfu_fd = open(SRC_DEVICE_DFU, O_RDWR);
		if (dfu_fd < 0) {
			sleep(1);
			continue;
		} else {
			break;
		}
	}
	return dfu_fd;
}

static void *event_thread(void *arg)
{
	struct pollfd fds[1] = {0};
	int ret, dfu_fd;
	char cmd[128] = {0};
	struct dfu_state st = {0};
	struct dfu_event event;
	pthread_t update_tid;

	dfu_fd = open_dfu_device();
	close(dfu_fd);

	g_data = dfu_data_alloc(SRC_DEVICE_DFU);
	if (!g_data)
		goto failed;

	if (!g_rauc_flag) {
		get_device_state(g_data->src_fd, &ret);
		if (ret == 1) {
			st.state = STATE_UPDATE_READY;
			set_device_state(g_data->src_fd, &st);
				pthread_create(&update_tid, NULL,
						update_thread, NULL);
		}
	}
	while (!g_quit) {
		fds[0].fd = g_data->src_fd;
		fds[0].events = POLLPRI;

		ret = poll((struct pollfd *)&fds, 1, 1000);
		if (ret < 0)
			break;
		else if (ret == 0)
			continue;
		if (!(fds[0].revents & POLLPRI))
			continue;
		ioctl(g_data->src_fd, DFU_IOC_GET_EVENT, &event);
		switch (event.type) {
		case DFU_EVENT_DETACH:
			get_device_state(g_data->src_fd, &ret);
			switch (ret) {
			case 1:
				printf("===============================\n");
				close(g_data->src_fd);
				printf("Step 1: chroot\n");
				if (g_rauc_flag)
					snprintf(cmd, sizeof(cmd),
					"/bin/chgroot.sh rauc");
				else
					snprintf(cmd, sizeof(cmd),
					"/bin/chgroot.sh");
				if (access("/bin/chgroot.sh", F_OK) != -1)
					__execute_sh_cmd(cmd);
				else
					printf("chgroot.sh missing!\n");
				if (g_rauc_flag) {
					g_data->src_fd = open_dfu_device();
					st.state = STATE_UPDATE_READY;
					set_device_state(g_data->src_fd, &st);
					pthread_create(&update_tid, NULL,
						update_thread, NULL);
				} else {
					g_quit = 1;
				}
				break;
			case 0:
				dfu_data_free(g_data);
				printf("===============================\n");
				if (g_rauc_flag)
					printf("Step 4: rebooting\n");
				else
					printf("Step 5: rebooting\n");
				reboot(LINUX_REBOOT_CMD_RESTART);
				break;
			default:
				break;
			}
			break;
		default:
			break;
		}
	}
failed:
	if (g_data)
		dfu_data_free(g_data);
	return NULL;
}

static void program_quit(int sig)
{
	g_quit = 1;
}

int main(int argc, char **argv)
{
	pthread_t event_tid;

#ifdef RAUC_SUPPORT
	g_rauc_flag = 1;
#else
	g_rauc_flag = 0;
#endif

	signal(SIGINT, program_quit);
	pthread_create(&event_tid, NULL,
		event_thread, NULL);

	pthread_join(event_tid, NULL);

	return 0;
}

