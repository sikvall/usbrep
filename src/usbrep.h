/* SPDX-License-Identifier: MIT */
/*
 * usbrep.h - Core data model for USB topology, Type-C ports, and cables
 *
 * All tree nodes share a uniform struct usbrep_node representation so the
 * interactive UI can traverse, expand, collapse, and inspect USB buses,
 * hubs, devices, interfaces, Type-C ports, cables, plugs, partners, and
 * alternate modes in a single hierarchical tree.
 */

#ifndef USBREP_H
#define USBREP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#define USBREP_STR_SHORT	64
#define USBREP_STR_MED		128
#define USBREP_STR_LONG		256
#define USBREP_STR_DESC		512
#define USBREP_PATH_MAX		512
#define USBREP_MAX_ENDPOINTS	16
#define USBREP_NEW_HIGHLIGHT_S	30
#define USBREP_POWER_HIST	60

/**
 * enum usbrep_node_state - Live connection lifecycle state of a tree node
 * @USBREP_STATE_NORMAL:       Connected and settled (standard colors)
 * @USBREP_STATE_NEW:          Newly connected or reconnected (spiced color 30s)
 * @USBREP_STATE_DISCONNECTED: Unplugged; retained greyed-out and not re-probed
 */
enum usbrep_node_state {
	USBREP_STATE_NORMAL = 0,
	USBREP_STATE_NEW,
	USBREP_STATE_DISCONNECTED,
};

/**
 * enum usbrep_node_type - Classification of a node in the usbrep tree
 * @USBREP_NODE_ROOT:          Virtual top-level root (not displayed)
 * @USBREP_NODE_GROUP:         Logical section header (e.g. Type-C, USB Buses)
 * @USBREP_NODE_USB_BUS:       USB host controller root hub (usb1, usb2, ...)
 * @USBREP_NODE_USB_HUB:       External or internal USB hub device
 * @USBREP_NODE_USB_DEVICE:    Connected USB device
 * @USBREP_NODE_USB_INTERFACE: USB device interface (e.g. 3-4:1.0)
 * @USBREP_NODE_TYPEC_PORT:    Physical USB Type-C port (port0, port1, ...)
 * @USBREP_NODE_TYPEC_CABLE:   Attached USB-C cable (portN-cable)
 * @USBREP_NODE_TYPEC_PLUG:    Cable plug / e-marker endpoint (portN-plug0)
 * @USBREP_NODE_TYPEC_PARTNER: Remote USB-C partner (portN-partner)
 * @USBREP_NODE_TYPEC_PDO:     USB Power Delivery Object (Source/Sink profile)
 * @USBREP_NODE_TYPEC_ALTMODE: USB-C Alternate Mode (DisplayPort, TBT, etc.)
 * @USBREP_NODE_USB4_DOMAIN:   USB4 / Thunderbolt security domain
 * @USBREP_NODE_USB4_ROUTER:   USB4 / Thunderbolt host or device router
 * @USBREP_NODE_USB4_RETIMER:  USB4 / Thunderbolt cable or port retimer chip
 * @USBREP_NODE_POWER_SUPPLY:  USB/PD/QC power supply, AC/Mains, or battery
 * @USBREP_NODE_EXTCON:        Linux extcon charger/cable detector
 */
enum usbrep_node_type {
	USBREP_NODE_ROOT = 0,
	USBREP_NODE_GROUP,
	USBREP_NODE_USB_BUS,
	USBREP_NODE_USB_HUB,
	USBREP_NODE_USB_DEVICE,
	USBREP_NODE_USB_INTERFACE,
	USBREP_NODE_TYPEC_PORT,
	USBREP_NODE_TYPEC_CABLE,
	USBREP_NODE_TYPEC_PLUG,
	USBREP_NODE_TYPEC_PARTNER,
	USBREP_NODE_TYPEC_PDO,
	USBREP_NODE_TYPEC_ALTMODE,
	USBREP_NODE_USB4_DOMAIN,
	USBREP_NODE_USB4_ROUTER,
	USBREP_NODE_USB4_RETIMER,
	USBREP_NODE_POWER_SUPPLY,
	USBREP_NODE_EXTCON,
};

