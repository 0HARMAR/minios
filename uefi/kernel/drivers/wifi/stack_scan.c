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
extern irqreturn_t iwl_pcie_irq_handler(int irq, void *dev_id);
extern void klog(const char *fmt, ...);

#define TARGET_SSID "realme"

int wifi_scan_realme(void)
{
    struct wiphy *wiphy;
    struct cfg80211_registered_device *rdev;
    struct wireless_dev *wdev;
    struct cfg80211_scan_request_int *intreq;
    u32 n_channels = 0, i;
    int ret;

    if (!wifi_mvm_started || !wifi_hw)
        return -ENODEV;
    wiphy = wifi_hw->wiphy;
    if (!wiphy || list_empty(&wiphy->wdev_list))
        return -ENODEV;
    rdev = wiphy_to_rdev(wiphy);
    wdev = list_first_entry(&wiphy->wdev_list, struct wireless_dev, list);
    if (!wdev->netdev)
        return -ENODEV;

    if (wiphy->bands[NL80211_BAND_2GHZ])
        n_channels = wiphy->bands[NL80211_BAND_2GHZ]->n_channels;
    if (n_channels > 13) n_channels = 13;
    if (!n_channels || !wdev)
        return -ENODEV;

    intreq = (struct cfg80211_scan_request_int *)
        kzalloc(sizeof(*intreq) + n_channels * sizeof(struct ieee80211_channel *),
                GFP_KERNEL);
    if (!intreq)
        return -ENOMEM;

    for (i = 0; i < n_channels; i++)
        intreq->req.channels[i] =
            &wiphy->bands[NL80211_BAND_2GHZ]->channels[i];

    {
        static struct cfg80211_ssid ssid;
        ssid.ssid_len = sizeof(TARGET_SSID) - 1;
        memcpy(ssid.ssid, TARGET_SSID, ssid.ssid_len);
        intreq->req.ssids = &ssid;
        intreq->req.n_ssids = 1;
    }
    intreq->req.wdev = wdev;
    intreq->req.wiphy = wiphy;
    intreq->req.n_channels = n_channels;

    rdev->scan_req = intreq;
    ret = cfg80211_scan(rdev);
    klog("WIFI: cfg80211_scan ret=%d\n", ret);
    if (ret) {
        rdev->scan_req = NULL;
        return ret;
    }

    for (i = 0; i < 5000 && rdev->scan_req; i++) {
        iwl_pcie_irq_handler(0, wifi_trans);
        msleep(1);
    }
    if (rdev->scan_req) {
        klog("WIFI: scan timeout\n");
        return -ETIMEDOUT;
    }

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
        if (bss) params.bssid = bss->bssid;
        klog("WIFI: connect bss=%p\n", (void *)bss);
        ret = cfg80211_connect(rdev, wdev->netdev, &params, NULL, NULL);
        klog("WIFI: cfg80211_connect ret=%d\n", ret);
    }
    return ret;
}
