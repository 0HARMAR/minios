/* Direct cfg80211 scan + open connect entry (no nl80211/netlink). */
#include <linux/types.h>
#include <linux/errno.h>
#include <linux/delay.h>
#include <linux/string.h>
#include <linux/etherdevice.h>
#include <net/cfg80211.h>
#include <net/mac80211.h>
#include "core.h"

extern struct ieee80211_hw *wifi_hw;
extern int wifi_mvm_started;
extern struct iwl_trans *wifi_trans;

/* Set once a scan completed; iwl_mvm skips the post-scan MCC update then. */
int minios_scan_done;
extern void minios_poll(void);
extern void delay_ms(unsigned int);
extern void klog(const char *fmt, ...);

#define TARGET_SSID "realme"

/*
 * One scan through cfg80211/mac80211/iwlwifi.  Kept separate from the policy
 * in wifi_scan_realme() so the bring-up can try a minimal passive scan first
 * and widen it step by step: every firmware assert costs a reboot.
 */
static int scan_once(struct wiphy *wiphy, struct cfg80211_registered_device *rdev,
                     struct wireless_dev *wdev, struct ieee80211_channel **chans,
                     u32 n_channels, int n_ssids, const char *ssid_str,
                     const char *tag)
{
    struct cfg80211_scan_request_int *intreq;
    static struct cfg80211_ssid ssid;
    u32 i, polls;
    int ret;

    intreq = (struct cfg80211_scan_request_int *)
        kzalloc(sizeof(*intreq) + n_channels * sizeof(struct ieee80211_channel *),
                GFP_KERNEL);
    if (!intreq)
        return -ENOMEM;

    for (i = 0; i < n_channels; i++)
        intreq->req.channels[i] = chans[i];

    if (n_ssids && ssid_str) {
        u32 len = strlen(ssid_str);

        if (len > sizeof(ssid.ssid))
            len = sizeof(ssid.ssid);
        memset(&ssid, 0, sizeof(ssid));
        ssid.ssid_len = len;
        memcpy(ssid.ssid, ssid_str, len);
        intreq->req.ssids = &ssid;
        intreq->req.n_ssids = n_ssids;
    }

    intreq->req.wdev = wdev;
    intreq->req.wiphy = wiphy;
    intreq->req.n_channels = n_channels;

    /*
     * nl80211 fills the per-band rate bitmap of a scan request; mac80211 turns
     * it into the supported-rates element of the probe request via
     * ieee80211_put_srates_elem(..., ~rate_mask, ...).  Leaving it zero masks
     * *every* rate out, so the probe template ends up with a zero-length rates
     * element (band_data[0].len = 5 == 2 bytes empty rates + 3 bytes DS) and
     * the firmware has no rate to transmit the probe with.  Ask for all rates.
     */
    {
        int band;

        for (band = 0; band < NUM_NL80211_BANDS; band++)
            intreq->req.rates[band] = ~0u;
    }

    klog("SCAN[%s]: n_ch=%u n_ssid=%d\n", tag, n_channels, n_ssids);

    rdev->scan_req = intreq;
    ret = cfg80211_scan(rdev);
    klog("SCAN[%s]: cfg80211_scan=%d\n", tag, ret);
    if (ret) {
        rdev->scan_req = NULL;
        return ret;
    }

    polls = 0;
    while (rdev->scan_req && polls < 10000) {
        minios_poll();
        msleep(1);
        polls++;
    }
    if (rdev->scan_req) {
        klog("SCAN[%s]: timeout after %u ms\n", tag, (unsigned)polls);
        rdev->scan_req = NULL;
        return -ETIMEDOUT;
    }
    klog("SCAN[%s]: done in %u ms\n", tag, (unsigned)polls);
    {
        extern struct cfg80211_bss *cfg80211_get_bss(struct wiphy *wiphy,
                                                     struct ieee80211_channel *channel,
                                                     const u8 *bssid,
                                                     const u8 *ssid,
                                                     unsigned long ssid_len,
                                                     enum ieee80211_bss_type type,
                                                     enum ieee80211_privacy privacy);
        struct cfg80211_bss *found;

        extern int minios_bss_count;

        minios_scan_done = 1;

        found = cfg80211_get_bss(wiphy, (struct ieee80211_channel *)0,
                                 (const u8 *)0, TARGET_SSID,
                                 strlen(TARGET_SSID),
                                 IEEE80211_BSS_TYPE_ANY,
                                 IEEE80211_PRIVACY_ANY);
        klog("SCAN[%s]: result bss=%p stored=%d\n", tag, (void *)found,
             minios_bss_count);

        if (!found) {
            /* prove results exist even when the target SSID is absent */
            found = cfg80211_get_bss(wiphy, (struct ieee80211_channel *)0,
                                     (const u8 *)0, (const u8 *)0, 0,
                                     IEEE80211_BSS_TYPE_ANY,
                                     IEEE80211_PRIVACY_ANY);
            if (found)
                klog("SCAN[%s]: first bss=%p bssid=%02x:%02x:%02x:%02x:%02x:%02x freq=%u\n",
                     tag, (void *)found,
                     found->bssid[0], found->bssid[1], found->bssid[2],
                     found->bssid[3], found->bssid[4], found->bssid[5],
                     found->channel ? found->channel->center_freq : 0);
        }
    }
    return 0;
}

