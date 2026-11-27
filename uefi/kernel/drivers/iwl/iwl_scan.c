// SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause
// Portions derived from Linux drivers/net/wireless/intel/iwlwifi
// (Copyright (C) Intel Corporation), used under BSD-3-Clause.

/*
 * iwl_scan.c - PHY/MAC/binding contexts and UMAC scan (B stage).
 *
 * Translations of the minimal Linux paths needed to scan:
 *   iwl_mvm_phy_ctxt_add()       (mvm/phy-ctxt.c:272)
 *   iwl_mvm_mac_ctxt_add()       (mvm/mac-ctxt.c:1398)
 *   iwl_mvm_binding_add_vif()    (mvm/binding.c:132)
 *   iwl_mvm_scan_umac_v15()      (mvm/scan.c:2604 -> v14_and_above)
 *   iwl_mvm_rx_rx_phy_cmd()/iwl_mvm_rx_rx_mpdu() result path
 *
 * The scan is a passive 2.4 GHz scan (FORCE_PASSIVE + PASS_ALL), so no
 * probe-request template is needed.  Beacon/probe-response frames are
 * parsed directly out of REPLY_RX_MPDU_CMD.
 */
#include "iwl_drv.h"
#include "log.h"
#include "string.h"
#include "delay.h"

#include "iwl_csr.h"
#include "iwl_fh.h"
#include "cmdhdr.h"
#include "commands.h"
#include "system.h"
#include "context.h"
#include "phy-ctxt.h"
#include "mac.h"
#include "binding.h"
#include "scan.h"
#include "datapath.h"
#include "power.h"
#include "rx.h"

#define IWL_SCAN_UID            0
#define IWL_CAPA_BINDING_CDB    39
#define IWL_SCAN_TIMEOUT_MS     15000
#define IWL_SCAN_MAX_RESULTS    32

#define IWL_80211_HDR_LEN       24
#define IWL_80211_BEACON_FIXED  12

static struct iwl_scan_req_umac_v17 g_scan_cmd;
static struct iwl_rx_phy_info g_last_phy;
static int g_have_phy;
static int g_results;

/* Send a context command and log the 32-bit command status response. */
static int iwl_cmd_status(u32 id, const void *data, u16 len, const char *name)
{
    u8 rsp[16];
    u16 rlen = 0;
    u32 status = 0;
    int ret;

    memset(rsp, 0, sizeof(rsp));
    ret = iwl_cmd_send_sync(id, data, len, rsp, sizeof(rsp), &rlen);
    if (rlen >= 4)
        status = (u32)rsp[0] | ((u32)rsp[1] << 8) |
                 ((u32)rsp[2] << 16) | ((u32)rsp[3] << 24);
    klog("IWL: %s ret=%d rsp_len=%u status=%u\n",
         name, ret, rlen, status);
    return ret;
}

/* iwl_send_tx_ant_cfg(): must precede the PHY/MAC contexts. */
static int iwl_tx_ant_cfg(void)
{
    struct iwl_tx_ant_cfg_cmd {
        __le32 valid;
    } __packed cmd;

    cmd.valid = cpu_to_le32(iwl.tx_chains & 0x3);
    return iwl_cmd_status(WIDE_ID(LEGACY_GROUP, TX_ANT_CONFIGURATION_CMD),
                          &cmd, sizeof(cmd), "TX_ANT_CFG");
}

/*
 * iwl_mvm_get_current_regdomain(): query the FW's current MCC with
 * alpha2 "ZZ" and MCC_SOURCE_GET_CURRENT.  Sets the LAR regdomain that
 * allows scanning.
 */
