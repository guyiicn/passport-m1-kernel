/*
 * Synaptics DSX touchscreen driver
 *
 * Copyright (C) 2012 Synaptics Incorporated
 *
 * Copyright (C) 2012 Alexandra Chin <alexandra.chin@tw.synaptics.com>
 * Copyright (C) 2012 Scott Lin <scott.lin@tw.synaptics.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/interrupt.h>
#include <linux/delay.h>
#include <linux/input.h>
#include <linux/firmware.h>
#include <linux/platform_device.h>
#include "../synaptics_dsx_v2.h"
#include "../synaptics_common_v1.h"
#include "synaptics_touchpad_core.h"


#define SYN_TPD_FW_CFG_GREATER(tpd_fwu, config_id) \
		((tpd_fwu->config_data[0] == 0) && (config_id[0] == 0) && \
		 (tpd_fwu->config_data[1] == config_id[1]) && \
		  (((tpd_fwu->config_data[2] == config_id[2]) && \
		    (tpd_fwu->config_data[3] > config_id[3])) || \
			(tpd_fwu->config_data[2] > config_id[2])))

#define SYN_TPD_FW_CFG_EQUAL(tpd_fwu, config_id) \
		((tpd_fwu->config_data[0] == 0) && (config_id[0] == 0) && \
		 (tpd_fwu->config_data[1] == config_id[1]) && \
		 (tpd_fwu->config_data[2] == config_id[2]) && \
		 (tpd_fwu->config_data[3] == config_id[3]))


static ssize_t tpd_fwu_sysfs_show_image(struct file *data_file,
		struct kobject *kobj, struct bin_attribute *attributes,
		char *buf, loff_t pos, size_t count);

static ssize_t tpd_fwu_sysfs_store_image(struct file *data_file,
		struct kobject *kobj, struct bin_attribute *attributes,
		char *buf, loff_t pos, size_t count);

static ssize_t tpd_fwu_sysfs_force_reflash_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count);

static ssize_t tpd_fwu_sysfs_do_reflash_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count);

static ssize_t tpd_fwu_sysfs_write_config_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count);

static ssize_t tpd_fwu_sysfs_read_config_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count);

static ssize_t tpd_fwu_sysfs_config_area_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count);

static ssize_t tpd_fwu_sysfs_image_name_show(struct device *dev,
		struct device_attribute *attr, char *buf);

static ssize_t tpd_fwu_sysfs_image_name_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count);

static ssize_t tpd_fwu_sysfs_image_size_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count);

static ssize_t tpd_fwu_sysfs_block_size_show(struct device *dev,
		struct device_attribute *attr, char *buf);

static ssize_t tpd_fwu_sysfs_firmware_block_count_show(struct device *dev,
		struct device_attribute *attr, char *buf);

static ssize_t tpd_fwu_sysfs_configuration_block_count_show(struct device *dev,
		struct device_attribute *attr, char *buf);

static ssize_t tpd_fwu_sysfs_perm_config_block_count_show(struct device *dev,
		struct device_attribute *attr, char *buf);

static ssize_t tpd_fwu_sysfs_bl_config_block_count_show(struct device *dev,
		struct device_attribute *attr, char *buf);

static ssize_t tpd_fwu_sysfs_disp_config_block_count_show(struct device *dev,
		struct device_attribute *attr, char *buf);

static ssize_t tpd_fwu_sysfs_config_id_show(struct device *dev,
		struct device_attribute *attr, char *buf);

static ssize_t tpd_fwu_sysfs_package_id_show(struct device *dev,
		struct device_attribute *attr, char *buf);



struct synaptics_tpd_fwu_handle {
	enum bl_version bl_version;
	bool initialized;
	bool program_enabled;
	bool has_perm_config;
	bool has_bl_config;
	bool has_disp_config;
	bool force_update;
	bool in_flash_prog_mode;
	bool do_lockdown;
	unsigned int data_pos;
	unsigned int image_size;
	unsigned char *image_name;
	unsigned char *ext_data_source;
	unsigned char *read_config_buf;
	unsigned char intr_mask;
	unsigned char command;
	unsigned char bootloader_id[2];
	unsigned char flash_properties;
	unsigned char flash_status;
	unsigned char productinfo1;
	unsigned char productinfo2;
	unsigned char properties_off;
	unsigned char blk_size_off;
	unsigned char blk_count_off;
	unsigned char blk_data_off;
	unsigned char flash_cmd_off;
	unsigned char flash_status_off;
	unsigned short block_size;
	unsigned short fw_block_count;
	unsigned short config_block_count;
	unsigned short lockdown_block_count;
	unsigned short perm_config_block_count;
	unsigned short bl_config_block_count;
	unsigned short disp_config_block_count;
	unsigned short config_size;
	unsigned short config_area;
	char product_id[SYNAPTICS_RMI4_PRODUCT_ID_SIZE + 1];
	const unsigned char *firmware_data;
	const unsigned char *config_data;
	const unsigned char *lockdown_data;
	struct delayed_work tpd_fwu_work;
	struct synaptics_rmi4_fn_desc f34_fd;
	struct synaptics_rmi4_data *rmi4_data;
};

static struct bin_attribute dev_attr_data = {
	.attr = {
		.name = "data",
		.mode = (S_IRUGO | S_IWUSR),
	},
	.size = 0,
	.read = tpd_fwu_sysfs_show_image,
	.write = tpd_fwu_sysfs_store_image,
};


static struct device_attribute attrs[] = {
	__ATTR(force_update_fw, S_IWUSR | S_IWGRP,
			NULL,
			tpd_fwu_sysfs_force_reflash_store),
	__ATTR(update_fw, S_IWUSR | S_IWGRP,
			NULL,
			tpd_fwu_sysfs_do_reflash_store),
	__ATTR(writeconfig, S_IWUSR | S_IWGRP,
			NULL,
			tpd_fwu_sysfs_write_config_store),
	__ATTR(readconfig, S_IWUSR | S_IWGRP,
			NULL,
			tpd_fwu_sysfs_read_config_store),
	__ATTR(configarea, S_IWUSR | S_IWGRP,
			NULL,
			tpd_fwu_sysfs_config_area_store),
	__ATTR(fw_name, S_IRUGO | S_IWUSR | S_IWGRP,
			tpd_fwu_sysfs_image_name_show,
			tpd_fwu_sysfs_image_name_store),
	__ATTR(imagesize, S_IWUSR | S_IWGRP,
			NULL,
			tpd_fwu_sysfs_image_size_store),
	__ATTR(blocksize, S_IRUGO,
			tpd_fwu_sysfs_block_size_show,
			synaptics_touchpad_store_error),
	__ATTR(fwblockcount, S_IRUGO,
			tpd_fwu_sysfs_firmware_block_count_show,
			synaptics_touchpad_store_error),
	__ATTR(configblockcount, S_IRUGO,
			tpd_fwu_sysfs_configuration_block_count_show,
			synaptics_touchpad_store_error),
	__ATTR(permconfigblockcount, S_IRUGO,
			tpd_fwu_sysfs_perm_config_block_count_show,
			synaptics_touchpad_store_error),
	__ATTR(blconfigblockcount, S_IRUGO,
			tpd_fwu_sysfs_bl_config_block_count_show,
			synaptics_touchpad_store_error),
	__ATTR(dispconfigblockcount, S_IRUGO,
			tpd_fwu_sysfs_disp_config_block_count_show,
			synaptics_touchpad_store_error),
	__ATTR(config_id, S_IRUGO,
			tpd_fwu_sysfs_config_id_show,
			synaptics_touchpad_store_error),
	__ATTR(package_id, S_IRUGO,
			tpd_fwu_sysfs_package_id_show,
			synaptics_touchpad_store_error),
};

static struct synaptics_tpd_fwu_handle *tpd_fwu;

DECLARE_COMPLETION(tpd_fwu_remove_complete);
DEFINE_MUTEX(tpd_fwu_sysfs_mutex);



static int tpd_fwu_read_f01_device_status(struct f01_device_status *status)
{
	int retval;
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;
	synaptics_debug();
	retval = synaptics_touchpad_reg_read(rmi4_data,
			rmi4_data->f01_data_base_addr,
			status->data,
			sizeof(status->data));
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to read F01 device status\n",
				__func__);
		return retval;
	}
	synaptics_debug();
	return 0;
}

static int tpd_fwu_read_f34_queries(void)
{
	int retval;
	unsigned char count;
	unsigned char base;
	unsigned char buf[10];
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;
	synaptics_debug();
	base = tpd_fwu->f34_fd.query_base_addr;

	retval = synaptics_touchpad_reg_read(rmi4_data,
			base + BOOTLOADER_ID_OFFSET,
			tpd_fwu->bootloader_id,
			sizeof(tpd_fwu->bootloader_id));
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to read bootloader ID\n",
				__func__);
		return retval;
	}
	synaptics_debug();
	if (tpd_fwu->bootloader_id[1] == '5') {
		tpd_fwu->bl_version = V5;
	} else if (tpd_fwu->bootloader_id[1] == '6') {
		tpd_fwu->bl_version = V6;
	} else {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Unrecognized bootloader version\n",
				__func__);
		return -EINVAL;
	}
	synaptics_debug();
	if (tpd_fwu->bl_version == V5) {
		tpd_fwu->properties_off = V5_PROPERTIES_OFFSET;
		tpd_fwu->blk_size_off = V5_BLOCK_SIZE_OFFSET;
		tpd_fwu->blk_count_off = V5_BLOCK_COUNT_OFFSET;
		tpd_fwu->blk_data_off = V5_BLOCK_DATA_OFFSET;
	} else if (tpd_fwu->bl_version == V6) {
		tpd_fwu->properties_off = V6_PROPERTIES_OFFSET;
		tpd_fwu->blk_size_off = V6_BLOCK_SIZE_OFFSET;
		tpd_fwu->blk_count_off = V6_BLOCK_COUNT_OFFSET;
		tpd_fwu->blk_data_off = V6_BLOCK_DATA_OFFSET;
	}

	retval = synaptics_touchpad_reg_read(rmi4_data,
			base + tpd_fwu->properties_off,
			&tpd_fwu->flash_properties,
			sizeof(tpd_fwu->flash_properties));
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to read flash properties\n",
				__func__);
		return retval;
	}
	synaptics_debug();
	count = 4;

	if (tpd_fwu->flash_properties & HAS_PERM_CONFIG) {
		tpd_fwu->has_perm_config = 1;
		count += 2;
	}

	if (tpd_fwu->flash_properties & HAS_BL_CONFIG) {
		tpd_fwu->has_bl_config = 1;
		count += 2;
	}

	if (tpd_fwu->flash_properties & HAS_DISP_CONFIG) {
		tpd_fwu->has_disp_config = 1;
		count += 2;
	}

	retval = synaptics_touchpad_reg_read(rmi4_data,
			tpd_fwu->f34_fd.query_base_addr + tpd_fwu->blk_size_off,
			buf,
			2);
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to read block size info\n",
				__func__);
		return retval;
	}
	synaptics_debug();
	batohs(&tpd_fwu->block_size, &(buf[0]));

	if (tpd_fwu->bl_version == V5) {
		tpd_fwu->flash_cmd_off = tpd_fwu->blk_data_off + tpd_fwu->block_size;
		tpd_fwu->flash_status_off = tpd_fwu->flash_cmd_off;
	} else if (tpd_fwu->bl_version == V6) {
		tpd_fwu->flash_cmd_off = V6_FLASH_COMMAND_OFFSET;
		tpd_fwu->flash_status_off = V6_FLASH_STATUS_OFFSET;
	}

	retval = synaptics_touchpad_reg_read(rmi4_data,
			tpd_fwu->f34_fd.query_base_addr + tpd_fwu->blk_count_off,
			buf,
			count);
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to read block count info\n",
				__func__);
		return retval;
	}
	synaptics_debug();
	batohs(&tpd_fwu->fw_block_count, &(buf[0]));
	batohs(&tpd_fwu->config_block_count, &(buf[2]));

	count = 4;

	if (tpd_fwu->has_perm_config) {
		batohs(&tpd_fwu->perm_config_block_count, &(buf[count]));
		count += 2;
	}

	if (tpd_fwu->has_bl_config) {
		batohs(&tpd_fwu->bl_config_block_count, &(buf[count]));
		count += 2;
	}

	if (tpd_fwu->has_disp_config)
		batohs(&tpd_fwu->disp_config_block_count, &(buf[count]));
	synaptics_debug();
	return 0;
}

static int tpd_fwu_read_f34_flash_status(void)
{
	int retval;
	unsigned char status;
	unsigned char command;
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;
	synaptics_debug();
	retval = synaptics_touchpad_reg_read(rmi4_data,
			tpd_fwu->f34_fd.data_base_addr + tpd_fwu->flash_status_off,
			&status,
			sizeof(status));
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to read flash status\n",
				__func__);
		return retval;
	}
	synaptics_debug();
	tpd_fwu->program_enabled = status >> 7;

	if (tpd_fwu->bl_version == V5)
		tpd_fwu->flash_status = (status >> 4) & MASK_3BIT;
	else if (tpd_fwu->bl_version == V6)
		tpd_fwu->flash_status = status & MASK_3BIT;

	retval = synaptics_touchpad_reg_read(rmi4_data,
			tpd_fwu->f34_fd.data_base_addr + tpd_fwu->flash_cmd_off,
			&command,
			sizeof(command));
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to read flash command\n",
				__func__);
		return retval;
	}
	synaptics_debug();
	tpd_fwu->command = command & MASK_4BIT;

	return 0;
}

static int tpd_fwu_write_f34_command(unsigned char cmd)
{
	int retval;
	unsigned char command = cmd & MASK_4BIT;
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;

	tpd_fwu->command = cmd;
	synaptics_debug();
	retval = synaptics_touchpad_reg_write(rmi4_data,
			tpd_fwu->f34_fd.data_base_addr + tpd_fwu->flash_cmd_off,
			&command,
			sizeof(command));
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to write command 0x%02x\n",
				__func__, command);
		return retval;
	}
	synaptics_debug();
	return 0;
}

static int tpd_fwu_wait_for_idle(int timeout_ms)
{
	int count = 0;
	int timeout_count = ((timeout_ms * 1000) / MAX_SLEEP_TIME_US) + 1;
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;
	synaptics_debug();
	do {
		usleep_range(MIN_SLEEP_TIME_US, MAX_SLEEP_TIME_US);

		count++;
		if (count == timeout_count)
			tpd_fwu_read_f34_flash_status();

		if ((tpd_fwu->command == 0x00) && (tpd_fwu->flash_status == 0x00))
			return 0;
		synaptics_debug();
	} while (count < timeout_count);

	dev_err(rmi4_data->pdev->dev.parent,
			"%s: Timed out waiting for idle status\n",
			__func__);

	return -ETIMEDOUT;
}

static enum flash_area tpd_fwu_go_nogo(struct image_header_data *header)
{
	int retval;
	enum flash_area flash_area = NONE;
	unsigned char index = 0;
	unsigned char config_id[4];
	unsigned int device_fw_id;
	unsigned long image_fw_id;
	char *strptr;
	char *firmware_id;
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;
	synaptics_debug();
	if (tpd_fwu->force_update) {
		flash_area = UI_FIRMWARE;
		goto exit;
	}
	synaptics_debug();
	/* Update both UI and config if device is in bootloader mode */
	if (tpd_fwu->in_flash_prog_mode) {
		flash_area = UI_FIRMWARE;
		goto exit;
	}
	synaptics_debug();
	/* Get device firmware ID */
	device_fw_id = rmi4_data->firmware_id;
	dev_info(rmi4_data->pdev->dev.parent,
			"%s: Device firmware ID = %d\n",
			__func__, device_fw_id);

	/* Get image firmware ID */
	if (header->contains_firmware_id) {
		image_fw_id = header->firmware_id;
	} else {
		strptr = strnstr(tpd_fwu->image_name, "PR",sizeof(tpd_fwu->image_name));
		if (!strptr) {
			dev_err(rmi4_data->pdev->dev.parent,
					"%s: No valid PR number (PRxxxxxxx) found in image file name (%s)\n",
					__func__, tpd_fwu->image_name);
			flash_area = NONE;
			goto exit;
		}
		synaptics_debug();
		strptr += 2;
		firmware_id = kzalloc(MAX_FIRMWARE_ID_LEN, GFP_KERNEL);
		if (!firmware_id) {
			dev_err(rmi4_data->pdev->dev.parent,
					"%s: Failed to alloc mem for firmware id\n",
					__func__);
			flash_area = NONE;
			goto exit;
		}
		synaptics_debug();
		while ((index < MAX_FIRMWARE_ID_LEN - 1) && strptr[index] >= '0'
						&& strptr[index] <= '9') {
			firmware_id[index] = strptr[index];
			index++;
		}
		firmware_id[index] = '\0';

		retval = sstrtoul(firmware_id, 10, &image_fw_id);
		kfree(firmware_id);
		if (retval) {
			dev_err(rmi4_data->pdev->dev.parent,
					"%s: Failed to obtain image firmware ID\n",
					__func__);
			flash_area = NONE;
			goto exit;
		}
		synaptics_debug();
	}
	dev_info(rmi4_data->pdev->dev.parent,
			"%s: Image firmware ID = %d\n",
			__func__, (unsigned int)image_fw_id);

	if (!rmi4_data->hw_if->board_data->bypass_packrat_id_check) {
		if (image_fw_id > device_fw_id) {
			synaptics_debug();
			flash_area = UI_FIRMWARE;
			goto exit;
		} else if (image_fw_id < device_fw_id) {
			dev_info(rmi4_data->pdev->dev.parent,
					"%s: Image firmware ID older than device firmware ID\n",
					__func__);
			flash_area = NONE;
			goto exit;
		}
	}
	synaptics_debug();
	/* Get device config ID */
	retval = synaptics_touchpad_reg_read(rmi4_data,
				tpd_fwu->f34_fd.ctrl_base_addr,
				config_id,
				sizeof(config_id));
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,"%s: Failed to read device config ID\n",__func__);
		flash_area = NONE;
		goto exit;
	}
	
	dev_info(rmi4_data->pdev->dev.parent,
			"%s: Device config ID = 0x%02x 0x%02x 0x%02x 0x%02x\n",
			__func__,
			config_id[0],
			config_id[1],
			config_id[2],
			config_id[3]);

	/* Get image config ID */
	dev_info(rmi4_data->pdev->dev.parent,
			"%s: Image config ID = 0x%02x 0x%02x 0x%02x 0x%02x\n",
			__func__,
			tpd_fwu->config_data[0],
			tpd_fwu->config_data[1],
			tpd_fwu->config_data[2],
			tpd_fwu->config_data[3]);

	if (SYN_TPD_FW_CFG_GREATER(tpd_fwu, config_id)) {
		if (image_fw_id > device_fw_id) {
			dev_info(rmi4_data->pdev->dev.parent,
				"%s: Image file has higher packrat id than device\n",
				__func__);
			flash_area = UI_FIRMWARE;
			goto exit;
		} else if (image_fw_id == device_fw_id) {
			dev_info(rmi4_data->pdev->dev.parent,
				"%s: Image file has equal packrat id as is in device\n",
				__func__);
			flash_area = CONFIG_AREA;
			goto exit;
		} else if (image_fw_id < device_fw_id) {
			dev_info(rmi4_data->pdev->dev.parent,
				"%s: Image file has lesser packrat id than device, even though config id is greater\n",
				__func__);
			flash_area = NONE;
			goto exit;
		}
	} else if (SYN_TPD_FW_CFG_EQUAL(tpd_fwu, config_id)) {
		if (image_fw_id > device_fw_id) {
			dev_info(rmi4_data->pdev->dev.parent,
				"%s: Image file has higher packrat id than device, though config id is equal\n",
				__func__);
			flash_area = UI_FIRMWARE;
			goto exit;
		} else if (image_fw_id == device_fw_id) {
			dev_info(rmi4_data->pdev->dev.parent,
				"%s: Image file has equal packrat id and config id as are in device\n",
				__func__);
			flash_area = NONE;
			goto exit;
		} else if (image_fw_id < device_fw_id) {
			dev_info(rmi4_data->pdev->dev.parent,
				"%s: Image file has lesser packrat id than device, though config id is equal\n",
				__func__);
			flash_area = NONE;
			goto exit;
		}
	}
	synaptics_debug();
	flash_area = NONE;

