/*
 * SPDX-FileCopyrightText: Copyright 2026 NXP
 * SPDX-License-Identifier: Apache-2.0
 */

#include <errno.h>
#include <string.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/buf.h>
#include <zephyr/bluetooth/classic/sco.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/ztest.h>

#include "common/hci_common_internal.h"
#include "host/conn_internal.h"
#include "host/classic/sco_internal.h"

BUILD_ASSERT(BT_BUF_CMD_TX_COUNT == 1, "The test requires exactly one command buffer");

static const bt_addr_t peer = {{1, 2, 3, 4, 5, 6}};
static struct bt_conn acl;
static struct bt_conn sco;
static struct bt_sco_chan chan;
static const struct bt_sco_chan_param *setup_param;
static uint16_t expected_opcode;
static uint8_t expected_params[sizeof(struct bt_hci_cp_accept_sync_conn_req)];
static size_t expected_len;
static unsigned int hook_count;
static unsigned int send_count;
static unsigned int cleanup_count;
static int send_result;
/* The sco_chan suite: SCO state changes notify the SCO layer as bt_conn_set_state() does. */
static bool notify_state;
static bool acl_down_in_hook;
static unsigned int connected_count;
static unsigned int disconnected_count;
static unsigned int released_count;
static unsigned int disconnect_count;
static uint8_t disconnect_reason;
static struct bt_conn *existing_sco;

struct bt_conn *__wrap_bt_conn_add_sco(const bt_addr_t *addr, int link_type)
{
	zassert_mem_equal(addr, &peer, sizeof(peer));
	/* As bt_conn_add_sco(), with a reference of the ACL connection */
	if (sco.sco.acl == NULL) {
		sco.sco.acl = bt_conn_ref(&acl);
	}
	return &sco;
}

struct bt_conn *__wrap_bt_conn_lookup_addr_br(const bt_addr_t *addr)
{
	zassert_mem_equal(addr, &peer, sizeof(peer));
	return bt_conn_ref(&acl);
}

struct bt_conn *__wrap_bt_conn_lookup_addr_sco(const bt_addr_t *addr)
{
	zassert_mem_equal(addr, &peer, sizeof(peer));
	return existing_sco;
}

void __wrap_bt_conn_set_state(struct bt_conn *conn, bt_conn_state_t state)
{
	zassert_equal_ptr(conn, &sco);
	conn->state = state;
	if (notify_state && (state == BT_CONN_DISCONNECTED)) {
		bt_sco_disconnected(conn);
	}
}

int __wrap_bt_conn_disconnect(struct bt_conn *conn, uint8_t reason)
{
	zassert_equal_ptr(conn, &sco);
	disconnect_count++;
	disconnect_reason = reason;
	return 0;
}

void __wrap_bt_conn_unref(struct bt_conn *conn)
{
	zassert_equal_ptr(conn, &sco);
}

void __wrap_bt_sco_cleanup(struct bt_conn *conn)
{
	zassert_equal_ptr(conn, &sco);
	cleanup_count++;
}

int __wrap_bt_hci_cmd_send_sync(uint16_t opcode, struct net_buf *buf, struct net_buf **rsp)
{
	zassert_equal(opcode, expected_opcode);
	zassert_equal(hook_count, 2);
	zassert_equal(buf->len, expected_len);
	zassert_mem_equal(buf->data, expected_params, expected_len);
	zassert_is_null(rsp);
	send_count++;
	net_buf_unref(buf);
	return send_result;
}

static void check_command_buffer_available(void)
{
	struct net_buf *buf;

	/* Fail immediately rather than blocking if the caller holds the only buffer. */
	buf = bt_hci_cmd_alloc(K_NO_WAIT);
	zassert_not_null(buf, "SCO hook must not run while its caller holds a command buffer");
	net_buf_unref(buf);
	hook_count++;
}

