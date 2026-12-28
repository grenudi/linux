// SPDX-License-Identifier: GPL-2.0-only
/*
 * HTC radio shared memory item
 *
 * The bootloader of HTC-built Qualcomm phones (the Google Pixel 2 among them)
 * describes the phone's radio in /chosen/radio. The modem firmware reads the
 * same values from a vendor item of the shared memory and stays in its
 * factory test mode when the item is not there. Write the item once, before
 * the modem is started; shared memory items are never freed, so it stays
 * through modem restarts.
 */

#include <linux/build_bug.h>
#include <linux/err.h>
#include <linux/minmax.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/soc/qcom/smem.h>
#include <linux/string.h>
#include <linux/types.h>

#define HTC_RADIO_SMEM_ITEM	134
#define HTC_RADIO_SMEM_SIZE	2048
#define HTC_RADIO_SMEM_VERSION	0x20170119

/**
 * struct htc_radio_smem - the radio item as the modem reads it
 * @version: layout version, HTC_RADIO_SMEM_VERSION
 * @size: size of the item, HTC_RADIO_SMEM_SIZE
 * @pid: htc_smem_pid of /chosen/radio
 * @app_run_mode: htc_smem_app_run_mode of /chosen/radio
 * @rom_version: htc_rom_ver of /chosen/radio
 * @sku_id: sku_id of /chosen/radio
 * @factory_reset: htc_smem_factory_reset of /chosen/radio
 * @flag: htc_smem_radio_dbg_flag of /chosen/radio
 * @reserved: zero
 */
struct htc_radio_smem {
	__le32 version;
	__le32 size;
	__le32 pid;
	__le32 app_run_mode;
	u8 rom_version[16];
	u8 sku_id[48];
	__le32 factory_reset;
	__le32 flag;
	u8 reserved[1960];
} __packed;
static_assert(sizeof(struct htc_radio_smem) == HTC_RADIO_SMEM_SIZE);

/* A property the bootloader did not write reads as zero. */
static __le32 htc_radio_cell(const struct device_node *np, const char *name)
{
	u32 value = 0;

	of_property_read_u32(np, name, &value);

	return cpu_to_le32(value);
}

static void htc_radio_bytes(const struct device_node *np, const char *name,
			    u8 *to, size_t size)
{
	const void *from;
	int len;

	from = of_get_property(np, name, &len);
	if (from && len > 0)
		memcpy(to, from, min_t(size_t, len, size));
}

static void htc_radio_smem_fill(struct htc_radio_smem *item,
				const struct device_node *radio)
{
	memset(item, 0, sizeof(*item));

	item->version = cpu_to_le32(HTC_RADIO_SMEM_VERSION);
	item->size = cpu_to_le32(HTC_RADIO_SMEM_SIZE);
	item->pid = htc_radio_cell(radio, "htc_smem_pid");
	item->app_run_mode = htc_radio_cell(radio, "htc_smem_app_run_mode");
	htc_radio_bytes(radio, "htc_rom_ver", item->rom_version,
			sizeof(item->rom_version));
	htc_radio_bytes(radio, "sku_id", item->sku_id, sizeof(item->sku_id));
	item->factory_reset = htc_radio_cell(radio, "htc_smem_factory_reset");
	item->flag = htc_radio_cell(radio, "htc_smem_radio_dbg_flag");
}

static int htc_radio_smem_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct htc_radio_smem *item;
	struct device_node *radio;
	size_t size;
	int ret;

	radio = of_find_node_by_path("/chosen/radio");
	if (!radio)
		return dev_err_probe(dev, -ENODEV, "no /chosen/radio\n");

	ret = qcom_smem_alloc(QCOM_SMEM_HOST_ANY, HTC_RADIO_SMEM_ITEM,
			      HTC_RADIO_SMEM_SIZE);
	if (ret < 0 && ret != -EEXIST) {
		ret = dev_err_probe(dev, ret, "unable to allocate the radio item\n");
		goto put_radio;
	}

	item = qcom_smem_get(QCOM_SMEM_HOST_ANY, HTC_RADIO_SMEM_ITEM, &size);
	if (IS_ERR(item)) {
		ret = dev_err_probe(dev, PTR_ERR(item), "unable to get the radio item\n");
		goto put_radio;
	}
	if (size != HTC_RADIO_SMEM_SIZE) {
		ret = dev_err_probe(dev, -EINVAL, "the radio item has %zu bytes, not %d\n",
				    size, HTC_RADIO_SMEM_SIZE);
		goto put_radio;
	}

	htc_radio_smem_fill(item, radio);
	dev_info(dev, "radio item written: pid %#x, run mode %u\n",
		 le32_to_cpu(item->pid), le32_to_cpu(item->app_run_mode));
	ret = 0;

put_radio:
	of_node_put(radio);

	return ret;
}

static const struct of_device_id htc_radio_smem_of_match[] = {
	{ .compatible = "htc,htc_radio_smem" },
	{}
};
MODULE_DEVICE_TABLE(of, htc_radio_smem_of_match);

static struct platform_driver htc_radio_smem_driver = {
	.probe = htc_radio_smem_probe,
	.driver = {
		.name = "htc-radio-smem",
		.of_match_table = htc_radio_smem_of_match,
		.suppress_bind_attrs = true,
	},
};
module_platform_driver(htc_radio_smem_driver);

MODULE_DESCRIPTION("HTC radio shared memory item");
MODULE_LICENSE("GPL");