exit:
	if (flash_area == NONE) {
		dev_info(rmi4_data->pdev->dev.parent,
				"%s: No need to do reflash\n",
				__func__);
	} else {
		dev_info(rmi4_data->pdev->dev.parent,
				"%s: Updating %s\n",
				__func__,
				flash_area == UI_FIRMWARE ?
				"UI firmware" :
				"config only");
	}

	return flash_area;
}

static int tpd_fwu_scan_pdt(void)
{
	int retval;
	unsigned char ii;
	unsigned char intr_count = 0;
	unsigned char intr_off;
	unsigned char intr_src;
	unsigned short addr;
	bool f01found = false;
	bool f34found = false;
	struct synaptics_rmi4_fn_desc rmi_fd;
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;
	synaptics_debug();
	for (addr = PDT_START; addr > PDT_END; addr -= PDT_ENTRY_SIZE) {
		retval = synaptics_touchpad_reg_read(rmi4_data,
				addr,
				(unsigned char *)&rmi_fd,
				sizeof(rmi_fd));
		if (retval < 0)
			return retval;
		synaptics_debug();
		if (rmi_fd.fn_number) {
			dev_dbg(rmi4_data->pdev->dev.parent,
					"%s: Found F%02x\n",
					__func__, rmi_fd.fn_number);
			switch (rmi_fd.fn_number) {
			case SYNAPTICS_RMI4_F01:
				synaptics_debug();
				f01found = true;

				rmi4_data->f01_query_base_addr =
						rmi_fd.query_base_addr;
				rmi4_data->f01_ctrl_base_addr =
						rmi_fd.ctrl_base_addr;
				rmi4_data->f01_data_base_addr =
						rmi_fd.data_base_addr;
				rmi4_data->f01_cmd_base_addr =
						rmi_fd.cmd_base_addr;
				break;
			case SYNAPTICS_RMI4_F34:
				synaptics_debug();
				f34found = true;
				tpd_fwu->f34_fd.query_base_addr =
						rmi_fd.query_base_addr;
				tpd_fwu->f34_fd.ctrl_base_addr =
						rmi_fd.ctrl_base_addr;
				tpd_fwu->f34_fd.data_base_addr =
						rmi_fd.data_base_addr;

				tpd_fwu->intr_mask = 0;
				intr_src = rmi_fd.intr_src_count;
				intr_off = intr_count % 8;
				for (ii = intr_off;
						ii < ((intr_src & MASK_3BIT) +
						intr_off);
						ii++) {
					tpd_fwu->intr_mask |= 1 << ii;
				}
				break;
			}
		} else {
			break;
		}

		intr_count += (rmi_fd.intr_src_count & MASK_3BIT);
	}

	if (!f01found || !f34found) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to find both F01 and F34\n",
				__func__);
		return -EINVAL;
	}

	return 0;
}