static void setup_hook(struct bt_conn *conn, struct bt_hci_cp_setup_sync_conn *cp)
{
	struct bt_hci_cp_setup_sync_conn expected = {
		.handle = sys_cpu_to_le16(acl.handle),
		.tx_bandwidth = sys_cpu_to_le32(0x00001f40),
		.rx_bandwidth = sys_cpu_to_le32(0x00001f40),
		.max_latency = sys_cpu_to_le16(BT_HCI_SCO_MAX_LATENCY_DEFAULT),
		.content_format = sys_cpu_to_le16(chan.voice_setting),
		.retrans_effort = BT_HCI_SCO_RETRANS_EFFORT_DEFAULT,
		.pkt_type = sys_cpu_to_le16(sco.sco.pkt_type),
	};

	if (setup_param != NULL) {
		expected.tx_bandwidth = sys_cpu_to_le32(setup_param->tx_bandwidth);
		expected.rx_bandwidth = sys_cpu_to_le32(setup_param->rx_bandwidth);
		expected.max_latency = sys_cpu_to_le16(setup_param->max_latency);
		expected.retrans_effort = setup_param->retrans_effort;
		expected.pkt_type = sys_cpu_to_le16(setup_param->pkt_type);
	}

	zassert_equal_ptr(conn, &acl);
	zassert_equal(hook_count, 0);
	zassert_mem_equal(cp, &expected, sizeof(expected));
	check_command_buffer_available();
	cp->max_latency = sys_cpu_to_le16(0x1234);
}

static void accept_hook(struct bt_hci_cp_accept_sync_conn_req *cp)
{
	/* With the parameters that server_accept() sets */
	struct bt_hci_cp_accept_sync_conn_req expected = {
		.bdaddr = peer,
		.tx_bandwidth = sys_cpu_to_le32(0x00001f40),
		.rx_bandwidth = sys_cpu_to_le32(0x00001f40),
		.max_latency = sys_cpu_to_le16(0x000d),
		.content_format = sys_cpu_to_le16(chan.voice_setting),
		.retrans_effort = 0x02,
		.pkt_type = sys_cpu_to_le16(sco.sco.pkt_type),
	};

	zassert_equal(hook_count, 0);
	zassert_mem_equal(cp, &expected, sizeof(expected));
	check_command_buffer_available();
	cp->max_latency = sys_cpu_to_le16(0x1234);
}

static void static_setup_hook(struct bt_conn *conn, struct bt_hci_cp_setup_sync_conn *cp)
{
	zassert_equal_ptr(conn, &acl);
	zassert_equal(hook_count, 1);
	zassert_equal(sys_le16_to_cpu(cp->max_latency), 0x1234);
	check_command_buffer_available();
	cp->pkt_type = sys_cpu_to_le16(0x0020);
	expected_len = sizeof(*cp);
	memcpy(expected_params, cp, expected_len);
}

static void static_accept_hook(struct bt_hci_cp_accept_sync_conn_req *cp)
{
	zassert_equal(hook_count, 1);
	zassert_equal(sys_le16_to_cpu(cp->max_latency), 0x1234);
	check_command_buffer_available();
	cp->pkt_type = sys_cpu_to_le16(0x0020);
	expected_len = sizeof(*cp);
	memcpy(expected_params, cp, expected_len);
}

BT_SCO_HCI_CB_DEFINE(sco_hooks) = {
	.setup = static_setup_hook,
	.accept = static_accept_hook,
};

static struct bt_sco_hci_cb hooks = {
	.setup = setup_hook,
	.accept = accept_hook,
};

static int server_accept(const struct bt_sco_accept_info *info, struct bt_sco_chan **channel,
			 struct bt_sco_chan_param *param)
{
	zassert_equal_ptr(info->acl, &acl);
	/* The stack defaults */
	zassert_equal(param->pkt_type, sco.sco.pkt_type);
	zassert_equal(param->tx_bandwidth, 0x00001f40);
	zassert_equal(param->rx_bandwidth, 0x00001f40);
	zassert_equal(param->max_latency, BT_HCI_SCO_MAX_LATENCY_DEFAULT);
	zassert_equal(param->retrans_effort, BT_HCI_SCO_RETRANS_EFFORT_DEFAULT);
	param->max_latency = 0x000d;
	param->retrans_effort = 0x02;
	*channel = &chan;
	return 0;
}