int wifi_scan_realme(void)
{
    struct wiphy *wiphy;
    struct cfg80211_registered_device *rdev;
    struct wireless_dev *wdev;
    struct ieee80211_channel *band[13];
    struct ieee80211_channel *one[1];
    u32 n_band = 0, i;
    int ret;

    if (!wifi_mvm_started || !wifi_hw) {
        klog("SCAN: no hw (mvm=%d hw=%p)\n", wifi_mvm_started,
             (void *)wifi_hw);
        return -ENODEV;
    }
    wiphy = wifi_hw->wiphy;
    if (!wiphy || list_empty(&wiphy->wdev_list)) {
        klog("SCAN: wiphy=%p wdev_list=%s\n", (void *)wiphy,
             wiphy ? (list_empty(&wiphy->wdev_list) ? "empty" : "ok") : "null");
        return -ENODEV;
    }
    rdev = wiphy_to_rdev(wiphy);
    wdev = list_first_entry(&wiphy->wdev_list, struct wireless_dev, list);
    if (!wdev->netdev) {
        klog("SCAN: wdev=%p has no netdev\n", (void *)wdev);
        return -ENODEV;
    }

    {
        int oret = dev_open(wdev->netdev, (struct netlink_ext_ack *)0);

        klog("SCAN: dev_open=%d\n", oret);
        if (oret)
            return oret;
    }

    /*
     * nl80211 drops channels the current regulatory domain forbids before
     * handing a scan request to the driver; calling cfg80211_scan() directly
     * skips that check, so do it here.
     */
    klog("SCAN: regd=%s band_n=%u\n",
         wiphy->regd ? wiphy->regd->alpha2 : "none",
         wiphy->bands[NL80211_BAND_2GHZ] ?
             wiphy->bands[NL80211_BAND_2GHZ]->n_channels : 0);

    if (wiphy->bands[NL80211_BAND_2GHZ]) {
        for (i = 0; i < wiphy->bands[NL80211_BAND_2GHZ]->n_channels &&
                    i < 13; i++) {
            struct ieee80211_channel *c =
                &wiphy->bands[NL80211_BAND_2GHZ]->channels[i];

            klog("SCAN: ch%u %u MHz flags=0x%x\n", i, c->center_freq,
                 (unsigned)c->flags);
            if (c->flags & IEEE80211_CHAN_DISABLED)
                continue;
            band[n_band++] = c;
        }
    }
    klog("SCAN: usable=%u\n", n_band);
    if (!n_band)
        return -EINVAL;

    /* A single well-known channel first, to bisect the failure cheaply. */
    for (i = 0; i < n_band; i++)
        if (band[i]->center_freq == 2437)
            break;
    one[0] = (i < n_band) ? band[i] : band[0];

    /*
     * Let the firmware settle before the first scan.  Linux has seconds between
     * "ip link up" (iwl_mvm_up) and the first scan because userspace is
     * involved; starting within the same poll loop made the firmware complete
     * the scan instantly with zero iterations, or crash when it had to
     * transmit.  Keep servicing the device while waiting.
     */
    {
        int settle;

        for (settle = 0; settle < 100; settle++) {
            minios_poll();
            delay_ms(1);
        }
    }

    /* Single-channel staged scans are disabled for now: Linux always scans
     * the whole channel list, and the firmware may mishandle a 1-channel
     * active scan (it dies ~0.4s after the command). */
    ret = 0;
    if (ret)
        return ret;

    ret = 0;
    if (ret)
        return ret;

    /* Exactly what "iw dev wlan0 scan" does: all channels, no SSIDs. */
    ret = scan_once(wiphy, rdev, wdev, band, n_band, 1, (const char *)0, "full");
    if (ret)
        return ret;

    {
        struct cfg80211_connect_params params;
        struct cfg80211_bss *bss;

        memset(&params, 0, sizeof(params));
        params.ssid = (const u8 *)TARGET_SSID;
        params.ssid_len = sizeof(TARGET_SSID) - 1;
        params.auth_type = NL80211_AUTHTYPE_OPEN_SYSTEM;
        bss = cfg80211_get_bss(wiphy, NULL, NULL, params.ssid,
                               params.ssid_len, IEEE80211_BSS_TYPE_ESS,
                               IEEE80211_PRIVACY_ANY);
        if (bss)
            params.bssid = bss->bssid;
        klog("WIFI: connect bss=%p\n", (void *)bss);
        ret = cfg80211_connect(rdev, wdev->netdev, &params, NULL, NULL);
        klog("WIFI: cfg80211_connect ret=%d\n", ret);

        if (ret == 0) {
            /* Let the auth/assoc exchange run and watch the connection
             * state, so the log shows whether the AP answered. */
            int wait;

            for (wait = 0; wait < 20000; wait++) {
                minios_poll();
                msleep(1);
                if ((wait % 1000) == 0)
                    klog("WIFI: waiting connected=%d (%d ms)\n",
                         (int)wdev->connected, wait);
                if (wdev->connected)
                    break;
            }
            klog("WIFI: final connected=%d\n", (int)wdev->connected);
        }
    }
    return ret;
}