static int tpd_fwu_write_blocks(unsigned char *block_ptr, unsigned short block_cnt,
		unsigned char command)
{
	int retval;
	unsigned char block_offset[] = {0, 0};
	unsigned short block_num;
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;
	unsigned int progress;
	unsigned char command_str[10];

	switch (command) {
	case CMD_WRITE_CONFIG_BLOCK:
		synaptics_debug();
		progress = 10;
		strlcpy(command_str, "config", 10);
		break;
	case CMD_WRITE_FW_BLOCK:
		synaptics_debug();
		progress = 100;
		strlcpy(command_str, "firmware", 10);
		break;
	case CMD_WRITE_LOCKDOWN_BLOCK:
		synaptics_debug();
		progress = 1;
		strlcpy(command_str, "lockdown", 10);
		break;
	default:
		synaptics_debug();
		progress = 1;
		strlcpy(command_str, "unknown", 10);
		break;
	}

	block_offset[1] |= (tpd_fwu->config_area << 5);

	retval = synaptics_touchpad_reg_write(rmi4_data,
			tpd_fwu->f34_fd.data_base_addr + BLOCK_NUMBER_OFFSET,
			block_offset,
			sizeof(block_offset));
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to write to block number registers\n",
				__func__);
		return retval;
	}
	synaptics_debug();
	for (block_num = 0; block_num < block_cnt; block_num++) {
		if (block_num % progress == 0)
			dev_info(rmi4_data->pdev->dev.parent,
				"%s: update %s %3d / %3d\n",
				__func__, command_str, block_num, block_cnt);

		retval = synaptics_touchpad_reg_write(rmi4_data,
				tpd_fwu->f34_fd.data_base_addr + tpd_fwu->blk_data_off,
				block_ptr,
				tpd_fwu->block_size);
		if (retval < 0) {
			dev_err(rmi4_data->pdev->dev.parent,
					"%s: Failed to write block data (block %d)\n",
					__func__, block_num);
			return retval;
		}
		synaptics_debug();
		retval = tpd_fwu_write_f34_command(command);
		if (retval < 0) {
			dev_err(rmi4_data->pdev->dev.parent,
					"%s: Failed to write command for block %d\n",
					__func__, block_num);
			return retval;
		}
		synaptics_debug();
		retval = tpd_fwu_wait_for_idle(WRITE_WAIT_MS);
		if (retval < 0) {
			dev_err(rmi4_data->pdev->dev.parent,
					"%s: Failed to wait for idle status (block %d)\n",
					__func__, block_num);
			return retval;
		}
		synaptics_debug();
		block_ptr += tpd_fwu->block_size;
	}

	dev_info(rmi4_data->pdev->dev.parent,
		"updated %d/%d blocks\n", block_num, block_cnt);

	return 0;
}