static struct bt_sco_server server = {
	.sec_level = BT_SECURITY_L1,
	.accept = server_accept,
};

static void reset(const struct bt_sco_chan_ops *ops)
{
	memset(&acl, 0, sizeof(acl));
	memset(&sco, 0, sizeof(sco));
	memset(&chan, 0, sizeof(chan));
	/* The reference of the ACL connection while it is up */
	(void)atomic_set(&acl.ref, 1);
	acl.type = BT_CONN_TYPE_BR;
	acl.state = BT_CONN_CONNECTED;
	bt_addr_copy(&acl.br.dst, &peer);
	acl.handle = 0x0123;
	acl.sec_level = BT_SECURITY_L1;
	sco.type = BT_CONN_TYPE_SCO;
	sco.sco.pkt_type = 0x003f;
	chan.ops = ops;
	chan.voice_setting = BT_HCI_VOICE_SETTINGS(
		BT_HCI_VOICE_SETTING_AIR_CODING_FMT_CVSD,
		BT_HCI_VOICE_SETTING_PCM_BIT_POS_DEFAULT,
		BT_HCI_VOICE_SETTING_SAMPLE_SIZE_16_BITS,
		BT_HCI_VOICE_SETTING_DATA_FMT_2_COMPLEMENT,
		BT_HCI_VOICE_SETTING_CODING_FMT_LINEAR);
	hook_count = 0;
	send_count = 0;
	cleanup_count = 0;
	send_result = 0;
	expected_len = 0;
	setup_param = NULL;
	notify_state = false;
	acl_down_in_hook = false;
	connected_count = 0;
	disconnected_count = 0;
	released_count = 0;
	disconnect_count = 0;
	disconnect_reason = BT_HCI_ERR_SUCCESS;
	existing_sco = NULL;
}

static void before(void *fixture)
{
	static const struct bt_sco_chan_ops ops;

	reset(&ops);
	sco.sco.acl = &acl;
	zassert_ok(bt_sco_hci_cb_register(&hooks));
	zassert_ok(bt_sco_server_register(&server));
}

static void after(void *fixture)
{
	zassert_ok(bt_sco_hci_cb_unregister(&hooks));
	zassert_ok(bt_sco_server_unregister(&server));
	zassert_equal(send_count, 1);
	zassert_equal(hook_count, 2);
	zassert_equal(atomic_get(&acl.ref), 1, "ACL connection reference not released");
	check_command_buffer_available();
}

static uint8_t accept_connection(void)
{
	struct bt_hci_evt_conn_request evt = {
		.bdaddr = peer,
		.link_type = BT_HCI_ESCO,
	};

	expected_opcode = BT_HCI_OP_ACCEPT_SYNC_CONN_REQ;
	return bt_esco_conn_req(&evt);
}

ZTEST(sco_hooks, test_setup)
{
	expected_opcode = BT_HCI_OP_SETUP_SYNC_CONN;
	zassert_ok(bt_sco_chan_connect(&acl, &chan, NULL));
	zassert_equal_ptr(chan.sco, &sco);
	zassert_equal(chan.state, BT_SCO_STATE_CONNECTING);
	zassert_equal(cleanup_count, 0);
}

ZTEST(sco_hooks, test_setup_param)
{
	static const struct bt_sco_chan_param param = {
		.pkt_type = 0x0380,
		.tx_bandwidth = 0x00002000,
		.rx_bandwidth = 0x00002000,
		.max_latency = 0x000d,
		.retrans_effort = 0x02,
	};

	expected_opcode = BT_HCI_OP_SETUP_SYNC_CONN;
	setup_param = &param;
	zassert_ok(bt_sco_chan_connect(&acl, &chan, &param));
	zassert_equal_ptr(chan.sco, &sco);
	zassert_equal(chan.state, BT_SCO_STATE_CONNECTING);
	zassert_equal(cleanup_count, 0);
}

ZTEST(sco_hooks, test_accept)
{
	zassert_equal(accept_connection(), BT_HCI_ERR_SUCCESS);
	zassert_equal(chan.state, BT_SCO_STATE_CONNECTING);
	zassert_equal(cleanup_count, 0);
}