/**
 * struct usbrep_endpoint_info - Parsed USB endpoint descriptor summary
 * @address:          bEndpointAddress (bit 7 = IN, bits 3..0 = endpoint num)
 * @xfer_type:        Transfer type (0=Ctrl, 1=Iso, 2=Bulk, 3=Interrupt)
 * @max_packet:       wMaxPacketSize (bits 10..0)
 * @interval:         bInterval polling interval
 */
struct usbrep_endpoint_info {
	uint8_t address;
	uint8_t xfer_type;
	uint16_t max_packet;
	uint8_t interval;
};

/**
 * struct usbrep_usb_info - Attributes for a USB bus, hub, or device
 * @busnum:           Linux USB bus number
 * @devnum:           USB device address on the bus
 * @vid:              16-bit USB Vendor ID
 * @pid:              16-bit USB Product ID
 * @bcd_device:       16-bit device release / firmware revision (BCD)
 * @dev_class:        bDeviceClass
 * @dev_subclass:     bDeviceSubClass
 * @dev_protocol:     bDeviceProtocol
 * @max_children:     Number of downstream hub ports (0 for non-hubs)
 * @num_interfaces:   bNumInterfaces in active configuration
 * @rx_lanes:         SuperSpeed/USB4 RX lane count (0 if unreported)
 * @tx_lanes:         SuperSpeed/USB4 TX lane count (0 if unreported)
 * @self_powered:     True if configuration descriptor sets Self-Powered bit
 * @remote_wakeup:    True if configuration descriptor supports Remote Wakeup
 * @ltm_capable:      True if Latency Tolerance Messaging is supported
 * @max_power_ma:     Parsed bMaxPower in milliamps
 * @downstream_ma:    Sum of bMaxPower across all connected child devices
 * @connected_ms:     Total connected duration in milliseconds
 * @active_ms:        Total active (non-suspended) duration in milliseconds
 * @speed:            Negotiated link speed string in Mbps (e.g. "480", "5000")
 * @version:          USB specification version (e.g. "2.01", "3.20")
 * @max_power:        bMaxPower string (e.g. "500mA")
 * @removable:        Sysfs removable attribute ("removable", "fixed", etc.)
 * @manufacturer:     Device-reported manufacturer string
 * @product:          Device-reported product string
 * @serial:           Device serial number string
 * @db_vendor:        Vendor name resolved from usb.ids
 * @db_product:       Product name resolved from usb.ids
 * @driver:           Kernel driver bound to the device (if any)
 * @power_state:      Runtime PM status (active / suspended)
 * @power_control:    Runtime PM policy (auto / on)
 * @bos_summary:      Decoded BOS / SuperSpeed / USB2-Extension capabilities
 * @associations:     Interface Association Descriptor (IAD) summary
 */
struct usbrep_usb_info {
	int busnum;
	int devnum;
	uint16_t vid;
	uint16_t pid;
	uint16_t bcd_device;
	uint8_t dev_class;
	uint8_t dev_subclass;
	uint8_t dev_protocol;
	int max_children;
	int num_interfaces;
	int rx_lanes;
	int tx_lanes;
	bool self_powered;
	bool remote_wakeup;
	bool ltm_capable;
	int max_power_ma;
	int downstream_ma;
	long connected_ms;
	long active_ms;
	char speed[USBREP_STR_SHORT];
	char version[USBREP_STR_SHORT];
	char max_power[USBREP_STR_SHORT];
	char removable[USBREP_STR_SHORT];
	char manufacturer[USBREP_STR_MED];
	char product[USBREP_STR_MED];
	char serial[USBREP_STR_MED];
	char db_vendor[USBREP_STR_MED];
	char db_product[USBREP_STR_MED];
	char driver[USBREP_STR_SHORT];
	char power_state[USBREP_STR_SHORT];
	char power_control[USBREP_STR_SHORT];
	char bos_summary[USBREP_STR_DESC];
	char associations[USBREP_STR_DESC];
};