static int tpd_fwu_write_firmware(void)
{
	synaptics_debug();
	return tpd_fwu_write_blocks((unsigned char *)tpd_fwu->firmware_data,
		tpd_fwu->fw_block_count, CMD_WRITE_FW_BLOCK);
}

static int tpd_fwu_write_configuration(void)
{
	synaptics_debug();
	return tpd_fwu_write_blocks((unsigned char *)tpd_fwu->config_data,
		tpd_fwu->config_block_count, CMD_WRITE_CONFIG_BLOCK);
}

static int tpd_fwu_write_lockdown(void)
{
	synaptics_debug();
	return tpd_fwu_write_blocks((unsigned char *)tpd_fwu->lockdown_data,
		tpd_fwu->lockdown_block_count, CMD_WRITE_LOCKDOWN_BLOCK);
}

static int tpd_fwu_write_bootloader_id(void)
{
	int retval;
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;
	synaptics_debug();
	retval = synaptics_touchpad_reg_write(rmi4_data,
			tpd_fwu->f34_fd.data_base_addr + tpd_fwu->blk_data_off,
			tpd_fwu->bootloader_id,
			sizeof(tpd_fwu->bootloader_id));
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to write bootloader ID\n",
				__func__);
		return retval;
	}
	synaptics_debug();
	return 0;
}

static int tpd_fwu_enter_flash_prog(void)
{
	int retval;
	struct f01_device_status f01_device_status;
	struct f01_device_control f01_device_control;
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;
	synaptics_debug();
	retval = tpd_fwu_write_bootloader_id();
	if (retval < 0)
		return retval;
	synaptics_debug();
	retval = tpd_fwu_write_f34_command(CMD_ENABLE_FLASH_PROG);
	if (retval < 0)
		return retval;
	synaptics_debug();
	retval = tpd_fwu_wait_for_idle(ENABLE_WAIT_MS);
	if (retval < 0)
		return retval;
	synaptics_debug();
	if (!tpd_fwu->program_enabled) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Program enabled bit not set\n",
				__func__);
		return -EINVAL;
	}
	synaptics_debug();
	retval = tpd_fwu_scan_pdt();
	if (retval < 0)
		return retval;
	synaptics_debug();
	retval = tpd_fwu_read_f01_device_status(&f01_device_status);
	if (retval < 0)
		return retval;
	synaptics_debug();
	if (!f01_device_status.flash_prog) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Not in flash prog mode\n",
				__func__);
		return -EINVAL;
	}
	synaptics_debug();
	retval = tpd_fwu_read_f34_queries();
	if (retval < 0)
		return retval;
	synaptics_debug();
	retval = synaptics_touchpad_reg_read(rmi4_data,
			rmi4_data->f01_ctrl_base_addr,
			f01_device_control.data,
			sizeof(f01_device_control.data));
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to read F01 device control\n",
				__func__);
		return retval;
	}
	synaptics_debug();
	f01_device_control.nosleep = true;
	f01_device_control.sleep_mode = SLEEP_MODE_NORMAL;

	retval = synaptics_touchpad_reg_write(rmi4_data,
			rmi4_data->f01_ctrl_base_addr,
			f01_device_control.data,
			sizeof(f01_device_control.data));
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to write F01 device control\n",
				__func__);
		return retval;
	}
	synaptics_debug();
	return retval;
}

static int tpd_fwu_do_reflash(void)
{
	int retval;
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;
	synaptics_debug();
	retval = tpd_fwu_enter_flash_prog();
	if (retval < 0)
		return retval;

	dev_dbg(rmi4_data->pdev->dev.parent,
			"%s: Entered flash prog mode\n",
			__func__);
	synaptics_debug();
	retval = tpd_fwu_write_bootloader_id();
	if (retval < 0)
		return retval;
	synaptics_debug();
	dev_dbg(rmi4_data->pdev->dev.parent,
			"%s: Bootloader ID written\n",
			__func__);

	retval = tpd_fwu_write_f34_command(CMD_ERASE_ALL);
	if (retval < 0)
		return retval;
	synaptics_debug();
	dev_dbg(rmi4_data->pdev->dev.parent,
			"%s: Erase all command written\n",
			__func__);

	retval = tpd_fwu_wait_for_idle(ERASE_WAIT_MS);
	if (retval < 0)
		return retval;
	synaptics_debug();
	dev_dbg(rmi4_data->pdev->dev.parent,
			"%s: Idle status detected\n",
			__func__);

	if (tpd_fwu->firmware_data) {
		retval = tpd_fwu_write_firmware();
		if (retval < 0)
			return retval;
		pr_notice("%s: Firmware programmed\n", __func__);
	}
	synaptics_debug();
	if (tpd_fwu->config_data) {
		retval = tpd_fwu_write_configuration();
		if (retval < 0)
			return retval;
		pr_notice("%s: Configuration programmed\n", __func__);
	}
	synaptics_debug();
	return retval;
}

