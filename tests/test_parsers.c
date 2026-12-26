/* SPDX-License-Identifier: MIT */
/*
 * test_parsers.c - Unit tests for PDO, VDO, SVID, and USB descriptor parsers
 */

#include "sysfs_util.h"
#include "typec.h"
#include "usb_desc.h"
#include "usbrep.h"

#include <stdio.h>
#include <string.h>

static int failures;

static void expect_true(bool cond, const char *msg)
{
	if (!cond) {
		fprintf(stderr, "FAIL: %s\n", msg);
		failures++;
	}
}

static void expect_streq(const char *got, const char *want, const char *msg)
{
	if (!got || strcmp(got, want) != 0) {
		fprintf(stderr, "FAIL: %s\n  got:  %s\n  want: %s\n",
			msg, got ? got : "(null)", want);
		failures++;
	}
}

static void expect_contains(const char *hay, const char *needle,
			    const char *msg)
{
	if (!hay || !strstr(hay, needle)) {
		fprintf(stderr, "FAIL: %s\n  hay:  %s\n  need: %s\n",
			msg, hay ? hay : "(null)", needle);
		failures++;
	}
}

static void test_pdo_labels(void)
{
	struct usbrep_pdo_info p;
	char buf[USBREP_STR_LONG];

	memset(&p, 0, sizeof(p));
	snprintf(p.direction, sizeof(p.direction), "Source");
	snprintf(p.pdo_type, sizeof(p.pdo_type), "fixed_supply");
	p.voltage_mv = 5000;
	p.current_ma = 3000;
	p.power_mw = 15000;
	usbrep_format_pdo_label(&p, buf, sizeof(buf));
	expect_streq(buf, "PD Source: 5.0V @ 3.00A (15.0W) [fixed_supply]",
		     "fixed PDO with voltage");

	p.voltage_mv = 0;
	p.current_ma = 7210;
	p.power_mw = 0;
	usbrep_format_pdo_label(&p, buf, sizeof(buf));
	expect_streq(buf, "PD Source: voltage n/a @ 7.21A [fixed_supply]",
		     "PDO missing firmware voltage");
}

static void test_hub_port_names(void)
{
	expect_true(usbrep_is_usb_hub_port_name("usb3-port5"),
		    "usb3-port5 is a hub port");
	expect_true(usbrep_is_usb_hub_port_name("usb4_port1"),
		    "usb4_port1 is a hub port");
	expect_true(!usbrep_is_usb_hub_port_name("usb_power_delivery"),
		    "usb_power_delivery is not a hub port");
	expect_true(!usbrep_is_usb_hub_port_name("usb_capability"),
		    "usb_capability is not a hub port");
}

static void test_svid_names(void)
{
	const char *name;

	name = usbrep_svid_name("ff01");
	expect_streq(name, "DisplayPort", "DisplayPort SVID");
	name = usbrep_svid_name("8087");
	expect_streq(name, "Intel Thunderbolt", "Thunderbolt SVID");
	name = usbrep_svid_name("17ef");
	if (name)
		expect_streq(name, "Lenovo", "Lenovo SVID via usb.ids");
}

static void test_cable_vdo(void)
{
	struct usbrep_cable_info c;

	memset(&c, 0, sizeof(c));
	c.has_identity = true;
	/* Passive cable, VID 0x1234, modal=0 */
	c.id_header = 0x18001234u;
	c.product_vdo = 0xabcd0100u;
	/* HW=1 FW=2, 5A, 20V, USB4 Gen3 */
	c.vdo1 = 0x12000043u;
	usbrep_decode_cable_vdo(&c);

	expect_true(c.chip_vid == 0x1234, "cable chip VID");
	expect_true(c.chip_pid == 0xabcd, "cable chip PID");
	expect_streq(c.product_type_str, "Passive Cable", "passive cable type");
	expect_streq(c.max_current, "5A", "cable 5A rating");
	expect_streq(c.max_voltage, "20V", "cable 20V rating");
	expect_streq(c.max_wattage, "100W", "cable 100W rating");
	expect_contains(c.speed_rating, "40 Gbps", "cable USB4 Gen3 speed");
}