/**
 * struct usbrep_iface_info - Attributes for a USB interface node
 * @iface_num:        bInterfaceNumber
 * @alt_setting:      bAlternateSetting
 * @iface_class:      bInterfaceClass
 * @iface_subclass:   bInterfaceSubClass
 * @iface_protocol:   bInterfaceProtocol
 * @num_endpoints:    bNumEndpoints
 * @driver:           Kernel driver bound to this interface
 * @description:      Optional iInterface string descriptor
 * @dev_nodes:        OS device nodes (e.g. "/dev/video0, /dev/ttyUSB0, hci0")
 * @class_detail:     Decoded HID/CDC/Audio/UVC class-specific descriptor summary
 * @endpoints:        Parsed endpoint descriptors from cached binary descriptors
 * @nr_endpoints:     Number of populated entries in @endpoints
 */
struct usbrep_iface_info {
	int iface_num;
	int alt_setting;
	uint8_t iface_class;
	uint8_t iface_subclass;
	uint8_t iface_protocol;
	int num_endpoints;
	char driver[USBREP_STR_SHORT];
	char description[USBREP_STR_MED];
	char dev_nodes[USBREP_STR_LONG];
	char class_detail[USBREP_STR_DESC];
	struct usbrep_endpoint_info endpoints[USBREP_MAX_ENDPOINTS];
	size_t nr_endpoints;
};

/**
 * struct usbrep_power_hist - Rolling one-second power telemetry history
 * @voltage_uv:       Sampled voltage in microvolts
 * @current_ua:       Sampled signed current in microamps
 * @watts:            Sampled signed power in watts
 * @nr:               Number of valid samples currently stored (0..60)
 * @head:             Next write index in the ring buffer
 */
struct usbrep_power_hist {
	long voltage_uv[USBREP_POWER_HIST];
	long current_ua[USBREP_POWER_HIST];
	float watts[USBREP_POWER_HIST];
	unsigned int nr;
	unsigned int head;
};

/**
 * struct usbrep_typec_port_info - Attributes for a physical USB Type-C port
 * @data_role:        Active/supported data roles (e.g. "host [device]")
 * @power_role:       Active/supported power roles (e.g. "source [sink]")
 * @preferred_role:   Preferred power role (if any)
 * @power_op_mode:    Power mode (default, 1.5A, 3.0A, usb_power_delivery)
 * @typec_rev:        USB Type-C specification revision
 * @pd_rev:           USB Power Delivery revision
 * @orientation:      Plug orientation (normal / reverse / unknown)
 * @vconn_source:     Whether this port supplies VCONN ("yes" / "no")
 * @usb_capability:   Supported USB generations reported by firmware
 * @location:         Physical chassis location (e.g. "left, front")
 * @linked_usb_ports: Comma-separated sysfs USB bus ports mapped to this port
 * @connected_usb:    Summary of USB device currently attached via linked ports
 * @psy_name:         Correlated power_supply name (e.g. ucsi-source-psy-...)
 * @psy_online:       True if power_supply reports online=1
 * @psy_status:       Charging status ("Charging", "Not charging", etc.)
 * @psy_usb_type:     Active USB power type ("C [PD] PD_PPS", etc.)
 * @psy_charge_type:  Kernel charge_type ("Fast", "Standard", "Unknown", etc.)
 * @power_protocol:   Detected charging protocol (USB-PD, PPS, QC, Type-C)
 * @voltage_now_uv:   Live measured voltage in microvolts (0 if unreported)
 * @voltage_min_uv:   Minimum negotiated voltage in microvolts
 * @voltage_max_uv:   Maximum negotiated voltage in microvolts
 * @current_now_ua:   Live measured current magnitude in microamps
 * @current_max_ua:   Maximum negotiated current in microamps
 * @signed_current_ua: Signed live current (negative = transmitting, + = recv)
 * @power_watts:      Calculated live power in W (- = transmitting, + = recv)
 * @max_power_watts:  Calculated max negotiated power (V_max * I_max) in W
 * @is_sourcing:      True when this computer is transmitting power to a device
 * @hist:             Rolling ~60s live V/A/W samples for the details sparkline
 */