static int __attribute__((unused)) iwl_mcc_get_current(void)
{
    struct {
        __le16 mcc;
        u8 source_id;
        u8 reserved;
        __le32 key;
        u8 reserved2[20];
    } __packed cmd;
    u8 rsp[64];
    u16 rlen = 0;
    u32 status;
    int ret;

    if (!(iwl_has_capa(1) && iwl.nvm_lar))
        return 0;               /* LAR disabled by NVM */

    memset(&cmd, 0, sizeof(cmd));
    cmd.mcc = cpu_to_le16((u16)(('Z' << 8) | 'Z'));
    cmd.source_id = 0x10;        /* MCC_SOURCE_GET_CURRENT */

    memset(rsp, 0, sizeof(rsp));
    ret = iwl_cmd_send_sync(WIDE_ID(LEGACY_GROUP, MCC_UPDATE_CMD),
                            &cmd, sizeof(cmd), rsp, sizeof(rsp), &rlen);
    status = rlen >= 4 ?
        ((u32)rsp[0] | ((u32)rsp[1] << 8) | ((u32)rsp[2] << 16) |
         ((u32)rsp[3] << 24)) : 0xffffffffU;
    klog("IWL: MCC_UPDATE ret=%d len=%u status=0x%x\n",
         ret, rlen, status);
    return ret;
}

/* iwl_mvm_config_scan(): reduced SCAN_CFG_CMD v5 layout. */
static int iwl_scan_config(void)
{
    struct iwl_scan_config cfg;
    u8 ver = iwl_fw_cmd_ver(WIDE_ID(IWL_ALWAYS_LONG_GROUP, SCAN_CFG_CMD),
                            0);

    memset(&cfg, 0, sizeof(cfg));
    cfg.bcast_sta_id = ver < 5 ? 0xff : 0;
    cfg.tx_chains = cpu_to_le32(iwl.tx_chains & 0x3);
    cfg.rx_chains = cpu_to_le32(iwl.rx_chains & 0x3);

    klog("IWL: SCAN_CFG ver=%u bcast_sta=%u\n", ver, cfg.bcast_sta_id);
    return iwl_cmd_send_sync(
        WIDE_ID(IWL_ALWAYS_LONG_GROUP, SCAN_CFG_CMD),
        &cfg, sizeof(cfg), (void *)0, 0, (u16 *)0);
}

/*
 * iwl_mvm_power_update_mac() for a non-associated station, power scheme BPS:
 * keep_alive=25s, POWER_SAVE_ENA, no PM_ENA (vif->cfg.ps is false).
 */
static int iwl_power_update_mac(void)
{
    struct iwl_mac_power_cmd cmd;

    memset(&cmd, 0, sizeof(cmd));
    cmd.id_and_color = cpu_to_le32(FW_CMD_ID_AND_COLOR(0, 0));
    cmd.keep_alive_seconds = cpu_to_le16(25);
    cmd.flags = cpu_to_le16(POWER_FLAGS_POWER_SAVE_ENA_MSK);

    return iwl_cmd_status(WIDE_ID(LEGACY_GROUP, MAC_PM_POWER_TABLE),
                          &cmd, sizeof(cmd), "POWER_TABLE");
}

/* _iwl_mvm_disable_beacon_filter(): all-zero command, BF disabled. */
static int iwl_beacon_filter_disable(void)
{
    struct iwl_beacon_filter_cmd cmd;
    u16 len;

    memset(&cmd, 0, sizeof(cmd));

    /* IWL_UCODE_TLV_API_BEACON_FILTER_V4 (47) is set in this firmware. */
    if (iwl_has_api(47))
        len = sizeof(cmd);
    else
        len = (u16)offsetof(struct iwl_beacon_filter_cmd,
                            bf_threshold_absolute_low);

    return iwl_cmd_status(WIDE_ID(LEGACY_GROUP, REPLY_BEACON_FILTERING_CMD),
                          &cmd, len, "BEACON_FILTER");
}