static void test_usb_descriptors(void)
{
	struct usbrep_node *dev;
	struct usbrep_node *iface;
	static const uint8_t blob[] = {
		/* Device descriptor */
		18, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 64,
		0x34, 0x12, 0x78, 0x56, 0x00, 0x01, 1, 2, 3, 1,
		/* Config: self-powered + remote wakeup */
		9, 0x02, 9, 0, 1, 1, 0, 0xe0, 50,
		/* Interface 0 alt 0, HID */
		9, 0x04, 0, 0, 1, 0x03, 0x00, 0x00, 0,
		/* HID 1.11, one report descriptor of length 0x0034 */
		9, 0x21, 0x11, 0x01, 0, 1, 0x22, 0x34, 0x00,
		/* Interrupt IN endpoint */
		7, 0x05, 0x81, 0x03, 8, 0, 10,
	};

	dev = node_create(USBREP_NODE_USB_DEVICE, "1-1", NULL);
	iface = node_create(USBREP_NODE_USB_INTERFACE, "1-1:1.0", NULL);
	expect_true(dev && iface, "allocate descriptor test nodes");
	if (!dev || !iface)
		return;

	iface->data.iface.iface_num = 0;
	iface->data.iface.alt_setting = 0;
	iface->data.iface.iface_class = 0x03;
	expect_true(node_add_child(dev, iface) == 0, "attach interface");

	usbrep_parse_usb_descriptor_buf(dev, blob, sizeof(blob));

	expect_true(dev->data.usb.bcd_device == 0x0100, "bcdDevice");
	expect_true(dev->data.usb.self_powered, "self powered");
	expect_true(dev->data.usb.remote_wakeup, "remote wakeup");
	expect_true(iface->data.iface.nr_endpoints == 1, "one endpoint");
	expect_true(iface->data.iface.endpoints[0].address == 0x81,
		    "endpoint address");
	expect_contains(iface->data.iface.class_detail, "HID 1.11",
			"HID class detail");

	node_free_recursive(dev);
}

static void test_power_hist(void)
{
	struct usbrep_power_hist hist;
	char spark[USBREP_STR_DESC];
	double min_w = 0.0;
	double max_w = 0.0;

	memset(&hist, 0, sizeof(hist));
	usbrep_power_hist_push(&hist, 5000000, 1000000, 5.0);
	usbrep_power_hist_push(&hist, 9000000, 2000000, 18.0);
	usbrep_power_hist_push(&hist, 20000000, 3000000, 60.0);

	expect_true(hist.nr == 3, "power history sample count");
	expect_true(usbrep_power_hist_watts_range(&hist, &min_w, &max_w),
		    "power history range available");
	expect_true(min_w == 5.0 && max_w == 60.0, "power history min/max");
	usbrep_power_hist_sparkline(&hist, spark, sizeof(spark));
	expect_true(spark[0] != '\0', "power sparkline is non-empty");
	expect_contains(spark, "▁", "power sparkline starts at minimum");
	expect_contains(spark, "█", "power sparkline ends at maximum");
}

static void test_bos_descriptors(void)
{
	struct usbrep_usb_info info;
	static const uint8_t blob[] = {
		5, 0x0f, 12, 0, 1,
		7, 0x10, 0x02, 0x0e, 0x04, 0x00, 0x00,
	};

	memset(&info, 0, sizeof(info));
	usbrep_parse_bos_descriptor_buf(&info, blob, sizeof(blob));
	expect_contains(info.bos_summary, "BOS caps=1", "BOS header");
	expect_contains(info.bos_summary, "USB2 Extension", "USB2 extension");
	expect_contains(info.bos_summary, "LPM=yes", "LPM bit");
}

int main(void)
{
	test_pdo_labels();
	test_hub_port_names();
	test_svid_names();
	test_cable_vdo();
	test_usb_descriptors();
	test_bos_descriptors();
	test_power_hist();

	if (failures) {
		fprintf(stderr, "%d test(s) failed\n", failures);
		return 1;
	}

	printf("All parser tests passed\n");
	return 0;
}