struct usbrep_typec_port_info {
	char data_role[USBREP_STR_SHORT];
	char power_role[USBREP_STR_SHORT];
	char preferred_role[USBREP_STR_SHORT];
	char power_op_mode[USBREP_STR_SHORT];
	char typec_rev[USBREP_STR_SHORT];
	char pd_rev[USBREP_STR_SHORT];
	char orientation[USBREP_STR_SHORT];
	char vconn_source[USBREP_STR_SHORT];
	char usb_capability[USBREP_STR_MED];
	char location[USBREP_STR_MED];
	char linked_usb_ports[USBREP_STR_LONG];
	char connected_usb[USBREP_STR_LONG];
	char psy_name[USBREP_STR_SHORT];
	bool psy_online;
	char psy_status[USBREP_STR_SHORT];
	char psy_usb_type[USBREP_STR_SHORT];
	char psy_charge_type[USBREP_STR_SHORT];
	char power_protocol[USBREP_STR_SHORT];
	long voltage_now_uv;
	long voltage_min_uv;
	long voltage_max_uv;
	long current_now_ua;
	long current_max_ua;
	long signed_current_ua;
	double power_watts;
	double max_power_watts;
	bool is_sourcing;
	char debug_note[USBREP_STR_LONG];
	struct usbrep_power_hist hist;
};

/**
 * struct usbrep_pdo_info - Attributes for a USB Power Delivery Object (PDO)
 * @direction:        "Source" or "Sink"
 * @pdo_type:         "fixed_supply", "variable_supply", "battery", etc.
 * @voltage_mv:       Fixed voltage in millivolts
 * @min_voltage_mv:   Minimum voltage in millivolts (variable/battery/PPS)
 * @max_voltage_mv:   Maximum voltage in millivolts (variable/battery/PPS)
 * @current_ma:       Maximum or operational current in milliamps
 * @power_mw:         Operational or computed power in milliwatts
 * @dual_role_power:  Supports Dual-Role Power
 * @dual_role_data:   Supports Dual-Role Data
 * @usb_comm:         USB Communications Capable
 * @unconstrained:    Unconstrained Power bit
 */
struct usbrep_pdo_info {
	char direction[16];
	char pdo_type[USBREP_STR_SHORT];
	int voltage_mv;
	int min_voltage_mv;
	int max_voltage_mv;
	int current_ma;
	int power_mw;
	bool dual_role_power;
	bool dual_role_data;
	bool usb_comm;
	bool unconstrained;
};

/**
 * struct usbrep_cable_info - Attributes for an attached USB-C cable or plug
 * @cable_type:       "passive" or "active"
 * @plug_type:        Connector type ("type-c", "type-a", "type-b", "captive")
 * @pd_rev:           Cable USB Power Delivery revision
 * @has_identity:     True if e-marker identity VDOs were present
 * @id_header:        Raw ID Header VDO (32-bit)
 * @cert_stat:        Raw Cert Stat VDO (USB-IF XID)
 * @product_vdo:      Raw Product VDO (PID + bcdDevice)
 * @vdo1:             Product Type VDO 1 (passive/active cable capabilities)
 * @vdo2:             Product Type VDO 2 (active cable / optical / thermal)
 * @vdo3:             Product Type VDO 3
 * @chip_vid:         E-marker IC 16-bit Vendor ID (from id_header)
 * @chip_pid:         E-marker IC 16-bit Product ID (from product_vdo)
 * @chip_bcd:         E-marker IC bcdDevice revision (from product_vdo)
 * @chip_vendor:      Vendor name resolved from usb.ids
 * @chip_product:     Product name resolved from usb.ids
 * @product_type_str: Decoded ID Header product type (Passive/Active/VPD)
 * @modal_operation:  True if cable supports Alternate Modes
 * @hw_version:       E-marker hardware revision (0..15)
 * @fw_version:       E-marker firmware revision (0..15)
 * @epr_capable:      True if PD 3.1 EPR (240W) capable
 * @vbus_through:     True if VBUS passes through cable
 * @sop_pp_present:   True if SOP'' second plug controller is present
 * @termination:      Decoded cable termination type
 * @has_active_vdo2:  True if Active Cable VDO 2 fields are populated
 * @is_optical:       True for optical active cable, false for copper
 * @is_retimer:       True for retimer, false for redriver
 * @max_op_temp_c:    Maximum operating temperature in Celsius (Active VDO2)
 * @shutdown_temp_c:  Thermal shutdown temperature in Celsius (Active VDO2)
 * @max_current:      Decoded maximum current rating (e.g. "3A", "5A")
 * @max_voltage:      Decoded maximum voltage rating (e.g. "20V", "50V EPR")
 * @max_wattage:      Derived power capability (e.g. "100W", "240W EPR")
 * @speed_rating:     Decoded cable data speed (e.g. "USB4 Gen 3 (40 Gbps)")
 * @latency_hint:     Decoded cable latency / approximate length hint
 */
