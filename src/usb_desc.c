/* SPDX-License-Identifier: MIT */
/*
 * usb_desc.c - Parser for Linux sysfs cached binary USB descriptors
 *
 * Walks the kernel-cached "descriptors" and "bos_descriptors" blobs so the
 * reporter can show endpoints, BOS capabilities, and class-specific HID,
 * CDC, Audio, and UVC fields without opening /dev/bus/usb.
 */

#include "usb_desc.h"

#include <stdio.h>
#include <string.h>

#define USB_DESC_DEVICE		0x01
#define USB_DESC_CONFIG		0x02
#define USB_DESC_INTERFACE	0x04
#define USB_DESC_ENDPOINT	0x05
#define USB_DESC_IAD		0x0b
#define USB_DESC_BOS		0x0f
#define USB_DESC_DEV_CAP	0x10
#define USB_DESC_HID		0x21
#define USB_DESC_CS_IFACE	0x24
#define USB_DESC_CS_EP		0x25
#define USB_DESC_SS_EP_COMP	0x30
#define USB_DESC_MAX_BYTES	8192

#define USB_CLASS_AUDIO		0x01
#define USB_CLASS_CDC		0x02
#define USB_CLASS_HID		0x03
#define USB_CLASS_VIDEO		0x0e

static uint16_t le16(const uint8_t *p)
{
	return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static void append_text(char *dst, size_t dst_len, const char *text)
{
	size_t used;
	size_t room;

	if (!dst || dst_len == 0 || !text || !text[0])
		return;

	used = strlen(dst);
	if (used + 1 >= dst_len)
		return;

	room = dst_len - used;
	if (used > 0) {
		if (room <= 3)
			return;
		dst[used++] = ';';
		dst[used++] = ' ';
		dst[used] = '\0';
		room = dst_len - used;
	}

	snprintf(dst + used, room, "%s", text);
}

static struct usbrep_node *find_iface(struct usbrep_node *dev_node,
				      int iface_num, int alt_setting)
{
	size_t i;

	for (i = 0; i < dev_node->nr_children; i++) {
		struct usbrep_node *c = dev_node->children[i];

		if (c->type != USBREP_NODE_USB_INTERFACE)
			continue;
		if (c->data.iface.iface_num == iface_num &&
		    c->data.iface.alt_setting == alt_setting)
			return c;
	}

	return NULL;
}

static void decode_hid(struct usbrep_iface_info *ifp, const uint8_t *d,
		       uint8_t dlen)
{
	char tmp[USBREP_STR_MED];
	uint16_t bcd;
	uint16_t report_len = 0;

	if (dlen < 9)
		return;

	bcd = le16(d + 2);
	if (d[5] > 0 && dlen >= 9)
		report_len = le16(d + 7);

	snprintf(tmp, sizeof(tmp),
		 "HID %x.%02x country=%u reports=%u report_len=%u",
		 (bcd >> 8) & 0xffu, bcd & 0xffu, d[4], d[5], report_len);
	append_text(ifp->class_detail, sizeof(ifp->class_detail), tmp);
}

static void decode_cdc_cs(struct usbrep_iface_info *ifp, const uint8_t *d,
			  uint8_t dlen)
{
	char tmp[USBREP_STR_MED];
	uint8_t subtype;

	if (dlen < 3)
		return;

	subtype = d[2];
	switch (subtype) {
	case 0x00:
		if (dlen >= 5) {
			uint16_t bcd = le16(d + 3);

			snprintf(tmp, sizeof(tmp), "CDC Header %x.%02x",
				 (bcd >> 8) & 0xffu, bcd & 0xffu);
			append_text(ifp->class_detail, sizeof(ifp->class_detail),
				    tmp);
		}
		break;
	case 0x01:
		append_text(ifp->class_detail, sizeof(ifp->class_detail),
			    "CDC Call Management");
		break;
	case 0x02:
		append_text(ifp->class_detail, sizeof(ifp->class_detail),
			    "CDC ACM");
		break;
	case 0x06:
		if (dlen >= 5) {
			snprintf(tmp, sizeof(tmp),
				 "CDC Union master=%u slave=%u", d[3], d[4]);
			append_text(ifp->class_detail, sizeof(ifp->class_detail),
				    tmp);
		}
		break;
	case 0x0f:
		append_text(ifp->class_detail, sizeof(ifp->class_detail),
			    "CDC Ethernet Networking");
		break;
	default:
		snprintf(tmp, sizeof(tmp), "CDC subtype 0x%02x", subtype);
		append_text(ifp->class_detail, sizeof(ifp->class_detail), tmp);
		break;
	}
}

static void decode_audio_cs(struct usbrep_iface_info *ifp, const uint8_t *d,
			    uint8_t dlen)
{
	char tmp[USBREP_STR_MED];
	uint8_t subtype;

	if (dlen < 3)
		return;

	subtype = d[2];
	if (ifp->iface_subclass == 0x01 && subtype == 0x01 && dlen >= 8) {
		uint16_t bcd = le16(d + 3);

		snprintf(tmp, sizeof(tmp), "UAC %x.%02x AudioControl",
			 (bcd >> 8) & 0xffu, bcd & 0xffu);
		append_text(ifp->class_detail, sizeof(ifp->class_detail), tmp);
		return;
	}
	if (ifp->iface_subclass == 0x02 && subtype == 0x01 && dlen >= 7) {
		uint16_t bcd = dlen >= 8 ? le16(d + 5) : 0;

		snprintf(tmp, sizeof(tmp), "UAC AudioStreaming%s%x.%02x",
			 bcd ? " " : "",
			 (bcd >> 8) & 0xffu, bcd & 0xffu);
		append_text(ifp->class_detail, sizeof(ifp->class_detail), tmp);
		return;
	}

	snprintf(tmp, sizeof(tmp), "Audio CS subtype 0x%02x", subtype);
	append_text(ifp->class_detail, sizeof(ifp->class_detail), tmp);
}

static void decode_video_cs(struct usbrep_iface_info *ifp, const uint8_t *d,
			    uint8_t dlen)
{
	char tmp[USBREP_STR_MED];
	uint8_t subtype;

	if (dlen < 3)
		return;

	subtype = d[2];
	if (ifp->iface_subclass == 0x01 && subtype == 0x01 && dlen >= 5) {
		uint16_t bcd = le16(d + 3);

		snprintf(tmp, sizeof(tmp), "UVC %x.%02x VideoControl",
			 (bcd >> 8) & 0xffu, bcd & 0xffu);
		append_text(ifp->class_detail, sizeof(ifp->class_detail), tmp);
		return;
	}
	if (ifp->iface_subclass == 0x01 && subtype == 0x02 && dlen >= 8) {
		uint16_t term = le16(d + 4);

		snprintf(tmp, sizeof(tmp), "UVC Input Terminal id=%u type=0x%04x",
			 d[3], term);
		append_text(ifp->class_detail, sizeof(ifp->class_detail), tmp);
		return;
	}
	if (ifp->iface_subclass == 0x02 && subtype == 0x01 && dlen >= 4) {
		snprintf(tmp, sizeof(tmp), "UVC VideoStreaming formats=%u",
			 d[3]);
		append_text(ifp->class_detail, sizeof(ifp->class_detail), tmp);
		return;
	}
	if (ifp->iface_subclass == 0x02 &&
	    (subtype == 0x04 || subtype == 0x06 || subtype == 0x10) &&
	    dlen >= 4) {
		snprintf(tmp, sizeof(tmp), "UVC format index %u subtype 0x%02x",
			 d[3], subtype);
		append_text(ifp->class_detail, sizeof(ifp->class_detail), tmp);
		return;
	}
	if (ifp->iface_subclass == 0x02 &&
	    (subtype == 0x05 || subtype == 0x07 || subtype == 0x11) &&
	    dlen >= 9) {
		snprintf(tmp, sizeof(tmp), "UVC frame %ux%u",
			 le16(d + 5), le16(d + 7));
		append_text(ifp->class_detail, sizeof(ifp->class_detail), tmp);
		return;
	}

	snprintf(tmp, sizeof(tmp), "UVC subtype 0x%02x", subtype);
	append_text(ifp->class_detail, sizeof(ifp->class_detail), tmp);
}

static void decode_cs_iface(struct usbrep_node *iface, const uint8_t *d,
			    uint8_t dlen)
{
	struct usbrep_iface_info *ifp;

	if (!iface)
		return;

	ifp = &iface->data.iface;
	switch (ifp->iface_class) {
	case USB_CLASS_CDC:
		decode_cdc_cs(ifp, d, dlen);
		break;
	case USB_CLASS_AUDIO:
		decode_audio_cs(ifp, d, dlen);
		break;
	case USB_CLASS_VIDEO:
		decode_video_cs(ifp, d, dlen);
		break;
	default:
		if (dlen >= 3) {
			char tmp[USBREP_STR_SHORT];

			snprintf(tmp, sizeof(tmp), "CS_INTERFACE 0x%02x", d[2]);
			append_text(ifp->class_detail, sizeof(ifp->class_detail),
				    tmp);
		}
		break;
	}
}

static void decode_iad(struct usbrep_usb_info *usb, const uint8_t *d,
		       uint8_t dlen)
{
	char tmp[USBREP_STR_MED];

	if (dlen < 8)
		return;

	snprintf(tmp, sizeof(tmp),
		 "IAD first_if=%u count=%u class=0x%02x/0x%02x/0x%02x",
		 d[2], d[3], d[4], d[5], d[6]);
	append_text(usb->associations, sizeof(usb->associations), tmp);
}

static void decode_ss_companion(struct usbrep_iface_info *ifp,
				const uint8_t *d, uint8_t dlen)
{
	struct usbrep_endpoint_info *ep;
	char tmp[USBREP_STR_SHORT];

	if (!ifp || ifp->nr_endpoints == 0 || dlen < 6)
		return;

	ep = &ifp->endpoints[ifp->nr_endpoints - 1];
	snprintf(tmp, sizeof(tmp), "EP 0x%02x SS burst=%u attr=%u",
		 ep->address, d[2], d[3]);
	append_text(ifp->class_detail, sizeof(ifp->class_detail), tmp);
}

void usbrep_parse_usb_descriptor_buf(struct usbrep_node *dev_node,
				     const uint8_t *buf, size_t len)
{
	size_t pos = 0;
	struct usbrep_node *cur_iface = NULL;

	if (!dev_node || !buf)
		return;

	while (pos + 2 <= len) {
		uint8_t dlen = buf[pos];
		uint8_t dtype = buf[pos + 1];
		const uint8_t *d = buf + pos;

		if (dlen < 2 || pos + dlen > len)
			break;

		if (dtype == USB_DESC_DEVICE && dlen >= 18) {
			dev_node->data.usb.bcd_device = le16(d + 12);
		} else if (dtype == USB_DESC_CONFIG && dlen >= 9) {
			uint8_t attr = d[7];

			dev_node->data.usb.self_powered = (attr & 0x40) != 0;
			dev_node->data.usb.remote_wakeup = (attr & 0x20) != 0;
		} else if (dtype == USB_DESC_IAD) {
			decode_iad(&dev_node->data.usb, d, dlen);
		} else if (dtype == USB_DESC_INTERFACE && dlen >= 9) {
			cur_iface = find_iface(dev_node, d[2], d[3]);
		} else if (dtype == USB_DESC_ENDPOINT && dlen >= 7 &&
			   cur_iface) {
			struct usbrep_iface_info *ifp = &cur_iface->data.iface;

			if (ifp->nr_endpoints < USBREP_MAX_ENDPOINTS) {
				struct usbrep_endpoint_info *ep;
				uint16_t raw_mp = le16(d + 4);

				ep = &ifp->endpoints[ifp->nr_endpoints++];
				ep->address = d[2];
				ep->xfer_type = d[3] & 0x03;
				ep->max_packet = raw_mp & 0x07ffu;
				ep->interval = d[6];
			}
		} else if (dtype == USB_DESC_HID && cur_iface) {
			decode_hid(&cur_iface->data.iface, d, dlen);
		} else if (dtype == USB_DESC_CS_IFACE && cur_iface) {
			decode_cs_iface(cur_iface, d, dlen);
		} else if (dtype == USB_DESC_CS_EP && cur_iface && dlen >= 3) {
			char tmp[USBREP_STR_SHORT];

			snprintf(tmp, sizeof(tmp), "CS_ENDPOINT subtype 0x%02x",
				 d[2]);
			append_text(cur_iface->data.iface.class_detail,
				    sizeof(cur_iface->data.iface.class_detail),
				    tmp);
		} else if (dtype == USB_DESC_SS_EP_COMP && cur_iface) {
			decode_ss_companion(&cur_iface->data.iface, d, dlen);
		}

		pos += dlen;
	}
}

static void decode_usb2_ext(struct usbrep_usb_info *info, const uint8_t *d,
			    uint8_t dlen)
{
	char tmp[USBREP_STR_MED];
	uint32_t attr;
	bool lpm;
	bool besl;

	if (dlen < 7)
		return;

	attr = (uint32_t)d[3] | ((uint32_t)d[4] << 8) |
	       ((uint32_t)d[5] << 16) | ((uint32_t)d[6] << 24);
	lpm = (attr & (1u << 1)) != 0;
	besl = (attr & (1u << 2)) != 0;
	snprintf(tmp, sizeof(tmp), "USB2 Extension LPM=%s BESL=%s",
		 lpm ? "yes" : "no", besl ? "yes" : "no");
	append_text(info->bos_summary, sizeof(info->bos_summary), tmp);
}

static void decode_ss_cap(struct usbrep_usb_info *info, const uint8_t *d,
			  uint8_t dlen)
{
	char tmp[USBREP_STR_MED];
	uint16_t speeds;

	if (dlen < 10)
		return;

	speeds = le16(d + 4);
	snprintf(tmp, sizeof(tmp),
		 "SuperSpeed speeds=0x%04x U1=%uus U2=%uus",
		 speeds, d[6], le16(d + 8));
	append_text(info->bos_summary, sizeof(info->bos_summary), tmp);
}

static void decode_ssp_cap(struct usbrep_usb_info *info, const uint8_t *d,
			   uint8_t dlen)
{
	char tmp[USBREP_STR_MED];
	unsigned int ssac;
	unsigned int i;
	unsigned int n_attr;

	if (dlen < 12)
		return;

	ssac = (unsigned int)(d[4] & 0x1fu);
	n_attr = ssac + 1;
	snprintf(tmp, sizeof(tmp), "SuperSpeedPlus sublink_attrs=%u", n_attr);
	append_text(info->bos_summary, sizeof(info->bos_summary), tmp);

	for (i = 0; i < n_attr; i++) {
		size_t off = 12 + (size_t)i * 4;
		uint32_t attr;
		unsigned int mantissa;
		unsigned int exp;
		const char *dir;
		const char *unit;

		if (off + 4 > dlen)
			break;

		attr = (uint32_t)d[off] | ((uint32_t)d[off + 1] << 8) |
		       ((uint32_t)d[off + 2] << 16) |
		       ((uint32_t)d[off + 3] << 24);
		dir = (attr & (1u << 7)) ? "TX" : "RX";
		mantissa = (attr >> 16) & 0xffffu;
		exp = (attr >> 4) & 0x3u;
		switch (exp) {
		case 0:
			unit = "b/s";
			break;
		case 1:
			unit = "kb/s";
			break;
		case 2:
			unit = "Mb/s";
			break;
		default:
			unit = "Gb/s";
			break;
		}
		snprintf(tmp, sizeof(tmp), "SSP %s %u %s", dir, mantissa, unit);
		append_text(info->bos_summary, sizeof(info->bos_summary), tmp);
	}
}

static void decode_container_id(struct usbrep_usb_info *info, const uint8_t *d,
				uint8_t dlen)
{
	char tmp[USBREP_STR_MED];

	if (dlen < 20)
		return;

	snprintf(tmp, sizeof(tmp),
		 "Container ID %02x%02x%02x%02x-%02x%02x-%02x%02x-"
		 "%02x%02x-%02x%02x%02x%02x%02x%02x",
		 d[4], d[5], d[6], d[7], d[8], d[9], d[10], d[11],
		 d[12], d[13], d[14], d[15], d[16], d[17], d[18], d[19]);
	append_text(info->bos_summary, sizeof(info->bos_summary), tmp);
}

void usbrep_parse_bos_descriptor_buf(struct usbrep_usb_info *info,
				     const uint8_t *buf, size_t len)
{
	size_t pos = 0;

	if (!info || !buf)
		return;

	info->bos_summary[0] = '\0';

	while (pos + 2 <= len) {
		uint8_t dlen = buf[pos];
		uint8_t dtype = buf[pos + 1];
		const uint8_t *d = buf + pos;

		if (dlen < 2 || pos + dlen > len)
			break;

		if (dtype == USB_DESC_BOS && dlen >= 5) {
			char tmp[USBREP_STR_SHORT];

			snprintf(tmp, sizeof(tmp), "BOS caps=%u", d[4]);
			append_text(info->bos_summary, sizeof(info->bos_summary),
				    tmp);
		} else if (dtype == USB_DESC_DEV_CAP && dlen >= 3) {
			switch (d[2]) {
			case 0x02:
				decode_usb2_ext(info, d, dlen);
				break;
			case 0x03:
				decode_ss_cap(info, d, dlen);
				break;
			case 0x04:
				decode_container_id(info, d, dlen);
				break;
			case 0x05:
				append_text(info->bos_summary,
					    sizeof(info->bos_summary),
					    "Platform capability");
				break;
			case 0x0a:
				decode_ssp_cap(info, d, dlen);
				break;
			case 0x0d:
			case 0x0f:
				append_text(info->bos_summary,
					    sizeof(info->bos_summary),
					    "Billboard capability");
				break;
			default: {
				char tmp[USBREP_STR_SHORT];

				snprintf(tmp, sizeof(tmp),
					 "Device capability 0x%02x", d[2]);
				append_text(info->bos_summary,
					    sizeof(info->bos_summary), tmp);
				break;
			}
			}
		}

		pos += dlen;
	}
}

static size_t read_sysfs_blob(const char *path, uint8_t *buf, size_t buf_len)
{
	FILE *fp;
	size_t len;

	fp = fopen(path, "rb");
	if (!fp)
		return 0;

	len = fread(buf, 1, buf_len, fp);
	fclose(fp);
	return len;
}

void usbrep_parse_usb_descriptors(struct usbrep_node *dev_node)
{
	char path[USBREP_PATH_MAX];
	uint8_t buf[USB_DESC_MAX_BYTES];
	size_t len;

	if (!dev_node || !dev_node->sysfs_path[0])
		return;

	if (snprintf(path, sizeof(path), "%s/descriptors",
		     dev_node->sysfs_path) >= (int)sizeof(path))
		return;

	len = read_sysfs_blob(path, buf, sizeof(buf));
	if (len > 0)
		usbrep_parse_usb_descriptor_buf(dev_node, buf, len);

	if (snprintf(path, sizeof(path), "%s/bos_descriptors",
		     dev_node->sysfs_path) >= (int)sizeof(path))
		return;

	len = read_sysfs_blob(path, buf, sizeof(buf));
	if (len > 0)
		usbrep_parse_bos_descriptor_buf(&dev_node->data.usb, buf, len);
}

const char *usbrep_ep_type_str(uint8_t xfer_type)
{
	switch (xfer_type & 0x03) {
	case 0:
		return "Control";
	case 1:
		return "Isochronous";
	case 2:
		return "Bulk";
	case 3:
		return "Interrupt";
	default:
		return "Unknown";
	}
}