static int iwl_phy_ctxt_add(void)
{
    struct iwl_phy_context_cmd cmd;
    u8 ver;
    u8 rlc_ver;

    memset(&cmd, 0, sizeof(cmd));

    cmd.id_and_color = cpu_to_le32(FW_CMD_ID_AND_COLOR(0, 0));
    cmd.action = cpu_to_le32(FW_CTXT_ACTION_ADD);

    cmd.ci.channel = cpu_to_le32(1);
    cmd.ci.band = 1;              /* PHY_BAND_24 */
    cmd.ci.width = 0;             /* PHY_LEGACY_CHANNEL_20 */
    cmd.ci.ctrl_pos = 0;
    cmd.lmac_id = cpu_to_le32(IWL_LMAC_24G_INDEX);

    /*
     * For PHY_CONTEXT cmd ver 3-6 the rxchain_info field is reserved when
     * the firmware advertises RLC_CONFIG_CMD >= 2 (it is offloaded).  This
     * firmware reports RLC version 2, so leave the field zero.
     */
    ver = iwl_fw_cmd_ver(WIDE_ID(LEGACY_GROUP, PHY_CONTEXT_CMD), 1);
    rlc_ver = iwl_fw_cmd_ver(WIDE_ID(DATA_PATH_GROUP, RLC_CONFIG_CMD), 0);
    klog("IWL: PHY_CONTEXT ver=%u RLC ver=%u\n", ver, rlc_ver);
    if (ver < 3) {
        klog("IWL: unsupported PHY_CONTEXT version %u\n", ver);
        return -1;
    }
    if (rlc_ver < 2) {
        u32 rxchain = (iwl.rx_chains & 0x3) << PHY_RX_CHAIN_VALID_POS;
        rxchain |= 2U << PHY_RX_CHAIN_CNT_POS;
        rxchain |= 2U << PHY_RX_CHAIN_MIMO_CNT_POS;
        cmd.rxchain_info = cpu_to_le32(rxchain);
    }

    return iwl_cmd_status(WIDE_ID(LEGACY_GROUP, PHY_CONTEXT_CMD),
                          &cmd, sizeof(cmd), "PHY_CONTEXT");
}

static int iwl_mac_ctxt_add(void)
{
    struct iwl_mac_ctx_cmd cmd;

    memset(&cmd, 0, sizeof(cmd));

    cmd.id_and_color = cpu_to_le32(FW_CMD_ID_AND_COLOR(0, 0));
    cmd.action = cpu_to_le32(FW_CTXT_ACTION_ADD);
    cmd.mac_type = cpu_to_le32(FW_MAC_TYPE_BSS_STA);
    cmd.tsf_id = cpu_to_le32(0);

    memcpy(cmd.node_addr, iwl.mac, ETH_ALEN);
    memset(cmd.bssid_addr, 0xff, ETH_ALEN);

    /* wl_mvm_ack_rates() with no basic rates: mandatory ACK rates. */
    cmd.cck_rates = cpu_to_le32(0x0f);   /* 1, 2, 5.5, 11 */
    cmd.ofdm_rates = cpu_to_le32(0x15);  /* 6, 12, 24 */
    /*
     * iwl_mvm_mac_ctxt_cmd_sta(): not associated, so allow foreign BSS
     * beacons through in addition to group-addressed frames.
     */
    cmd.filter_flags = cpu_to_le32(MAC_FILTER_ACCEPT_GRP |
                                   MAC_FILTER_IN_BEACON);

    /* mac80211 initialises hw->conf.listen_interval to 5. */
    cmd.sta.listen_interval = cpu_to_le32(5);

    return iwl_cmd_status(WIDE_ID(LEGACY_GROUP, MAC_CONTEXT_CMD),
                          &cmd, sizeof(cmd), "MAC_CONTEXT");
}

static int iwl_binding_add(void)
{
    struct iwl_binding_cmd cmd;
    int size;

    memset(&cmd, 0, sizeof(cmd));

    if (iwl_has_capa(IWL_CAPA_BINDING_CDB)) {
        size = sizeof(cmd);
        cmd.lmac_id = cpu_to_le32(IWL_LMAC_24G_INDEX);
    } else {
        size = sizeof(struct iwl_binding_cmd_v1);
    }

    cmd.id_and_color = cpu_to_le32(FW_CMD_ID_AND_COLOR(0, 0));
    cmd.action = cpu_to_le32(FW_CTXT_ACTION_ADD);
    cmd.phy = cpu_to_le32(FW_CMD_ID_AND_COLOR(0, 0));
    cmd.macs[0] = cpu_to_le32(FW_CMD_ID_AND_COLOR(0, 0));
    cmd.macs[1] = cpu_to_le32(FW_CTXT_INVALID);
    cmd.macs[2] = cpu_to_le32(FW_CTXT_INVALID);

    return iwl_cmd_status(WIDE_ID(LEGACY_GROUP, BINDING_CONTEXT_CMD),
                          &cmd, (u16)size, "BINDING");
}