static int tpd_fwu_do_write_config(void)
{
	int retval;
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;

	retval = tpd_fwu_enter_flash_prog();
	if (retval < 0)
		return retval;
	synaptics_debug();
	dev_dbg(rmi4_data->pdev->dev.parent,
			"%s: Entered flash prog mode\n",
			__func__);

	if (tpd_fwu->config_area == PERM_CONFIG_AREA) {
		tpd_fwu->config_block_count = tpd_fwu->perm_config_block_count;
		goto write_config;
	}
	synaptics_debug();
	retval = tpd_fwu_write_bootloader_id();
	if (retval < 0)
		return retval;
	synaptics_debug();
	dev_dbg(rmi4_data->pdev->dev.parent,
			"%s: Bootloader ID written\n",
			__func__);

	switch (tpd_fwu->config_area) {
	case UI_CONFIG_AREA:
		retval = tpd_fwu_write_f34_command(CMD_ERASE_CONFIG);
		break;
	case BL_CONFIG_AREA:
		retval = tpd_fwu_write_f34_command(CMD_ERASE_BL_CONFIG);
		tpd_fwu->config_block_count = tpd_fwu->bl_config_block_count;
		break;
	case DISP_CONFIG_AREA:
		retval = tpd_fwu_write_f34_command(CMD_ERASE_DISP_CONFIG);
		tpd_fwu->config_block_count = tpd_fwu->disp_config_block_count;
		break;
	}
	if (retval < 0)
		return retval;
	synaptics_debug();
	dev_dbg(rmi4_data->pdev->dev.parent,
			"%s: Erase command written\n",
			__func__);

	retval = tpd_fwu_wait_for_idle(ERASE_WAIT_MS);
	if (retval < 0)
		return retval;
	synaptics_debug();
	dev_dbg(rmi4_data->pdev->dev.parent,
			"%s: Idle status detected\n",
			__func__);

write_config:
	retval = tpd_fwu_write_configuration();
	if (retval < 0)
		return retval;

	pr_notice("%s: Config written\n", __func__);

	return retval;
}

static int tpd_fwu_start_write_config(void)
{
	int retval;
	unsigned short block_count;
	struct image_header_data header;
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;

	switch (tpd_fwu->config_area) {
	case UI_CONFIG_AREA:
		block_count = tpd_fwu->config_block_count;
		break;
	case PERM_CONFIG_AREA:
		if (!tpd_fwu->has_perm_config)
			return -EINVAL;
		block_count = tpd_fwu->perm_config_block_count;
		break;
	case BL_CONFIG_AREA:
		if (!tpd_fwu->has_bl_config)
			return -EINVAL;
		block_count = tpd_fwu->bl_config_block_count;
		break;
	case DISP_CONFIG_AREA:
		if (!tpd_fwu->has_disp_config)
			return -EINVAL;
		block_count = tpd_fwu->disp_config_block_count;
		break;
	default:
		return -EINVAL;
	}

	if (tpd_fwu->ext_data_source)
		tpd_fwu->config_data = tpd_fwu->ext_data_source;
	else
		return -EINVAL;

	tpd_fwu->config_size = tpd_fwu->block_size * block_count;

	/* Jump to the config area if given a packrat image */
	if ((tpd_fwu->config_area == UI_CONFIG_AREA) &&
			(tpd_fwu->config_size != tpd_fwu->image_size)) {
		parse_header(&header, tpd_fwu->ext_data_source);

		if (header.config_size) {
			tpd_fwu->config_data = tpd_fwu->ext_data_source +
					FW_IMAGE_OFFSET +
					header.firmware_size;
		} else {
			return -EINVAL;
		}
	}

	pr_notice("%s: Start of write config process\n", __func__);

	retval = tpd_fwu_do_write_config();
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to write config\n",
				__func__);
	}

	rmi4_data->reset_device(rmi4_data);

	pr_notice("%s: End of write config process\n", __func__);

	return retval;
}

static int tpd_fwu_do_read_config(void)
{
	int retval;
	unsigned char block_offset[] = {0, 0};
	unsigned short block_num;
	unsigned short block_count;
	unsigned short index = 0;
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;

	retval = tpd_fwu_enter_flash_prog();
	if (retval < 0)
		goto exit;

	dev_dbg(rmi4_data->pdev->dev.parent,
			"%s: Entered flash prog mode\n",
			__func__);

	switch (tpd_fwu->config_area) {
	case UI_CONFIG_AREA:
		block_count = tpd_fwu->config_block_count;
		break;
	case PERM_CONFIG_AREA:
		if (!tpd_fwu->has_perm_config) {
			retval = -EINVAL;
			goto exit;
		}
		block_count = tpd_fwu->perm_config_block_count;
		break;
	case BL_CONFIG_AREA:
		if (!tpd_fwu->has_bl_config) {
			retval = -EINVAL;
			goto exit;
		}
		block_count = tpd_fwu->bl_config_block_count;
		break;
	case DISP_CONFIG_AREA:
		if (!tpd_fwu->has_disp_config) {
			retval = -EINVAL;
			goto exit;
		}
		block_count = tpd_fwu->disp_config_block_count;
		break;
	default:
		retval = -EINVAL;
		goto exit;
	}

	tpd_fwu->config_size = tpd_fwu->block_size * block_count;

	kfree(tpd_fwu->read_config_buf);
	tpd_fwu->read_config_buf = kzalloc(tpd_fwu->config_size, GFP_KERNEL);
	if (!tpd_fwu->read_config_buf) {
		dev_err(rmi4_data->pdev->dev.parent,
			"%s: Failed to alloc memory for config buffer\n",
			__func__);
		retval = -ENOMEM;
		goto exit;
	}

	block_offset[1] |= (tpd_fwu->config_area << 5);

	retval = synaptics_touchpad_reg_write(rmi4_data,
			tpd_fwu->f34_fd.data_base_addr + BLOCK_NUMBER_OFFSET,
			block_offset,
			sizeof(block_offset));
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to write to block number registers\n",
				__func__);
		goto exit;
	}

	for (block_num = 0; block_num < block_count; block_num++) {
		retval = tpd_fwu_write_f34_command(CMD_READ_CONFIG_BLOCK);
		if (retval < 0) {
			dev_err(rmi4_data->pdev->dev.parent,
					"%s: Failed to write read config command\n",
					__func__);
			goto exit;
		}

		retval = tpd_fwu_wait_for_idle(WRITE_WAIT_MS);
		if (retval < 0) {
			dev_err(rmi4_data->pdev->dev.parent,
					"%s: Failed to wait for idle status\n",
					__func__);
			goto exit;
		}

		retval = synaptics_touchpad_reg_read(rmi4_data,
				tpd_fwu->f34_fd.data_base_addr + tpd_fwu->blk_data_off,
				&tpd_fwu->read_config_buf[index],
				tpd_fwu->block_size);
		if (retval < 0) {
			dev_err(rmi4_data->pdev->dev.parent,
					"%s: Failed to read block data (block %d)\n",
					__func__, block_num);
			goto exit;
		}

		index += tpd_fwu->block_size;
	}

exit:
	rmi4_data->reset_device(rmi4_data);

	return retval;
}

static int tpd_fwu_do_lockdown(void)
{
	int retval;
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;
	synaptics_debug();
	retval = tpd_fwu_enter_flash_prog();
	if (retval < 0)
		return retval;
	synaptics_debug();
	retval = synaptics_touchpad_reg_read(rmi4_data,
			tpd_fwu->f34_fd.query_base_addr + tpd_fwu->properties_off,
			&tpd_fwu->flash_properties,
			sizeof(tpd_fwu->flash_properties));
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to read flash properties\n",
				__func__);
		return retval;
	}
	synaptics_debug();
	if ((tpd_fwu->flash_properties & UNLOCKED) == 0) {
		dev_info(rmi4_data->pdev->dev.parent,
				"%s: Device already locked down\n",
				__func__);
		return retval;
	}
	synaptics_debug();
	retval = tpd_fwu_write_lockdown();
	if (retval < 0)
		return retval;

	pr_notice("%s: Lockdown programmed\n", __func__);

	return retval;
}

