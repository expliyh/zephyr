/* main.c - Application main entry point */

/*
 * Copyright (c) 2015-2016 Intel Corporation
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/types.h>
#include <stddef.h>
#include <string.h>
#include <errno.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/kernel.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/classic/hfp_hf.h>
#include <zephyr/bluetooth/classic/sco.h>
#include <zephyr/settings/settings.h>

#include "pcm.h"
#include "codec.h"

static struct bt_conn *active_sco_conn;
static struct bt_conn *hf_acl;
static struct bt_hfp_hf *hfp_hf;

static void hf_connected(struct bt_conn *conn, struct bt_hfp_hf *hf)
{
	hf_acl = conn;
	hfp_hf = hf;
	printk("HFP HF Connected!\n");
}

static void hf_disconnected(struct bt_hfp_hf *hf)
{
	hf_acl = NULL;
	hfp_hf = NULL;
	printk("HFP HF Disconnected!\n");
}

static void pcm_rx_cb(const uint8_t *data, uint32_t len)
{
	int err;

	if (active_sco_conn == NULL) {
		return;
	}

	err = codec_tx(data, len);
	if (err != 0) {
		printk("Failed to transmit PCM data: %d\n", err);
	}
}

static void codec_rx_cb(const uint8_t *data, uint32_t len)
{
	int err;

	if (active_sco_conn == NULL) {
		return;
	}

	err = pcm_tx(data, len);
	if (err != 0) {
		printk("Failed to transmit Codec data: %d\n", err);
	}
}

static void sco_chan_connected(struct bt_sco_chan *chan)
{
	struct bt_conn_info info;
	int err;

	printk("HF SCO connected\n");
	active_sco_conn = bt_conn_ref(chan->sco);

	err = bt_conn_get_info(chan->sco, &info);
	if (err != 0) {
		printk("Failed to get sco conn %p info\n", chan->sco);
		return;
	}

	printk("SCO air mode %u\n", info.sco.air_mode);

	err = pcm_init(info.sco.air_mode);
	if (err != 0) {
		printk("Failed to initialize PCM for air mode %u\n", info.sco.air_mode);
		return;
	}

	err = codec_init(info.sco.air_mode);
	if (err != 0) {
		printk("Failed to initialize CODEC for air mode %u\n", info.sco.air_mode);
		return;
	}

	err = pcm_rx_start(pcm_rx_cb);
	if (err != 0) {
		printk("Failed to start PCM\n");
		return;
	}

	err = codec_rx_start(codec_rx_cb);
	if (err != 0) {
		printk("Failed to start CODEC\n");
		return;
	}
}

static void sco_chan_disconnected(struct bt_sco_chan *chan, uint8_t reason)
{
	int err;

	if (active_sco_conn != chan->sco) {
		return;
	}

	bt_conn_drop(&active_sco_conn);

	err = pcm_rx_stop();
	if (err != 0) {
		printk("Failed to stop PCM\n");
	}

	err = codec_rx_stop();
	if (err != 0) {
		printk("Failed to stop CODEC\n");
	}

	printk("HF SCO disconnected\n");
}

static const struct bt_sco_chan_ops sco_chan_ops = {
	.connected = sco_chan_connected,
	.disconnected = sco_chan_disconnected,
};

static struct bt_sco_chan sco_chan = {
	.ops = &sco_chan_ops,
};

static int sco_accept(const struct bt_sco_accept_info *info, struct bt_sco_chan **chan,
		      struct bt_sco_chan_param *param)
{
	uint16_t voice_setting;
	int err;

	ARG_UNUSED(param);

	if ((hfp_hf == NULL) || (info->acl != hf_acl)) {
		return -ENOTCONN;
	}

	if (sco_chan.sco != NULL) {
		return -EBUSY;
	}

	err = bt_hfp_hf_voice_setting_get(hfp_hf, &voice_setting);
	if (err != 0) {
		return err;
	}

	sco_chan.voice_setting = voice_setting;
	*chan = &sco_chan;

	return 0;
}

static struct bt_sco_server sco_server = {
	.sec_level = BT_SECURITY_L0,
	.accept = sco_accept,
};

static bool hf_is_audio_connected(struct bt_hfp_hf *hf)
{
	return sco_chan.sco != NULL;
}

static void hf_service(struct bt_hfp_hf *hf, uint32_t value)
{
	printk("Service indicator value: %u\n", value);
}

static void hf_outgoing(struct bt_hfp_hf *hf, struct bt_hfp_hf_call *call)
{
	printk("HF call %p outgoing\n", call);
}

static void hf_remote_ringing(struct bt_hfp_hf_call *call)
{
	printk("HF remote call %p start ringing\n", call);
}

static void hf_incoming(struct bt_hfp_hf *hf, struct bt_hfp_hf_call *call)
{
	printk("HF call %p incoming\n", call);
}

static void hf_incoming_held(struct bt_hfp_hf_call *call)
{
	printk("HF call %p is held\n", call);
}

static void hf_accept(struct bt_hfp_hf_call *call)
{
	printk("HF call %p accepted\n", call);
}

static void hf_reject(struct bt_hfp_hf_call *call)
{
	printk("HF call %p rejected\n", call);
}

static void hf_terminate(struct bt_hfp_hf_call *call)
{
	printk("HF call %p terminated\n", call);
}

static void hf_signal(struct bt_hfp_hf *hf, uint32_t value)
{
	printk("Signal indicator value: %u\n", value);
}

static void hf_roam(struct bt_hfp_hf *hf, uint32_t value)
{
	printk("Roaming indicator value: %u\n", value);
}

static void hf_battery(struct bt_hfp_hf *hf, uint32_t value)
{
	printk("Battery indicator value: %u\n", value);
}

static void hf_ring_indication(struct bt_hfp_hf_call *call)
{
	printk("HF call %p ring\n", call);
}

#if defined(CONFIG_BT_HFP_HF_CODEC_NEG)
static void hf_codec_negotiate(struct bt_hfp_hf *hf, uint8_t id)
{
	int err;

	printk("HF codec negotiate 0x%02x\n", id);

	if (id == BT_HFP_HF_CODEC_CVSD) {
		printk("HF codec negotiate CVSD\n");
	} else if (IS_ENABLED(CONFIG_BT_HFP_HF_CODEC_MSBC) && id == BT_HFP_HF_CODEC_MSBC) {
		printk("HF codec negotiate mSBC\n");
	} else if (IS_ENABLED(CONFIG_BT_HFP_HF_CODEC_LC3_SWB) && id == BT_HFP_HF_CODEC_LC3_SWB) {
		printk("HF codec negotiate LC3 SWB\n");
	} else {
		printk("HF codec negotiate unknown codec\n");
		return;
	}

	err = bt_hfp_hf_select_codec(hf, id);
	if (err != 0) {
		printk("Failed to send codec id: %d\n", err);
	}
}
#endif /* defined(CONFIG_BT_HFP_HF_CODEC_NEG) */

