/*
 * Synaptics DSX touchscreen driver
 *
 * Copyright (C) 2012 Synaptics Incorporated
 *
 * Copyright (C) 2012 Alexandra Chin <alexandra.chin@tw.synaptics.com>
 * Copyright (C) 2012 Scott Lin <scott.lin@tw.synaptics.com>
 * Copyright (c) 2014, 2016, The Linux Foundation. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */
#ifndef _SYNAPTICS_TOUCHPAD_RMI4_H_
#define _SYNAPTICS_TOUCHPAD_RMI4_H_

#include <linux/version.h>
#include <linux/debugfs.h>
//#include <linux/input/synaptics_dsx_v2.h>
//#include "../synaptics_dsx_v2.h"
#include "../synaptics_common_v2.h"
#if defined(CONFIG_FB)
#include <linux/notifier.h>
#include <linux/fb.h>
#elif defined(CONFIG_HAS_EARLYSUSPEND)
#include <linux/earlysuspend.h>
#endif
#if defined(CONFIG_SECURE_TOUCH)
#include <linux/completion.h>
#include <linux/atomic.h>
#include <linux/clk.h>
#endif

#define PAD_PLATFORM_DRIVER_NAME "synaptics_touchpad"
#define PAD_I2C_DRIVER_NAME "synaptics_touchpad_i2c"
#define PAD_SPI_DRIVER_NAME "synaptics_touchpad_spi"

int synaptics_touchpad_bus_init(void);

void synaptics_touchpad_bus_exit(void);

void synaptics_touchpad_new_function(struct synaptics_rmi4_exp_fn *exp_fn,bool insert);

int synaptics_touchpad_fw_updater(unsigned char *fw_data);

int synaptics_touchpad_get_dt_coords(struct device *dev, char *name,
				struct synaptics_dsx_board_data *pdata,
				struct device_node *node);

static inline int synaptics_touchpad_reg_read(
		struct synaptics_rmi4_data *rmi4_data,
		unsigned short addr,
		unsigned char *data,
		unsigned short len)
{
	return rmi4_data->hw_if->bus_access->read(rmi4_data, addr, data, len);
}

static inline int synaptics_touchpad_reg_write(
		struct synaptics_rmi4_data *rmi4_data,
		unsigned short addr,
		unsigned char *data,
		unsigned short len)
{
	return rmi4_data->hw_if->bus_access->write(rmi4_data, addr, data, len);
}

#if defined(CONFIG_SECURE_TOUCH)
static inline int synaptics_touchpad_bus_get(struct synaptics_rmi4_data *rmi4_data)
{
	return rmi4_data->hw_if->bus_access->get(rmi4_data);
}
static inline void synaptics_touchpad_bus_put(struct synaptics_rmi4_data *rmi4_data)
{
	rmi4_data->hw_if->bus_access->put(rmi4_data);
}
#endif

static inline ssize_t synaptics_touchpad_store_error(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	dev_warn(dev, "%s Attempted to write to read-only attribute %s\n",
			__func__, attr->attr.name);
	return -EPERM;
}

#endif