static int tpd_fwu_start_reflash(void)
{
	int retval = 0;
	enum flash_area flash_area;
	struct image_header_data header;
	struct f01_device_status f01_device_status;
	const unsigned char *fw_image;
	const struct firmware *fw_entry = NULL;
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;

	if (rmi4_data->sensor_sleep) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Sensor sleeping\n",
				__func__);
		return -ENODEV;
	}

	rmi4_data->stay_awake = true;

	pr_notice("%s: Start of reflash process\n", __func__);

	if (tpd_fwu->ext_data_source) {
		fw_image = tpd_fwu->ext_data_source;
	} else {
		dev_dbg(rmi4_data->pdev->dev.parent,
				"%s: Requesting firmware image %s\n",
				__func__, tpd_fwu->image_name);

		retval = request_firmware(&fw_entry, tpd_fwu->image_name,
				rmi4_data->pdev->dev.parent);
		if (retval != 0) {
			dev_err(rmi4_data->pdev->dev.parent,
					"%s: Firmware image %s not available\n",
					__func__, tpd_fwu->image_name);
			rmi4_data->stay_awake = false;
			return retval;
		}

		dev_dbg(rmi4_data->pdev->dev.parent,
				"%s: Firmware image size = %zu\n",
				__func__, fw_entry->size);

		fw_image = fw_entry->data;
	}

	parse_header(&header, fw_image);

	if (tpd_fwu->bl_version != header.bootloader_version) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Bootloader version mismatch\n",
				__func__);
		retval = -EINVAL;
		goto exit;
	}

	retval = tpd_fwu_read_f01_device_status(&f01_device_status);
	if (retval < 0)
		goto exit;

	if (f01_device_status.flash_prog) {
		dev_info(rmi4_data->pdev->dev.parent,
				"%s: In flash prog mode\n",
				__func__);
		tpd_fwu->in_flash_prog_mode = true;
	} else {
		tpd_fwu->in_flash_prog_mode = false;
	}

	if (tpd_fwu->do_lockdown) {
		switch (tpd_fwu->bl_version) {
		case V5:
		case V6:
			tpd_fwu->lockdown_data = fw_image + LOCKDOWN_OFFSET;
			tpd_fwu->lockdown_block_count = LOCKDOWN_BLOCK_COUNT;
			retval = tpd_fwu_do_lockdown();
			if (retval < 0) {
				dev_err(rmi4_data->pdev->dev.parent,
						"%s: Failed to do lockdown\n",
						__func__);
			}
		default:
			break;
		}
	}

	if (header.firmware_size)
		tpd_fwu->firmware_data = fw_image + FW_IMAGE_OFFSET;
	if (header.config_size) {
		tpd_fwu->config_data = fw_image + FW_IMAGE_OFFSET +
				header.firmware_size;
	}

	flash_area = tpd_fwu_go_nogo(&header);
	switch (flash_area) {
	case UI_FIRMWARE:
		retval = tpd_fwu_do_reflash();
		break;
	case CONFIG_AREA:
		retval = tpd_fwu_do_write_config();
		break;
	case NONE:
	default:
		goto exit;
	}

	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to do reflash\n",
				__func__);
	}

exit:
	rmi4_data->reset_device(rmi4_data);

	if (fw_entry)
		release_firmware(fw_entry);

	pr_notice("%s: End of reflash process\n", __func__);

	rmi4_data->stay_awake = false;

	return retval;
}

int synaptics_tpd_fw_updater(unsigned char *fw_data)
{
	int retval;
	synaptics_debug();
	if (!tpd_fwu)
		return -ENODEV;
	synaptics_debug();
	if (!tpd_fwu->initialized)
		return -ENODEV;
	synaptics_debug();
	tpd_fwu->rmi4_data->fw_updating = true;
	if (tpd_fwu->rmi4_data->suspended == true) {
		tpd_fwu->rmi4_data->fw_updating = false;
		dev_err(tpd_fwu->rmi4_data->pdev->dev.parent,
			"Cannot start fw upgrade: Device is in suspend\n");
		return -EBUSY;
	}
	synaptics_debug();
	tpd_fwu->ext_data_source = fw_data;
	tpd_fwu->config_area = UI_CONFIG_AREA;

	retval = tpd_fwu_start_reflash();

	tpd_fwu->rmi4_data->fw_updating = false;
	synaptics_debug();
	return retval;
}
EXPORT_SYMBOL(synaptics_tpd_fw_updater);

static ssize_t tpd_fwu_sysfs_show_image(struct file *data_file,
		struct kobject *kobj, struct bin_attribute *attributes,
		char *buf, loff_t pos, size_t count)
{
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;
	ssize_t retval;

	if (!mutex_trylock(&tpd_fwu_sysfs_mutex))
		return -EBUSY;

	if (count < tpd_fwu->config_size) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Not enough space (%zu bytes) in buffer\n",
				__func__, count);
		retval = -EINVAL;
		goto show_image_exit;
	}

	memcpy(buf, tpd_fwu->read_config_buf, tpd_fwu->config_size);
	retval = tpd_fwu->config_size;
show_image_exit:
	mutex_unlock(&tpd_fwu_sysfs_mutex);
	return retval;
}

static ssize_t tpd_fwu_sysfs_store_image(struct file *data_file,
		struct kobject *kobj, struct bin_attribute *attributes,
		char *buf, loff_t pos, size_t count)
{
	ssize_t retval;

	if (!mutex_trylock(&tpd_fwu_sysfs_mutex))
		return -EBUSY;

	if (count > (tpd_fwu->image_size - tpd_fwu->data_pos)) {
		dev_err(tpd_fwu->rmi4_data->pdev->dev.parent,
				"%s: Not enough space in buffer\n",
				__func__);
		retval = -EINVAL;
		goto exit;
	}

	if (!tpd_fwu->ext_data_source) {
		dev_err(tpd_fwu->rmi4_data->pdev->dev.parent,
				"%s: Need to set imagesize\n",
				__func__);
		retval = -EINVAL;
		goto exit;
	}

	memcpy((void *)(&tpd_fwu->ext_data_source[tpd_fwu->data_pos]),
			(const void *)buf,
			count);

	tpd_fwu->data_pos += count;

exit:
	mutex_unlock(&tpd_fwu_sysfs_mutex);
	return count;
}

static ssize_t tpd_fwu_sysfs_force_reflash_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	ssize_t retval;
	unsigned int input;
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;

	if (!mutex_trylock(&tpd_fwu_sysfs_mutex))
		return -EBUSY;

	if (sscanf(buf, "%u", &input) != 1) {
		retval = -EINVAL;
		goto exit;
	}

	if (input != 1) {
		retval = -EINVAL;
		goto exit;
	}

	if (LOCKDOWN)
		tpd_fwu->do_lockdown = true;

	tpd_fwu->force_update = true;
	retval = synaptics_tpd_fw_updater(tpd_fwu->ext_data_source);
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to do reflash\n",
				__func__);
		goto exit;
	}

	retval = count;
exit:
	kfree(tpd_fwu->ext_data_source);
	tpd_fwu->ext_data_source = NULL;
	tpd_fwu->force_update = FORCE_UPDATE;
	tpd_fwu->do_lockdown = DO_LOCKDOWN;
	tpd_fwu->data_pos = 0;
	tpd_fwu->image_size = 0;
	mutex_unlock(&tpd_fwu_sysfs_mutex);
	return retval;
}