static struct bt_hfp_hf_cb hf_cb = {
	.connected = hf_connected,
	.disconnected = hf_disconnected,
	.is_audio_connected = hf_is_audio_connected,
	.service = hf_service,
	.outgoing = hf_outgoing,
	.remote_ringing = hf_remote_ringing,
	.incoming = hf_incoming,
	.incoming_held = hf_incoming_held,
	.accept = hf_accept,
	.reject = hf_reject,
	.terminate = hf_terminate,
	.signal = hf_signal,
	.roam = hf_roam,
	.battery = hf_battery,
	.ring_indication = hf_ring_indication,
#if defined(CONFIG_BT_HFP_HF_CODEC_NEG)
	.codec_negotiate = hf_codec_negotiate,
#endif /* defined(CONFIG_BT_HFP_HF_CODEC_NEG) */
};

static void bt_ready(int err)
{
	if (err) {
		printk("Bluetooth init failed (err %d)\n", err);
		return;
	}

	if (IS_ENABLED(CONFIG_SETTINGS)) {
		settings_load();
	}

	printk("Bluetooth initialized\n");

	err = bt_br_set_connectable(true, NULL);
	if (err) {
		printk("BR/EDR set/rest connectable failed (err %d)\n", err);
		return;
	}
	err = bt_br_set_discoverable(true, false);
	if (err) {
		printk("BR/EDR set discoverable failed (err %d)\n", err);
		return;
	}

	printk("BR/EDR set connectable and discoverable done\n");
}

static void handsfree_enable(void)
{
	int err;

	err = bt_hfp_hf_register(&hf_cb);
	if (err < 0) {
		printk("HFP HF Registration failed (err %d)\n", err);
		return;
	}

	err = bt_sco_server_register(&sco_server);
	if (err < 0) {
		printk("SCO server registration failed (err %d)\n", err);
	}
}

int main(void)
{
	int err;

	handsfree_enable();

	err = bt_enable(bt_ready);
	if (err) {
		printk("Bluetooth init failed (err %d)\n", err);
	}
	return 0;
}