struct usbrep_cable_info {
	char cable_type[USBREP_STR_SHORT];
	char plug_type[USBREP_STR_SHORT];
	char pd_rev[USBREP_STR_SHORT];
	bool has_identity;
	uint32_t id_header;
	uint32_t cert_stat;
	uint32_t product_vdo;
	uint32_t vdo1;
	uint32_t vdo2;
	uint32_t vdo3;
	uint16_t chip_vid;
	uint16_t chip_pid;
	uint16_t chip_bcd;
	char chip_vendor[USBREP_STR_MED];
	char chip_product[USBREP_STR_MED];
	char product_type_str[USBREP_STR_SHORT];
	bool modal_operation;
	unsigned int hw_version;
	unsigned int fw_version;
	bool epr_capable;
	bool vbus_through;
	bool sop_pp_present;
	char termination[USBREP_STR_SHORT];
	bool has_active_vdo2;
	bool is_optical;
	bool is_retimer;
	unsigned int max_op_temp_c;
	unsigned int shutdown_temp_c;
	char max_current[USBREP_STR_SHORT];
	char max_voltage[USBREP_STR_SHORT];
	char max_wattage[USBREP_STR_SHORT];
	char speed_rating[USBREP_STR_MED];
	char latency_hint[USBREP_STR_SHORT];
};

/**
 * struct usbrep_psy_info - Attributes for a USB/PD/QC supply or system battery
 * @psy_type:         Sysfs type ("USB", "USB_PD", "Battery", etc.)
 * @usb_type:         Active USB type ("C [PD] PD_PPS", "[DCP]", etc.)
 * @charge_type:      Charge speed ("Fast", "Standard", "Trickle", etc.)
 * @protocol:         Detected protocol ("USB-PD PPS", "QC / Fast Charge", etc.)
 * @status:           "Charging", "Discharging", "Not charging", "Full"
 * @online:           True if supply is online (or battery present)
 * @is_battery:       True for system battery context node
 * @is_sourcing:      True when delivering/discharging power (negative sign)
 * @capacity:         Battery state of charge 0..100 (-1 if N/A)
 * @cycle_count:      Battery charge cycles (-1 if N/A)
 * @voltage_now_uv:   Live voltage in microvolts
 * @voltage_min_uv:   Minimum voltage in microvolts
 * @voltage_max_uv:   Maximum voltage in microvolts
 * @current_now_ua:   Signed live current in microamps (- = sourcing/disch.)
 * @current_max_ua:   Maximum current in microamps
 * @input_curr_lim_ua: Input current limit in microamps (QC/PMIC chargers)
 * @input_volt_lim_uv: Input voltage limit in microvolts (QC/PMIC chargers)
 * @power_watts:      Calculated live power in W (- = sourcing/disch.)
 * @max_power_watts:  Calculated max power (V_max * I_max) in W
 * @temp_decideg_c:   Temperature in 0.1 C (-9999 if unreported)
 * @model:            Optional model / manufacturer string (e.g. battery)
 * @hist:             Rolling ~60s live V/A/W samples for the details sparkline
 */
struct usbrep_psy_info {
	char psy_type[USBREP_STR_SHORT];
	char usb_type[USBREP_STR_SHORT];
	char charge_type[USBREP_STR_SHORT];
	char protocol[USBREP_STR_SHORT];
	char status[USBREP_STR_SHORT];
	bool online;
	bool is_battery;
	bool is_sourcing;
	int capacity;
	int cycle_count;
	long voltage_now_uv;
	long voltage_min_uv;
	long voltage_max_uv;
	long current_now_ua;
	long current_max_ua;
	long input_curr_lim_ua;
	long input_volt_lim_uv;
	double power_watts;
	double max_power_watts;
	int temp_decideg_c;
	char model[USBREP_STR_MED];
	struct usbrep_power_hist hist;
};

