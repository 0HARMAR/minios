/*
 * Kernel-side nl80211 scan entry.
 *
 * Upstream builds scan requests in nl80211_trigger_scan(): one allocation for
 * the request, the channel array, the inline SSID array and the inline IE
 * buffer; it fills rates/bssid/scan_start/wdev/wiphy, calls cfg80211_scan()
 * and then takes a netdev reference for the scan-done path.
 *
 * We do not have generic netlink (and do not want a userspace client), so the
 * same construction lives here, with plain arguments instead of nlattrs.
 * stack_scan.c must only trigger a scan and wait for cfg80211 to finish it;
 * all request details belong in this file.
 */
#include <linux/types.h>
#include <linux/err.h>
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <linux/netdevice.h>
#include <linux/slab.h>
#include <linux/etherdevice.h>
#include <net/cfg80211.h>
#include "core.h"

extern void nl80211_send_scan_start(struct cfg80211_registered_device *rdev,
				    struct wireless_dev *wdev);

static u32 minios_scan_rates(const struct wiphy *wiphy, enum nl80211_band band)
{
	const struct ieee80211_supported_band *sband = wiphy->bands[band];
	u32 n;

	if (!sband)
		return 0;
	n = sband->n_bitrates;
	if (n >= 32)
		return ~0u;
	return (u32)((1ULL << n) - 1);
}

/*
 * Build and submit one scan request, mirroring nl80211_trigger_scan().
 * @chans may be NULL to scan every channel currently allowed for @wdev.
 * Only one SSID is needed by the mini-OS bring-up; n_ssids is 0 or 1.
 */
int minios_nl80211_scan(struct wiphy *wiphy, struct wireless_dev *wdev,
			struct ieee80211_channel **chans, u32 n_channels,
			u32 n_ssids, const u8 *ssid, u32 ssid_len,
			const u8 *ie, u32 ie_len)
{
	struct cfg80211_registered_device *rdev = wiphy_to_rdev(wiphy);
	struct cfg80211_scan_request_int *request;
	struct ieee80211_channel *chan;
	u32 n_chans = 0, i, band;
	size_t size, ssids_offset, ie_offset;
	int ret;

	if (!wdev || !wdev->netdev)
		return -ENODEV;

	if (rdev->scan_req || rdev->scan_msg)
		return -EBUSY;

	if (n_ssids > 1)
		return -EINVAL;
	if (n_ssids && ssid_len > IEEE80211_MAX_SSID_LEN)
		return -EINVAL;

	/* Count the channels nl80211 would accept (disabled/forbidden filtered). */
	if (chans) {
		for (i = 0; i < n_channels; i++) {
			chan = chans[i];
			if (!chan || (chan->flags & IEEE80211_CHAN_DISABLED))
				continue;
			if (!cfg80211_wdev_channel_allowed(wdev, chan))
				continue;
			n_chans++;
		}
	} else {
		for (band = 0; band < NUM_NL80211_BANDS; band++) {
			const struct ieee80211_supported_band *sband =
				wiphy->bands[band];
			u32 j;

			if (!sband)
				continue;
			for (j = 0; j < sband->n_channels; j++) {
				chan = &sband->channels[j];
				if (chan->flags & IEEE80211_CHAN_DISABLED)
					continue;
				if (!cfg80211_wdev_channel_allowed(wdev, chan))
					continue;
				n_chans++;
			}
		}
	}

	if (!n_chans)
		return -EINVAL;

	/* One allocation: request + channels + ssids + ie, exactly like nl80211. */
	size = struct_size(request, req.channels, n_chans);
	ssids_offset = size;
	size = size_add(size, array_size(sizeof(*request->req.ssids), n_ssids));
	ie_offset = size;
	size = size_add(size, ie_len);

	request = kzalloc(size, GFP_KERNEL);
	if (!request)
		return -ENOMEM;

	if (n_ssids) {
		request->req.ssids = (void *)request + ssids_offset;
		request->req.ssids[0].ssid_len = (u8)ssid_len;
		if (ssid_len)
			memcpy(request->req.ssids[0].ssid, ssid, ssid_len);
	}
	request->req.n_ssids = n_ssids;

	if (ie_len) {
		request->req.ie = (void *)request + ie_offset;
		request->req.ie_len = ie_len;
		memcpy((void *)request->req.ie, ie, ie_len);
	}

	i = 0;
	if (chans) {
		for (u32 k = 0; k < n_channels && i < n_chans; k++) {
			chan = chans[k];
			if (!chan || (chan->flags & IEEE80211_CHAN_DISABLED))
				continue;
			if (!cfg80211_wdev_channel_allowed(wdev, chan))
				continue;
			request->req.channels[i++] = chan;
		}
	} else {
		for (band = 0; band < NUM_NL80211_BANDS; band++) {
			const struct ieee80211_supported_band *sband =
				wiphy->bands[band];
			u32 j;

			if (!sband)
				continue;
			for (j = 0; j < sband->n_channels; j++) {
				chan = &sband->channels[j];
				if (chan->flags & IEEE80211_CHAN_DISABLED)
					continue;
				if (!cfg80211_wdev_channel_allowed(wdev, chan))
					continue;
				request->req.channels[i++] = chan;
			}
		}
	}
	request->req.n_channels = i;

	for (band = 0; band < NUM_NL80211_BANDS; band++)
		request->req.rates[band] = minios_scan_rates(wiphy, band);

	eth_broadcast_addr(request->req.bssid);
	request->req.wdev = wdev;
	request->req.wiphy = wiphy;
	request->req.scan_start = jiffies;
	request->req.tsf_report_link_id = -1;

	rdev->scan_req = request;
	ret = cfg80211_scan(rdev);
	if (ret) {
		rdev->scan_req = NULL;
		kfree(request);
		return ret;
	}

	/*
	 * nl80211_trigger_scan() does both after a successful submission.  The
	 * event itself is a netlink detail and is stubbed here, but the netdev
	 * reference is required: ___cfg80211_scan_done() always dev_put()s it.
	 */
	nl80211_send_scan_start(rdev, wdev);
	dev_hold(wdev->netdev);
	return 0;
}