static void iwl_scan_fill(struct iwl_scan_req_umac_v17 *cmd)
{
    struct iwl_scan_general_params_v11 *gp = &cmd->scan_params.general_params;
    struct iwl_scan_channel_params_v7 *cp = &cmd->scan_params.channel_params;
    struct iwl_scan_periodic_parms_v1 *pp = &cmd->scan_params.periodic_params;
    u32 i;

    memset(cmd, 0, sizeof(*cmd));

    cmd->uid = cpu_to_le32(IWL_SCAN_UID);
    cmd->ooc_priority = cpu_to_le32(IWL_SCAN_PRIORITY_EXT_6);

    gp->flags = cpu_to_le16(IWL_UMAC_SCAN_GEN_FLAGS_V2_PASS_ALL |
                            IWL_UMAC_SCAN_GEN_FLAGS_V2_FORCE_PASSIVE |
                            IWL_UMAC_SCAN_GEN_FLAGS_V2_ADAPTIVE_DWELL);
    gp->adwell_default_2g = 2;     /* IWL_SCAN_ADWELL_DEFAULT_LB_N_APS */
    gp->adwell_default_5g = 8;     /* IWL_SCAN_ADWELL_DEFAULT_HB_N_APS */
    gp->adwell_default_social_chn = 10;
    gp->adwell_max_budget = cpu_to_le16(300);
    gp->scan_start_mac_or_link_id = 0;
    gp->active_dwell[0] = 10;      /* IWL_SCAN_DWELL_ACTIVE */
    gp->active_dwell[1] = 10;
    gp->passive_dwell[0] = 110;    /* IWL_SCAN_DWELL_PASSIVE */
    gp->passive_dwell[1] = 110;
    gp->scan_priority = cpu_to_le32(IWL_SCAN_PRIORITY_EXT_6);

    /* IWL_SCAN_TYPE_WILD timing for an idle, unassociated station. */
    gp->max_out_of_time[0] = cpu_to_le32(120);
    gp->max_out_of_time[1] = cpu_to_le32(120);
    gp->suspend_time[0] = cpu_to_le32(30);
    gp->suspend_time[1] = cpu_to_le32(30);

    pp->schedule[0].interval = cpu_to_le16(0);
    pp->schedule[0].iter_count = 1;
    pp->delay = cpu_to_le16(0);

    cp->flags = 0;
    cp->count = 13;
    for (i = 0; i < 13; i++) {
        cp->channel_config[i].channel_num = (u8)(i + 1);
        cp->channel_config[i].v2.band = 1;      /* PHY_BAND_24 */
        cp->channel_config[i].v2.iter_count = 1;
        cp->channel_config[i].v2.iter_interval = cpu_to_le16(0);
    }
}