static ssize_t tpd_fwu_sysfs_do_reflash_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int retval;
	unsigned int input;
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;

	if (!mutex_trylock(&tpd_fwu_sysfs_mutex))
		return -EBUSY;

	if (sscanf(buf, "%u", &input) != 1) {
		retval = -EINVAL;
		goto exit;
	}

	if (input & LOCKDOWN) {
		tpd_fwu->do_lockdown = true;
		input &= ~LOCKDOWN;
	}

	if ((input != NORMAL) && (input != FORCE)) {
		retval = -EINVAL;
		goto exit;
	}

	if (input == FORCE)
		tpd_fwu->force_update = true;

	retval = synaptics_tpd_fw_updater(tpd_fwu->ext_data_source);
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to do reflash\n",
				__func__);
		goto exit;
	}

	retval = count;

exit:
	kfree(tpd_fwu->ext_data_source);
	tpd_fwu->ext_data_source = NULL;
	tpd_fwu->force_update = FORCE_UPDATE;
	tpd_fwu->do_lockdown = DO_LOCKDOWN;
	tpd_fwu->data_pos = 0;
	tpd_fwu->image_size = 0;
	mutex_unlock(&tpd_fwu_sysfs_mutex);
	return retval;
}

static ssize_t tpd_fwu_sysfs_write_config_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int retval;
	unsigned int input;
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;

	if (!mutex_trylock(&tpd_fwu_sysfs_mutex))
		return -EBUSY;

	if (sscanf(buf, "%u", &input) != 1) {
		retval = -EINVAL;
		goto exit;
	}

	if (input != 1) {
		retval = -EINVAL;
		goto exit;
	}

	retval = tpd_fwu_start_write_config();
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to write config\n",
				__func__);
		goto exit;
	}

	retval = count;

exit:
	kfree(tpd_fwu->ext_data_source);
	tpd_fwu->ext_data_source = NULL;
	tpd_fwu->data_pos = 0;
	tpd_fwu->image_size = 0;
	mutex_unlock(&tpd_fwu_sysfs_mutex);
	return retval;
}

static ssize_t tpd_fwu_sysfs_read_config_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int retval;
	unsigned int input;
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;

	if (sscanf(buf, "%u", &input) != 1)
		return -EINVAL;

	if (input != 1)
		return -EINVAL;

	if (!mutex_trylock(&tpd_fwu_sysfs_mutex))
		return -EBUSY;
	retval = tpd_fwu_do_read_config();
	mutex_unlock(&tpd_fwu_sysfs_mutex);

	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to read config\n",
				__func__);
		return retval;
	}

	return count;
}

static ssize_t tpd_fwu_sysfs_config_area_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int retval;
	unsigned long config_area;

	retval = sstrtoul(buf, 10, &config_area);
	if (retval)
		return retval;

	if (!mutex_trylock(&tpd_fwu_sysfs_mutex))
		return -EBUSY;
	tpd_fwu->config_area = config_area;
	mutex_unlock(&tpd_fwu_sysfs_mutex);

	return count;
}

static ssize_t tpd_fwu_sysfs_image_name_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	ssize_t retval;

	if (!mutex_trylock(&tpd_fwu_sysfs_mutex))
		return -EBUSY;
	if (strnlen(tpd_fwu->rmi4_data->fw_name, SYNA_FW_NAME_MAX_LEN) > 0)
		retval = snprintf(buf, PAGE_SIZE, "%s\n",
					tpd_fwu->rmi4_data->fw_name);
	else
		retval = snprintf(buf, PAGE_SIZE, "No firmware name given\n");
	mutex_unlock(&tpd_fwu_sysfs_mutex);
	return retval;
}

static ssize_t tpd_fwu_sysfs_image_name_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	ssize_t retval;

	if (!mutex_trylock(&tpd_fwu_sysfs_mutex))
		return -EBUSY;
	retval = sscanf(buf, "%49s", tpd_fwu->image_name);
	mutex_unlock(&tpd_fwu_sysfs_mutex);

	if (retval != 1)
		return -EINVAL;

	return count;
}

static ssize_t tpd_fwu_sysfs_image_size_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int retval;
	unsigned long size;
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;

	if (!mutex_trylock(&tpd_fwu_sysfs_mutex))
		return -EBUSY;

	retval = sstrtoul(buf, 10, &size);
	if (retval)
		goto exit;

	tpd_fwu->image_size = size;
	tpd_fwu->data_pos = 0;

	kfree(tpd_fwu->ext_data_source);
	tpd_fwu->ext_data_source = kzalloc(tpd_fwu->image_size, GFP_KERNEL);
	if (!tpd_fwu->ext_data_source) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to alloc mem for image data\n",
				__func__);
		retval = -ENOMEM;
		goto exit;
	}

	retval = count;
exit:
	mutex_unlock(&tpd_fwu_sysfs_mutex);
	return retval;
}

static ssize_t tpd_fwu_sysfs_block_size_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%u\n", tpd_fwu->block_size);
}

static ssize_t tpd_fwu_sysfs_firmware_block_count_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%u\n", tpd_fwu->fw_block_count);
}

static ssize_t tpd_fwu_sysfs_configuration_block_count_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%u\n", tpd_fwu->config_block_count);
}

static ssize_t tpd_fwu_sysfs_perm_config_block_count_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%u\n", tpd_fwu->perm_config_block_count);
}

static ssize_t tpd_fwu_sysfs_bl_config_block_count_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%u\n", tpd_fwu->bl_config_block_count);
}

static ssize_t tpd_fwu_sysfs_disp_config_block_count_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%u\n", tpd_fwu->disp_config_block_count);
}

static ssize_t tpd_fwu_sysfs_config_id_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;
	unsigned char config_id[4];
	int retval;

	/* device config id */
	retval = synaptics_touchpad_reg_read(rmi4_data,
				tpd_fwu->f34_fd.ctrl_base_addr,
				config_id,
				sizeof(config_id));
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to read device config ID\n",
				__func__);
		return retval;
	}

	return snprintf(buf, PAGE_SIZE, "%d.%d.%d.%d\n",
		config_id[0], config_id[1], config_id[2], config_id[3]);
}

static ssize_t tpd_fwu_sysfs_package_id_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	int retval;
	unsigned char package_id[PACKAGE_ID_SIZE];
	struct synaptics_rmi4_data *rmi4_data = tpd_fwu->rmi4_data;

	/* read device package id */
	retval = synaptics_touchpad_reg_read(rmi4_data,
			rmi4_data->f01_query_base_addr + F01_PACKAGE_ID_OFFSET,
			package_id,
			sizeof(package_id));

	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to read device package ID\n",
				__func__);
		return retval;
	}

	return snprintf(buf, PAGE_SIZE, "%d rev %d\n",
			(package_id[1] << 8) | package_id[0],
			(package_id[3] << 8) | package_id[2]);
}

static void synaptics_tpd_fwu_attn(struct synaptics_rmi4_data *rmi4_data,
		unsigned char intr_mask)
{
	synaptics_debug();
	if (!tpd_fwu)
		return;
	synaptics_debug();
	if (tpd_fwu->intr_mask & intr_mask)
		tpd_fwu_read_f34_flash_status();

	return;
}

/**
 * force update fwu
 */