ZTEST(sco_hooks, test_setup_send_error)
{
	expected_opcode = BT_HCI_OP_SETUP_SYNC_CONN;
	send_result = -EIO;
	zassert_equal(bt_sco_chan_connect(&acl, &chan, NULL), -EIO);
	zassert_is_null(chan.sco);
	zassert_is_null(sco.sco.chan);
	zassert_equal(chan.state, BT_SCO_STATE_DISCONNECTED);
	zassert_equal(cleanup_count, 1);
}

ZTEST(sco_hooks, test_accept_send_error)
{
	send_result = -EIO;
	zassert_equal(accept_connection(), BT_HCI_ERR_UNSPECIFIED);
	zassert_equal(chan.state, BT_SCO_STATE_DISCONNECTED);
	zassert_is_null(chan.sco);
	zassert_equal(cleanup_count, 1);
}

static void accept_chan_released(struct bt_sco_chan *channel)
{
	zassert_equal_ptr(channel, &chan);
	released_count++;
}

ZTEST(sco_hooks, test_accept_send_error_released)
{
	static const struct bt_sco_chan_ops ops = {
		.released = accept_chan_released,
	};

	chan.ops = &ops;
	send_result = -EIO;
	zassert_equal(accept_connection(), BT_HCI_ERR_UNSPECIFIED);
	zassert_equal(chan.state, BT_SCO_STATE_DISCONNECTED);
	zassert_is_null(chan.sco);
	zassert_is_null(sco.sco.chan);
	zassert_equal(released_count, 1);
	zassert_equal(cleanup_count, 1);
}

ZTEST_SUITE(sco_hooks, NULL, NULL, before, after, NULL);

static void chan_connected(struct bt_sco_chan *channel)
{
	zassert_equal_ptr(channel, &chan);
	connected_count++;
}

static void chan_disconnected(struct bt_sco_chan *channel, uint8_t reason)
{
	zassert_equal_ptr(channel, &chan);
	zassert_not_null(channel->sco);
	disconnected_count++;
}

static void chan_released(struct bt_sco_chan *channel)
{
	zassert_equal_ptr(channel, &chan);
	zassert_is_null(channel->sco);
	released_count++;
}

static void chan_setup_hook(struct bt_conn *conn, struct bt_hci_cp_setup_sync_conn *cp)
{
	zassert_equal_ptr(conn, &acl);
	check_command_buffer_available();
	/* What static_setup_hook() checks for */
	cp->max_latency = sys_cpu_to_le16(0x1234);

	if (acl_down_in_hook) {
		/* As the ACL connection teardown in conn.c */
		bt_sco_chan_set_state(sco.sco.chan, BT_SCO_STATE_DISCONNECTING);
		bt_sco_cleanup_acl(&sco);
		sco.err = BT_HCI_ERR_REMOTE_USER_TERM_CONN;
		bt_conn_set_state(&sco, BT_CONN_DISCONNECTED);
	}
}

static struct bt_sco_hci_cb chan_hooks = {
	.setup = chan_setup_hook,
};

static void chan_before(void *fixture)
{
	static const struct bt_sco_chan_ops ops = {
		.connected = chan_connected,
		.disconnected = chan_disconnected,
		.released = chan_released,
	};

	reset(&ops);
	notify_state = true;
	expected_opcode = BT_HCI_OP_SETUP_SYNC_CONN;
	zassert_ok(bt_sco_hci_cb_register(&chan_hooks));
}

static void chan_after(void *fixture)
{
	zassert_ok(bt_sco_hci_cb_unregister(&chan_hooks));
	/* The reference of a link that is still up */
	bt_conn_drop(&sco.sco.acl);
	zassert_equal(atomic_get(&acl.ref), 1, "ACL connection reference not released");
	check_command_buffer_available();
	notify_state = false;
}