/**
 * struct usbrep_extcon_info - Attributes for a Linux extcon cable detector
 * @name:             Extcon device name
 * @active_cables:    Comma-separated list of active cable/charger states
 */
struct usbrep_extcon_info {
	char name[USBREP_STR_SHORT];
	char active_cables[USBREP_STR_LONG];
};

/**
 * struct usbrep_usb4_info - Attributes for a USB4 / Thunderbolt router/retimer
 * @vendor_id:        16-bit PCI/USB4 vendor ID
 * @device_id:        16-bit PCI/USB4 device ID
 * @generation:       Thunderbolt / USB4 generation (e.g. 3, 4)
 * @authorized:       Authorization state (-1 if not applicable)
 * @rx_lanes:         Active RX lanes (0 if host router / N/A)
 * @tx_lanes:         Active TX lanes (0 if host router / N/A)
 * @vendor_name:      Vendor name from sysfs
 * @device_name:      Device name from sysfs
 * @nvm_version:      Firmware / NVM version string
 * @rx_speed:         RX link speed string (e.g. "20.0 Gb/s")
 * @tx_speed:         TX link speed string (e.g. "20.0 Gb/s")
 * @unique_id:        Device UUID string
 * @security:         Domain security level ("none", "user", "secure", ...)
 * @iommu_dma_protection: 1 if IOMMU DMA protection is active, 0 if not, -1 N/A
 * @deauthorization:  1 if the domain supports deauthorization, 0 if not, -1 N/A
 */
struct usbrep_usb4_info {
	uint16_t vendor_id;
	uint16_t device_id;
	int generation;
	int authorized;
	int rx_lanes;
	int tx_lanes;
	char vendor_name[USBREP_STR_MED];
	char device_name[USBREP_STR_MED];
	char nvm_version[USBREP_STR_SHORT];
	char rx_speed[USBREP_STR_SHORT];
	char tx_speed[USBREP_STR_SHORT];
	char unique_id[USBREP_STR_SHORT];
	char security[USBREP_STR_SHORT];
	int iommu_dma_protection;
	int deauthorization;
};

/**
 * struct usbrep_partner_info - Attributes for a remote USB-C partner
 * @supports_pd:      "yes" or "no"
 * @pd_rev:           Negotiated USB Power Delivery revision
 * @accessory_mode:   Active accessory mode (e.g. "none", "audio", "debug")
 * @usb_mode:         Active USB mode if reported
 * @has_identity:     True if partner identity VDOs were present
 * @id_header:        Raw ID Header VDO
 * @cert_stat:        Raw Cert Stat VDO (USB-IF XID)
 * @product_vdo:      Raw Product VDO (PID + bcdDevice)
 * @vid:              16-bit Vendor ID from id_header
 * @pid:              16-bit Product ID from product_vdo
 * @bcd_device:       16-bit bcdDevice from product_vdo
 * @vendor_name:      Vendor name resolved from usb.ids
 * @product_name:     Product name resolved from usb.ids
 * @host_capable:     True if partner supports USB Host mode
 * @device_capable:   True if partner supports USB Device mode
 * @modal_operation:  True if partner supports Alternate Modes
 */
struct usbrep_partner_info {
	char supports_pd[USBREP_STR_SHORT];
	char pd_rev[USBREP_STR_SHORT];
	char accessory_mode[USBREP_STR_SHORT];
	char usb_mode[USBREP_STR_SHORT];
	bool has_identity;
	uint32_t id_header;
	uint32_t cert_stat;
	uint32_t product_vdo;
	uint16_t vid;
	uint16_t pid;
	uint16_t bcd_device;
	char vendor_name[USBREP_STR_MED];
	char product_name[USBREP_STR_MED];
	bool host_capable;
	bool device_capable;
	bool modal_operation;
};