static int iwl_scan_parse_mpdu(const struct iwl_rx_msg *msg)
{
    const u8 *res = msg->data;
    const u8 *frame;
    u16 byte_count;
    u16 fc;
    u8 subtype;
    const u8 *bssid;
    const u8 *ies;
    u32 ies_len;
    u32 off;
    u8 ssid[33];
    u32 ssid_len = 0;
    u8 chan = 0;
    int rssi = 0;

    if (msg->len < sizeof(struct iwl_rx_mpdu_res_start) + 4)
        return 0;

    byte_count = (u16)(res[0] | (res[1] << 8));
    if (byte_count < IWL_80211_HDR_LEN ||
        msg->len < 4 + byte_count + 4)
        return 0;

    frame = msg->data + sizeof(struct iwl_rx_mpdu_res_start);
    fc = (u16)(frame[0] | (frame[1] << 8));

    if (((fc >> 2) & 3) != 0)               /* management only */
        return 0;
    subtype = (u8)((fc >> 4) & 0xf);
    if (subtype != 8 && subtype != 5)       /* beacon / probe response */
        return 0;

    bssid = frame + 16;
    ies = frame + IWL_80211_HDR_LEN + IWL_80211_BEACON_FIXED;
    ies_len = byte_count - IWL_80211_HDR_LEN - IWL_80211_BEACON_FIXED;

    off = 0;
    while (off + 2 <= ies_len) {
        u8 id = ies[off];
        u8 len = ies[off + 1];

        if (off + 2 + len > ies_len)
            break;
        if (id == 0 && len <= 32 && ssid_len == 0) {
            memcpy(ssid, ies + off + 2, len);
            ssid[len] = '\0';
            ssid_len = len;
        } else if (id == 3 && len == 1) {
            chan = ies[off + 2];
        }
        off += 2 + len;
    }

    if (g_have_phy) {
        u32 val = le32_to_cpu(
            g_last_phy.non_cfg_phy[IWL_RX_INFO_ENERGY_ANT_ABC_IDX]);
        int ea = (int)(val & 0xff);
        int eb = (int)((val >> 8) & 0xff);

        if (ea)
            rssi = -ea;
        if (eb && -eb < rssi)
            rssi = -eb;
    }

    if (g_results < IWL_SCAN_MAX_RESULTS) {
        klog("IWL: AP %02x:%02x:%02x:%02x:%02x:%02x ch=%u rssi=%d "
             "ssid='%s'\n",
             bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5],
             chan, rssi, ssid_len ? (const char *)ssid : "");
        g_results++;
    }

    return 0;
}