ZTEST(sco_chan, test_connect_send_error_no_callback)
{
	send_result = -EIO;
	zassert_equal(bt_sco_chan_connect(&acl, &chan, NULL), -EIO);
	zassert_equal(send_count, 1);
	zassert_equal(disconnected_count, 0);
	zassert_equal(released_count, 0);
	zassert_equal(connected_count, 0);
	zassert_is_null(chan.sco);
	zassert_equal(chan.state, BT_SCO_STATE_DISCONNECTED);
	zassert_equal(cleanup_count, 1);
}

ZTEST(sco_chan, test_connect_acl_down_during_setup)
{
	acl_down_in_hook = true;
	zassert_ok(bt_sco_chan_connect(&acl, &chan, NULL));
	zassert_equal(send_count, 0);
	zassert_equal(disconnected_count, 1);
	zassert_equal(released_count, 1);
	zassert_equal(connected_count, 0);
	zassert_is_null(chan.sco);
	zassert_equal(chan.state, BT_SCO_STATE_DISCONNECTED);
	zassert_equal(cleanup_count, 1);
}

ZTEST(sco_chan, test_connect_null_acl)
{
	zassert_equal(bt_sco_chan_connect(NULL, &chan, NULL), -EINVAL);
}

ZTEST(sco_chan, test_connect_null_chan)
{
	zassert_equal(bt_sco_chan_connect(&acl, NULL, NULL), -EINVAL);
}

ZTEST(sco_chan, test_connect_null_ops)
{
	chan.ops = NULL;
	zassert_equal(bt_sco_chan_connect(&acl, &chan, NULL), -EINVAL);
}

ZTEST(sco_chan, test_connect_not_br)
{
	acl.type = BT_CONN_TYPE_LE;
	zassert_equal(bt_sco_chan_connect(&acl, &chan, NULL), -EINVAL);
}

ZTEST(sco_chan, test_connect_acl_not_connected)
{
	acl.state = BT_CONN_DISCONNECTED;
	zassert_equal(bt_sco_chan_connect(&acl, &chan, NULL), -ENOTCONN);
}

ZTEST(sco_chan, test_connect_chan_busy)
{
	/* Any connection object stands for the link of the channel */
	chan.sco = &acl;
	zassert_equal(bt_sco_chan_connect(&acl, &chan, NULL), -EALREADY);
	zassert_equal_ptr(chan.sco, &acl);
}

ZTEST(sco_chan, test_connect_peer_busy)
{
	existing_sco = &sco;
	zassert_equal(bt_sco_chan_connect(&acl, &chan, NULL), -EBUSY);
	zassert_is_null(chan.sco);
	zassert_is_null(sco.sco.chan);
}

ZTEST(sco_chan, test_disconnect_while_connecting)
{
	zassert_ok(bt_sco_chan_connect(&acl, &chan, NULL));
	zassert_ok(bt_sco_chan_disconnect(&chan));
	zassert_equal(disconnect_count, 0);

	/* The link is set up */
	sco.state = BT_CONN_CONNECTED;
	bt_sco_connected(&sco);
	zassert_equal(disconnect_count, 1);
	zassert_equal(disconnect_reason, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
	zassert_equal(connected_count, 0);
	zassert_equal(chan.state, BT_SCO_STATE_DISCONNECTING);
}

ZTEST(sco_chan, test_disconnect_connected)
{
	zassert_ok(bt_sco_chan_connect(&acl, &chan, NULL));
	sco.state = BT_CONN_CONNECTED;
	bt_sco_connected(&sco);
	zassert_equal(connected_count, 1);
	zassert_equal(chan.state, BT_SCO_STATE_CONNECTED);

	zassert_ok(bt_sco_chan_disconnect(&chan));
	zassert_equal(disconnect_count, 1);
	zassert_equal(disconnect_reason, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
}

ZTEST(sco_chan, test_disconnect_no_link)
{
	zassert_equal(bt_sco_chan_disconnect(&chan), -ENOTCONN);
	zassert_equal(disconnect_count, 0);
}

ZTEST(sco_chan, test_disconnect_null)
{
	zassert_equal(bt_sco_chan_disconnect(NULL), -EINVAL);
	zassert_equal(disconnect_count, 0);
}

ZTEST_SUITE(sco_chan, NULL, NULL, chan_before, chan_after, NULL);