/**
 * struct usbrep_altmode_info - Attributes for a USB-C Alternate Mode
 * @svid:             Standard or Vendor ID (hex string, e.g. "ff01" for DP)
 * @mode:             Mode index
 * @vdo:              Mode VDO hex string
 * @active:           Whether the mode is currently active ("yes" / "no")
 * @description:      Human-readable description from sysfs or SVID table
 * @decoded_vdo:      Human-readable decoded VDO (e.g. DisplayPort pins)
 */
struct usbrep_altmode_info {
	char svid[USBREP_STR_SHORT];
	char mode[USBREP_STR_SHORT];
	char vdo[USBREP_STR_SHORT];
	char active[USBREP_STR_SHORT];
	char description[USBREP_STR_MED];
	char decoded_vdo[USBREP_STR_MED];
};

/**
 * struct usbrep_node - Generic node in the USB and cable topology tree
 * @type:             Discriminator for the payload union
 * @id:               Sysfs directory name (e.g. "3-4", "port0", "port0-cable")
 * @label:            Concise human-readable label displayed in the tree view
 * @sysfs_path:       Full path in /sys (empty for virtual group nodes)
 * @expanded:         Whether child nodes are currently visible in the UI
 * @state:            Live connection state (normal, new, or disconnected)
 * @state_since:      CLOCK_MONOTONIC timestamp (seconds) of last state change
 * @parent:           Parent node pointer (NULL for virtual root)
 * @children:         Dynamic array of child node pointers
 * @nr_children:      Number of children in @children
 * @cap_children:     Allocated capacity of @children
 * @data:             Type-specific metadata payload
 */
struct usbrep_node {
	enum usbrep_node_type type;
	char id[USBREP_STR_SHORT];
	char label[USBREP_STR_LONG];
	char sysfs_path[USBREP_PATH_MAX];
	bool expanded;
	enum usbrep_node_state state;
	time_t state_since;

	struct usbrep_node *parent;
	struct usbrep_node **children;
	size_t nr_children;
	size_t cap_children;

	union {
		struct usbrep_usb_info usb;
		struct usbrep_iface_info iface;
		struct usbrep_typec_port_info typec_port;
		struct usbrep_cable_info cable;
		struct usbrep_partner_info partner;
		struct usbrep_pdo_info pdo;
		struct usbrep_altmode_info altmode;
		struct usbrep_usb4_info usb4;
		struct usbrep_psy_info psy;
		struct usbrep_extcon_info extcon;
	} data;
};

/**
 * struct usbrep_tree - Root container and summary counters for a system scan
 * @root:             Virtual root node owning all top-level groups
 * @nr_typec_ports:   Count of discovered USB Type-C ports
 * @nr_cables:        Count of discovered USB-C cables
 * @nr_usb_buses:     Count of USB host controller buses
 * @nr_usb_devices:   Count of connected USB hubs and devices (excl. root hubs)
 * @nr_usb4_devices:  Count of USB4 / Thunderbolt routers and retimers
 * @nr_power_nodes:   Count of USB/PD/QC power supplies, batteries, and extcons
 */
struct usbrep_tree {
	struct usbrep_node *root;
	size_t nr_typec_ports;
	size_t nr_cables;
	size_t nr_usb_buses;
	size_t nr_usb_devices;
	size_t nr_usb4_devices;
	size_t nr_power_nodes;
};

/**
 * usbrep_tree_scan - Scan Linux sysfs for USB Type-C ports, cables, and devices
 * @tree: Output tree structure to populate (must be zeroed or freshly declared)
 *
 * Populates @tree with two top-level groups:
 *   1. USB-C Ports & Cables (/sys/class/typec)
 *   2. USB Bus Topology (/sys/bus/usb/devices)
 *
 * Return: 0 on success, negative errno-style value on fatal allocation error.
 */
int usbrep_tree_scan(struct usbrep_tree *tree);

/**
 * usbrep_tree_free - Release all memory owned by a scanned tree
 * @tree: Tree previously initialized by usbrep_tree_scan()
 */
void usbrep_tree_free(struct usbrep_tree *tree);

/**
 * usbrep_monotonic_sec - Return current CLOCK_MONOTONIC time in whole seconds
 *
 * Return: Monotonic seconds suitable for measuring highlight durations.
 */
time_t usbrep_monotonic_sec(void);

