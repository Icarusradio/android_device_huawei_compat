/* SPDX-License-Identifier: Apache-2.0 */

#include "includes.h"

#include <linux/if.h>
#include <linux/sockios.h>
#include <sys/ioctl.h>

#include "common.h"
#include "driver_nl80211.h"
#include "linux_ioctl.h"
#include "utils/wpabuf.h"

#define HI1102_MAX_PRIV_CMD_SIZE 4096
#define HI1102_IOCTL_PRIV_CMD (SIOCDEVPRIVATE + 1)
#define HI1102_WPS_IE_MAX_SIZE 496

/* The Hi1102 WAL ioctl places its two length fields before inline data. */
struct hi1102_priv_cmd {
	int32_t total_len;
	int32_t used_len;
	char data[HI1102_MAX_PRIV_CMD_SIZE];
};

struct hi1102_p2p_noa {
	uint32_t start_time;
	uint32_t duration;
	uint32_t interval;
	uint8_t count;
	uint8_t reserved[3];
};

struct hi1102_p2p_ops {
	uint8_t ops_control;
	uint8_t ct_window;
	uint8_t pause_ops;
	uint8_t reserved;
};

struct hi1102_app_ie {
	uint32_t ie_len;
	uint8_t ie_type;
	uint8_t reserved[3];
	uint8_t ie[HI1102_WPS_IE_MAX_SIZE];
};

static int hi1102_priv_ioctl(struct i802_bss *bss, const void *data,
			     size_t data_len)
{
	struct hi1102_priv_cmd request = {};
	struct ifreq ifr = {};
	int ret;

	if (!bss || !bss->drv || !bss->drv->global || !data || data_len == 0 ||
	    data_len > sizeof(request.data)) {
		return -1;
	}

	request.total_len = data_len;
	request.used_len = data_len;
	os_memcpy(request.data, data, data_len);
	os_strlcpy(ifr.ifr_name, bss->ifname, sizeof(ifr.ifr_name));
	ifr.ifr_data = (void *)&request;

	ret = ioctl(bss->drv->global->ioctl_sock, HI1102_IOCTL_PRIV_CMD, &ifr);
	if (ret != 0) {
		return -1;
	}

	return 0;
}

static int hi1102_set_app_ie(struct i802_bss *bss, uint8_t ie_type,
			     const struct wpabuf *ie)
{
	static const char command[] = "SET_AP_WPS_P2P_IE ";
	struct hi1102_app_ie payload = {};
	char request[sizeof(command) - 1 + offsetof(struct hi1102_app_ie, ie) +
		     HI1102_WPS_IE_MAX_SIZE] = {};
	size_t ie_len = ie ? wpabuf_len(ie) : 0;
	size_t command_len = sizeof(command) - 1;
	size_t data_len = command_len + offsetof(struct hi1102_app_ie, ie) + ie_len;

	if (ie_len > HI1102_WPS_IE_MAX_SIZE ||
	    data_len > HI1102_MAX_PRIV_CMD_SIZE) {
		return -1;
	}
	if (ie_type != 0 && ie_type != 2 && ie_type != 4) {
		return -1;
	}

	payload.ie_len = ie_len;
	payload.ie_type = ie_type;
	if (ie_len > 0) {
		os_memcpy(payload.ie, wpabuf_head(ie), ie_len);
	}
	os_memcpy(request, command, command_len);
	os_memcpy(request + command_len, &payload,
		  offsetof(struct hi1102_app_ie, ie) + ie_len);

	return hi1102_priv_ioctl(bss, request, data_len);
}

int wpa_driver_nl80211_driver_cmd(void *priv, char *cmd, char *buf,
				  size_t buf_len)
{
	static const char country_prefix[] = "COUNTRY ";
	struct i802_bss *bss = priv;
	u8 address[ETH_ALEN];
	size_t command_len;
	int written;

	if (!bss || !cmd) {
		return -1;
	}

	command_len = os_strlen(cmd);
	if (command_len == sizeof(country_prefix) + 1 &&
	    os_strncmp(cmd, country_prefix, sizeof(country_prefix) - 1) == 0 &&
	    ((cmd[sizeof(country_prefix) - 1] == '0' &&
	      cmd[sizeof(country_prefix)] == '0') ||
	     (cmd[sizeof(country_prefix) - 1] >= 'A' &&
	      cmd[sizeof(country_prefix) - 1] <= 'Z' &&
	      cmd[sizeof(country_prefix)] >= 'A' &&
	      cmd[sizeof(country_prefix)] <= 'Z'))) {
		/* The kernel's country update accepts the standard world code "00". */
		return hi1102_priv_ioctl(bss, cmd, command_len + 1);
	}

	if (command_len == sizeof("MACADDR") - 1 && bss->drv &&
	    bss->drv->global &&
	    os_strcmp(cmd, "MACADDR") == 0 && buf && buf_len > 0) {
		if (linux_get_ifhwaddr(bss->drv->global->ioctl_sock, bss->ifname,
				       address) < 0) {
			return -1;
		}
		written = os_snprintf(buf, buf_len,
				      "Macaddr = " MACSTR, MAC2STR(address));
		if (os_snprintf_error(buf_len, written)) {
			return -1;
		}
		return written;
	}

	return -1;
}

int wpa_driver_set_p2p_noa(void *priv, u8 count, int start, int duration)
{
	static const char command[] = "P2P_SET_NOA ";
	struct i802_bss *bss = priv;
	struct hi1102_p2p_noa payload = {};
	char request[sizeof(command) - 1 + sizeof(payload)] = {};

	if (!bss || start < 0 || duration < 0) {
		return -1;
	}
	payload.start_time = start;
	payload.duration = duration;
	payload.interval = 0;
	payload.count = count;
	os_memcpy(request, command, sizeof(command) - 1);
	os_memcpy(request + sizeof(command) - 1, &payload, sizeof(payload));
	return hi1102_priv_ioctl(bss, request, sizeof(request));
}

int wpa_driver_get_p2p_noa(void *priv, u8 *buf, size_t len)
{
	/* The HI1102 WAL does not expose a P2P_GET_NOA private command. */
	return -1;
}

int wpa_driver_set_p2p_ps(void *priv, int legacy_ps, int opp_ps, int ctwindow)
{
	static const char command[] = "P2P_SET_PS ";
	struct i802_bss *bss = priv;
	struct hi1102_p2p_ops payload = {};
	char request[sizeof(command) - 1 + sizeof(payload)] = {};

	/* The private ABI cannot represent a requested legacy_ps change. */
	if (!bss || legacy_ps != -1 || opp_ps < 0 || opp_ps > 1 ||
	    ctwindow < 0 || ctwindow > 255) {
		return -1;
	}
	payload.ops_control = opp_ps;
	payload.ct_window = ctwindow;
	os_memcpy(request, command, sizeof(command) - 1);
	os_memcpy(request + sizeof(command) - 1, &payload, sizeof(payload));
	return hi1102_priv_ioctl(bss, request, sizeof(request));
}

int wpa_driver_set_ap_wps_p2p_ie(void *priv, const struct wpabuf *beacon,
				 const struct wpabuf *proberesp,
				 const struct wpabuf *assocresp)
{
	struct i802_bss *bss = priv;

	if (!bss || hi1102_set_app_ie(bss, 0, beacon) < 0 ||
	    hi1102_set_app_ie(bss, 2, proberesp) < 0 ||
	    hi1102_set_app_ie(bss, 4, assocresp) < 0) {
		return -1;
	}
	return 0;
}