static void synaptics_tpd_fwu_update_work(struct work_struct *work)
{
    struct synaptics_tpd_fwu_handle *tpd_fwu_handle =
        container_of(to_delayed_work(work), struct synaptics_tpd_fwu_handle, tpd_fwu_work);
    
    struct synaptics_rmi4_data *rmi4_data = tpd_fwu_handle->rmi4_data;
    unsigned char config_id[4];
    int retval;
	bool config_empty = false;
    synaptics_debug();

    retval = synaptics_touchpad_reg_read(rmi4_data,
                tpd_fwu_handle->f34_fd.ctrl_base_addr,config_id,sizeof(config_id));
    if (retval < 0) {
        dev_err(rmi4_data->pdev->dev.parent,"%s: Failed to read device config ID\n", __func__);
        return;
    }
    
    dev_err(rmi4_data->pdev->dev.parent,
            "%s: Device config ID = 0x%02x 0x%02x 0x%02x 0x%02x\n",
            __func__,config_id[0], config_id[1], config_id[2], config_id[3]);

	//1.49.80.22
    if (config_id[0] == 0x01 && config_id[1] == 0x31 && config_id[2] == 0x50 && config_id[3] == 0x16){ 
        config_empty = true;
	}
		
	if (config_empty) {
        dev_err(rmi4_data->pdev->dev.parent, "%s: Config ID is right, skip firmware update\n", __func__);
        return;
    }
	//force update
	if (!mutex_trylock(&tpd_fwu_sysfs_mutex))
		return ;

	if (LOCKDOWN)
		tpd_fwu->do_lockdown = true;

	tpd_fwu->force_update = true;
	retval = synaptics_tpd_fw_updater(tpd_fwu->ext_data_source);
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,"%s: Failed to do reflash\n",__func__);
		goto exit;
	}
	synaptics_debug();
	
	return ;
exit:
	kfree(tpd_fwu->ext_data_source);
	tpd_fwu->ext_data_source = NULL;
	tpd_fwu->force_update = FORCE_UPDATE;
	tpd_fwu->do_lockdown = DO_LOCKDOWN;
	tpd_fwu->data_pos = 0;
	tpd_fwu->image_size = 0;
	mutex_unlock(&tpd_fwu_sysfs_mutex);
	return ;	
}

static int synaptics_tpd_fwu_init(struct synaptics_rmi4_data *rmi4_data)
{
	int retval;
	unsigned char attr_count;
	struct pdt_properties pdt_props;
	synaptics_debug();
	tpd_fwu = kzalloc(sizeof(*tpd_fwu), GFP_KERNEL);
	if (!tpd_fwu) {
		dev_err(rmi4_data->pdev->dev.parent,"%s: Failed to alloc mem for tpd_fwu\n",__func__);
		retval = -ENOMEM;
		goto exit;
	}
	synaptics_debug();
	tpd_fwu->image_name = rmi4_data->fw_name;

	tpd_fwu->rmi4_data = rmi4_data;

	retval = synaptics_touchpad_reg_read(rmi4_data,PDT_PROPS,pdt_props.data,sizeof(pdt_props.data));
	if (retval < 0) {
		dev_dbg(rmi4_data->pdev->dev.parent,"%s: Failed to read PDT properties, assuming 0x00\n",__func__);
	} else if (pdt_props.has_bsr) {
		dev_err(rmi4_data->pdev->dev.parent,"%s: Reflash for LTS not currently supported\n",__func__);
		retval = -ENODEV;
		goto exit_free_tpd_fwu;
	}
	synaptics_debug();
	retval = tpd_fwu_scan_pdt();
	if (retval < 0)
		goto exit_free_tpd_fwu;
	synaptics_debug();
	tpd_fwu->productinfo1 = rmi4_data->rmi4_mod_info.product_info[0];
	tpd_fwu->productinfo2 = rmi4_data->rmi4_mod_info.product_info[1];
	memcpy(tpd_fwu->product_id, rmi4_data->rmi4_mod_info.product_id_string,
			SYNAPTICS_RMI4_PRODUCT_ID_SIZE);
	tpd_fwu->product_id[SYNAPTICS_RMI4_PRODUCT_ID_SIZE] = 0;

	INIT_DELAYED_WORK(&tpd_fwu->tpd_fwu_work, synaptics_tpd_fwu_update_work);

	dev_err(rmi4_data->pdev->dev.parent,
			"%s: F01 product info: 0x%04x 0x%04x\n",
			__func__, tpd_fwu->productinfo1, tpd_fwu->productinfo2);
	dev_err(rmi4_data->pdev->dev.parent,
			"%s: F01 product ID: %s\n",
			__func__, tpd_fwu->product_id);

	retval = tpd_fwu_read_f34_queries();
	if (retval < 0)
		goto exit_free_tpd_fwu;
	synaptics_debug();
	tpd_fwu->force_update = FORCE_UPDATE;
	tpd_fwu->do_lockdown = DO_LOCKDOWN;
	tpd_fwu->initialized = true;

	retval = sysfs_create_bin_file(&rmi4_data->input_dev->dev.kobj,&dev_attr_data);
	if (retval < 0) {
		dev_err(rmi4_data->pdev->dev.parent,
				"%s: Failed to create sysfs bin file\n",
				__func__);
		goto exit_free_tpd_fwu;
	}

	for (attr_count = 0; attr_count < ARRAY_SIZE(attrs); attr_count++) {
		retval = sysfs_create_file(&rmi4_data->input_dev->dev.kobj,
				&attrs[attr_count].attr);
		if (retval < 0) {
			dev_err(rmi4_data->pdev->dev.parent,
					"%s: Failed to create sysfs attributes\n",
					__func__);
			retval = -ENODEV;
			goto exit_remove_attrs;
		}
	}
	synaptics_debug();
	schedule_delayed_work(&tpd_fwu->tpd_fwu_work, msecs_to_jiffies(2000));
	return 0;

exit_remove_attrs:
	for (attr_count--; attr_count >= 0; attr_count--) {
		sysfs_remove_file(&rmi4_data->input_dev->dev.kobj,
				&attrs[attr_count].attr);
	}

	sysfs_remove_bin_file(&rmi4_data->input_dev->dev.kobj, &dev_attr_data);

exit_free_tpd_fwu:
	kfree(tpd_fwu);
	tpd_fwu = NULL;

exit:
	return retval;
}

static void synaptics_tpd_fwu_remove(struct synaptics_rmi4_data *rmi4_data)
{
	unsigned char attr_count;

	if (!tpd_fwu)
		goto exit;

	cancel_delayed_work_sync(&tpd_fwu->tpd_fwu_work);

	for (attr_count = 0; attr_count < ARRAY_SIZE(attrs); attr_count++) {
		sysfs_remove_file(&rmi4_data->input_dev->dev.kobj,&attrs[attr_count].attr);
	}

	sysfs_remove_bin_file(&rmi4_data->input_dev->dev.kobj, &dev_attr_data);

	kfree(tpd_fwu->read_config_buf);
	kfree(tpd_fwu);
	tpd_fwu = NULL;

exit:
	complete(&tpd_fwu_remove_complete);

	return;
}

static struct synaptics_rmi4_exp_fn tpd_fwu_module = {
	.fn_type = RMI_FW_UPDATER,
	.init = synaptics_tpd_fwu_init,
	.remove = synaptics_tpd_fwu_remove,
	.reset = NULL,
	.reinit = NULL,
	.early_suspend = NULL,
	.suspend = NULL,
	.resume = NULL,
	.late_resume = NULL,
	.attn = synaptics_tpd_fwu_attn,
};

static int __init touchpad_fw_update_module_init(void)
{
	synaptics_debug();
	synaptics_touchpad_new_function(&tpd_fwu_module,true);
	synaptics_debug();
	return 0;
}

static void __exit touchpad_fw_update_module_exit(void)
{
	synaptics_touchpad_new_function(&tpd_fwu_module,false);
	synaptics_debug();
	wait_for_completion(&tpd_fwu_remove_complete);

	return;
}

module_init(touchpad_fw_update_module_init);
module_exit(touchpad_fw_update_module_exit);

MODULE_AUTHOR("Synaptics, Inc.");
MODULE_DESCRIPTION("Synaptics DSX FW Update Module");
MODULE_LICENSE("GPL v2");