/**
 * usbrep_tree_merge - Merge a fresh sysfs scan into an existing live tree
 * @dst:     Existing live tree (updated in-place)
 * @fresh:   Newly scanned tree (consumed/emptied; caller still calls free)
 * @now:     Current monotonic timestamp from usbrep_monotonic_sec()
 * @added:   Optional out-counter for newly attached / reconnected nodes
 * @removed: Optional out-counter for newly disconnected nodes
 *
 * Preserves UI expansion state, marks newly plugged or reconnected nodes as
 * USBREP_STATE_NEW for USBREP_NEW_HIGHLIGHT_S seconds, and retains unplugged
 * nodes as USBREP_STATE_DISCONNECTED without discarding gathered metadata.
 *
 * Return: 0 on success, negative errno on allocation failure.
 */
int usbrep_tree_merge(struct usbrep_tree *dst, struct usbrep_tree *fresh,
		      time_t now, size_t *added, size_t *removed);

/**
 * usbrep_tree_expire_new - Expire newly-connected highlights older than 30s
 * @tree: Live tree to inspect
 * @now:  Current monotonic timestamp from usbrep_monotonic_sec()
 *
 * Return: true if at least one node transitioned from NEW to NORMAL.
 */
bool usbrep_tree_expire_new(struct usbrep_tree *tree, time_t now);

/**
 * usbrep_tree_refresh_power - Poll live voltage, current, and power telemetry
 * @tree: Live tree whose connected Type-C ports should be refreshed
 *
 * Skips disconnected nodes so unplugged devices are never re-probed.
 *
 * Return: true if any live power measurement or charging status changed.
 */
bool usbrep_tree_refresh_power(struct usbrep_tree *tree);

/**
 * usbrep_tree_find_id - Find the first node whose sysfs id matches @id
 * @tree: Scanned topology tree
 * @id:   Node id such as "3-4", "port0", "BAT0", or "domain0"
 *
 * Return: Matching node pointer, or NULL if @id is absent.
 */
struct usbrep_node *usbrep_tree_find_id(struct usbrep_tree *tree,
					const char *id);

/**
 * usbrep_power_hist_push - Append one live V/A/W sample to a history ring
 * @hist:       History ring to update
 * @voltage_uv: Sampled voltage in microvolts
 * @current_ua: Sampled signed current in microamps
 * @watts:      Sampled signed power in watts
 */
void usbrep_power_hist_push(struct usbrep_power_hist *hist, long voltage_uv,
			    long current_ua, double watts);

/**
 * usbrep_power_hist_sparkline - Render history watts as a UTF-8 sparkline
 * @hist: History ring to render
 * @buf:  Destination buffer
 * @len:  Size of @buf in bytes
 *
 * Writes one block glyph per stored sample, oldest first. An empty history
 * produces an empty string.
 */
void usbrep_power_hist_sparkline(const struct usbrep_power_hist *hist,
				 char *buf, size_t len);

/**
 * usbrep_power_hist_watts_range - Return min/max watts stored in @hist
 * @hist:  History ring to inspect
 * @min_w: Optional output for the lowest sampled wattage
 * @max_w: Optional output for the highest sampled wattage
 *
 * Return: true if @hist contains at least one sample.
 */
bool usbrep_power_hist_watts_range(const struct usbrep_power_hist *hist,
				   double *min_w, double *max_w);

/**
 * usbrep_node_type_str - Return a human-readable name for a node type
 * @type: Node type enum value
 *
 * Return: Constant English string describing @type.
 */
const char *usbrep_node_type_str(enum usbrep_node_type type);

/**
 * usbrep_usb_class_str - Return a human-readable USB class name
 * @cls: 8-bit USB bDeviceClass or bInterfaceClass value
 *
 * Return: Constant English class name.
 */
const char *usbrep_usb_class_str(uint8_t cls);

/**
 * usbrep_speed_str - Format a sysfs USB speed string with generation hint
 * @speed: Raw sysfs speed string in Mbps (e.g. "480", "5000")
 * @buf:   Destination buffer
 * @len:   Size of @buf in bytes
 */
void usbrep_speed_str(const char *speed, char *buf, size_t len);

#endif /* USBREP_H */