int iwl_scan_run(void)
{
    int ret;
    u32 ms;

    /*
     * MCC_UPDATE needs LARI_CONFIG_CHANGE (BIOS DSM tables) first; that
     * port is still pending.  Do not send MCC yet, it makes this firmware
     * raise SW_ERR.  Passive scan is attempted with the FW default domain.
     */
    klog("IWL: MCC skipped (LARI config not ported yet)\n");

    klog("IWL: selecting TX antennas\n");
    ret = iwl_tx_ant_cfg();
    if (ret) {
        klog("IWL: TX_ANT_CONFIGURATION_CMD failed %d\n", ret);
        return ret;
    }

    /*
     * Linux order at interface add: MAC context first (mac80211
     * add_interface), then PHY context (add_chanctx), then binding
     * (assign_vif_chanctx).
     */
    /* iwl_mvm_send_bt_init_conf(): mode NW + high band retry. */
    {
        struct {
            __le32 mode;
            __le32 enabled_modules;
        } __packed bt;

        bt.mode = cpu_to_le32(1);              /* BT_COEX_NW */
        /* HIGH_BAND_RET | MPLUT (capa 67 is set) */
        bt.enabled_modules = cpu_to_le32((1U << 4) | 1U);
        ret = iwl_cmd_status(WIDE_ID(LEGACY_GROUP, BT_CONFIG),
                             &bt, sizeof(bt), "BT_CONFIG");
        if (ret) {
            klog("IWL: BT_CONFIG failed %d\n", ret);
            return ret;
        }
    }

    /* iwl_mvm_power_update_device(): device-wide power table. */
    {
        struct iwl_device_power_cmd pcmd;

        memset(&pcmd, 0, sizeof(pcmd));
        pcmd.flags = cpu_to_le16(DEVICE_POWER_FLAGS_POWER_SAVE_ENA_MSK);
        ret = iwl_cmd_status(WIDE_ID(LEGACY_GROUP, POWER_TABLE_CMD),
                             &pcmd, sizeof(pcmd), "POWER_TABLE_DEV");
        if (ret) {
            klog("IWL: POWER_TABLE_CMD failed %d\n", ret);
            return ret;
        }
    }

    klog("IWL: scan configuration\n");
    ret = iwl_scan_config();
    if (ret) {
        klog("IWL: SCAN_CFG failed %d\n", ret);
        return ret;
    }

    klog("IWL: adding MAC context\n");
    ret = iwl_mac_ctxt_add();
    if (ret) {
        klog("IWL: MAC_CONTEXT_CMD failed %d\n", ret);
        return ret;
    }

    klog("IWL: power table\n");
    ret = iwl_power_update_mac();
    if (ret) {
        klog("IWL: POWER_TABLE failed %d\n", ret);
        return ret;
    }

    klog("IWL: disabling beacon filter\n");
    ret = iwl_beacon_filter_disable();
    if (ret) {
        klog("IWL: BEACON_FILTER failed %d\n", ret);
        return ret;
    }

    klog("IWL: adding PHY context\n");
    ret = iwl_phy_ctxt_add();
    if (ret) {
        klog("IWL: PHY_CONTEXT_CMD failed %d\n", ret);
        return ret;
    }

    klog("IWL: adding binding\n");
    ret = iwl_binding_add();
    if (ret) {
        klog("IWL: BINDING_CONTEXT_CMD failed %d\n", ret);
        return ret;
    }

    /* iwl_mvm_power_update_mac() is also called from assign_vif_chanctx. */
    iwl_power_update_mac();

    iwl_scan_fill(&g_scan_cmd);
    klog("IWL: SCAN_REQ_UMAC (ver %u, passive 1-13, %u bytes)\n",
         iwl_fw_cmd_ver(WIDE_ID(IWL_ALWAYS_LONG_GROUP, SCAN_REQ_UMAC),
                        IWL_FW_CMD_VER_UNKNOWN),
         (u32)sizeof(g_scan_cmd));

    {
        u8 rsp[64];
        u16 rlen = 0;
        u32 k;

        memset(rsp, 0, sizeof(rsp));
        ret = iwl_cmd_send_sync(WIDE_ID(IWL_ALWAYS_LONG_GROUP,
                                        SCAN_REQ_UMAC),
                                &g_scan_cmd, (u16)sizeof(g_scan_cmd),
                                rsp, sizeof(rsp), &rlen);
        klog("IWL: scan request ret=%d rsp_len=%u", ret, rlen);
        for (k = 0; k < rlen && k < 8; k++)
            klog(" %02x", rsp[k]);
        klog("\n");
        if (ret)
            return ret;
    }

    for (ms = 0; ms < IWL_SCAN_TIMEOUT_MS; ms++) {
        struct iwl_rx_msg msg;
        int r = iwl_rx_poll_msg(&msg);

        if (r > 0) {
            if (msg.cmd == REPLY_RX_PHY_CMD && msg.group == 0 &&
                msg.len >= sizeof(struct iwl_rx_phy_info)) {
                memcpy(&g_last_phy, msg.data,
                       sizeof(struct iwl_rx_phy_info));
                g_have_phy = 1;
            } else if (msg.cmd == REPLY_RX_MPDU_CMD && msg.group == 0) {
                iwl_scan_parse_mpdu(&msg);
            } else if (msg.cmd == SCAN_COMPLETE_UMAC && msg.group == 0 &&
                       msg.len >= sizeof(struct iwl_umac_scan_complete)) {
                const struct iwl_umac_scan_complete *done =
                    (const struct iwl_umac_scan_complete *)msg.data;

                klog("IWL: SCAN_COMPLETE uid=%u status=%u ebs=%u results=%d\n",
                     le32_to_cpu(done->uid), done->status,
                     done->ebs_status, g_results);
                return 0;
            } else if (msg.cmd == SCAN_ITERATION_COMPLETE_UMAC &&
                       msg.group == 0) {
                klog("IWL: scan iteration complete\n");
            } else {
                klog("IWL: scan msg cmd=0x%02x group=%u len=%u\n",
                     msg.cmd, msg.group, msg.len);
            }
            continue;
        }

        if (r == 0)
            delay_ms(1);
    }

    klog("IWL: scan timeout, results=%d\n", g_results);
    return -1;
}
