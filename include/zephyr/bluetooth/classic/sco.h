/** @file
 *  @brief Bluetooth BR/EDR SCO header.
 */
/*
 * Copyright The Zephyr Project Contributors
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef ZEPHYR_INCLUDE_BLUETOOTH_CLASSIC_SCO_H_
#define ZEPHYR_INCLUDE_BLUETOOTH_CLASSIC_SCO_H_

/**
 * @brief Bluetooth SCO
 * @defgroup bt_sco Bluetooth SCO
 * @since 4.6
 * @version 0.1.0
 * @ingroup bluetooth
 * @{
 *
 * Synchronous Connection-Oriented (SCO and eSCO) links on BR/EDR ACL connections. The
 * application owns the SCO server and the channels: it accepts incoming links with a
 * @ref bt_sco_server and sets up outgoing links with bt_sco_chan_connect().
 */

#include <stdint.h>

#include <zephyr/bluetooth/conn.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Life-span states of an SCO channel. */
enum bt_sco_state {
	/** Channel disconnected */
	BT_SCO_STATE_DISCONNECTED,
	/** Channel is pending ACL encryption before connecting */
	BT_SCO_STATE_ENCRYPT_PENDING,
	/** Channel in connecting state */
	BT_SCO_STATE_CONNECTING,
	/** Channel ready for upper layer traffic on it */
	BT_SCO_STATE_CONNECTED,
	/** Channel in disconnecting state */
	BT_SCO_STATE_DISCONNECTING,
};

struct bt_sco_chan;

/** @brief SCO channel operations structure. */
struct bt_sco_chan_ops {
	/** @brief Channel connected callback
	 *
	 *  If this callback is provided it will be called whenever the
	 *  connection completes.
	 *
	 *  @param chan The channel that has been connected
	 */
	void (*connected)(struct bt_sco_chan *chan);

	/** @brief Channel disconnected callback
	 *
	 *  If this callback is provided it will be called whenever the
	 *  channel is disconnected, including when a connection gets
	 *  rejected or when setting security fails.
	 *
	 *  The channel is still valid during this callback and shall not be
	 *  freed or reused. After this callback returns, the stack clears
	 *  @ref bt_sco_chan.sco and calls the released callback.
	 *
	 *  @param chan   The channel that has been Disconnected
	 *  @param reason BT_HCI_ERR_* reason for the disconnection.
	 */
	void (*disconnected)(struct bt_sco_chan *chan, uint8_t reason);

	/** @brief Channel released callback
	 *
	 *  If this callback is provided it will be called after the stack has
	 *  released all references to the channel and cleared
	 *  @ref bt_sco_chan.sco. This is the last callback of the channel: the
	 *  application may free or reuse it from this callback. The stack does
	 *  not access the channel after this callback returns.
	 *
	 *  @param chan The channel that has been released
	 */
	void (*released)(struct bt_sco_chan *chan);
};

/** @brief SCO channel structure. */
struct bt_sco_chan {
	/** SCO connection object linked to the channel, valid during the connected
	 *  and disconnected callbacks; NULL once cleared by the stack and in the
	 *  released callback.
	 */
	struct bt_conn *sco;
	/** Channel operations reference */
	const struct bt_sco_chan_ops *ops;
	/** HCI Voice_Setting of the link (Core Vol 4, Part E, 6.12) */
	uint16_t voice_setting;
	/** @internal Channel state, managed by the stack */
	enum bt_sco_state state;
};

/** @brief SCO link parameters.
 *
 *  Parameters of the HCI Setup_Synchronous_Connection and
 *  Accept_Synchronous_Connection_Request commands (Core Vol 4, Part E, 7.1.26 and 7.1.27).
 */
struct bt_sco_chan_param {
	/** Packet types, a mask of HCI_PKT_TYPE_SCO_* and HCI_PKT_TYPE_ESCO_* bits. The EDR bits
	 *  HCI_PKT_TYPE_ESCO_2EV3 to HCI_PKT_TYPE_ESCO_3EV5 are set for the packet types that
	 *  shall not be used (Core Vol 4, Part E, 7.1.26).
	 */
	uint16_t pkt_type;
	/** Transmit bandwidth in octets per second */
	uint32_t tx_bandwidth;
	/** Receive bandwidth in octets per second */
	uint32_t rx_bandwidth;
	/** Maximum latency in milliseconds */
	uint16_t max_latency;
	/** Retransmission effort */
	uint8_t retrans_effort;
};

/** @brief SCO Accept Info Structure */
struct bt_sco_accept_info {
	/** The ACL connection that is requesting authorization */
	struct bt_conn *acl;
	/** class code of peer device */
	uint8_t dev_class[3];
	/** link type */
	uint8_t link_type;
};

/** @brief SCO Server structure. */
struct bt_sco_server {
	/** Required minimum security level of the ACL connection, not checked with
	 *  @kconfig{CONFIG_BT_CONN_DISABLE_SECURITY}.
	 */
	bt_security_t sec_level;

	/** @brief Server accept callback
	 *
	 *  This callback is called whenever a new incoming connection requires
	 *  authorization. On success it must set @p chan to a channel without a link,
	 *  with @ref bt_sco_chan.ops set and @ref bt_sco_chan.voice_setting filled in;
	 *  otherwise the request is rejected. @p param holds the stack defaults for
	 *  accepting the request, which the callback may change.
	 *
	 *  @param info The SCO accept information structure
	 *  @param chan Pointer to receive the allocated channel
	 *  @param param Link parameters to accept the request with
	 *
	 *  @return 0 in case of success or negative value in case of error.
	 */
	int (*accept)(const struct bt_sco_accept_info *info, struct bt_sco_chan **chan,
		      struct bt_sco_chan_param *param);
};

/** @brief Register SCO server.
 *
 *  Register SCO server, each new connection is authorized using the accept()
 *  callback which in case of success shall allocate the channel structure
 *  to be used by the new connection. Only one server can be registered.
 *  Without a server, incoming SCO connection requests are rejected.
 *
 *  @param server Server structure.
 *
 *  @retval 0 Success.
 *  @retval -EINVAL @p server is NULL, has no accept callback or an invalid security level.
 *  @retval -EADDRINUSE A server is already registered.
 */
int bt_sco_server_register(struct bt_sco_server *server);

/** @brief Unregister SCO server.
 *
 *  Unregister previously registered SCO server.
 *
 *  @param server Server structure.
 *
 *  @retval 0 Success.
 *  @retval -EINVAL @p server is NULL or is not the registered server.
 */
int bt_sco_server_unregister(struct bt_sco_server *server);

/** @brief Set up an SCO link on an ACL connection.
 *
 *  Sends HCI Setup_Synchronous_Connection for the peer of @p acl using
 *  @ref bt_sco_chan.voice_setting of @p chan. After a return value of 0, the
 *  result is reported once, through the connected or the disconnected callback
 *  of @p chan. After the disconnected callback returns, the stack clears
 *  @ref bt_sco_chan.sco and calls the released callback of @p chan. After a
 *  negative return value, no callback is called.
 *
 *  @param acl BR/EDR ACL connection to the peer.
 *  @param chan Channel for the link, with @ref bt_sco_chan.ops set. The caller
 *              owns the channel and shall not free or reuse it before the
 *              released callback is called.
 *  @param param Link parameters, or NULL for the stack defaults.
 *
 *  @retval 0 Success, the link is being set up.
 *  @retval -EINVAL @p acl, @p chan or its ops is NULL, or @p acl is not a BR/EDR connection.
 *  @retval -ENOTCONN @p acl is not connected, or went down before the HCI command was sent.
 *  @retval -EALREADY @p chan already has a link.
 *  @retval -EBUSY An SCO link to the peer exists or is being set up.
 *  @retval -ENOMEM No SCO connection object is available.
 *  @retval -ENOBUFS No HCI command buffer is available.
 *  @return Other negative error code if sending the HCI command failed.
 */
int bt_sco_chan_connect(struct bt_conn *acl, struct bt_sco_chan *chan,
			const struct bt_sco_chan_param *param);

/** @brief Disconnect the SCO link of a channel.
 *
 *  The disconnected callback of @p chan is called when the link is down,
 *  followed by its released callback. A link that is being set up is
 *  disconnected once it is set up, without a call of the connected callback.
 *
 *  @param chan Channel of the link.
 *
 *  @retval 0 Success, the link is being disconnected or is disconnected once set up.
 *  @retval -EINVAL @p chan is NULL.
 *  @retval -ENOTCONN @p chan has no link.
 *  @return Other negative error code from bt_conn_disconnect().
 */
int bt_sco_chan_disconnect(struct bt_sco_chan *chan);

#ifdef __cplusplus
}
#endif

/**
 * @}
 */

#endif /* ZEPHYR_INCLUDE_BLUETOOTH_CLASSIC_SCO_H_ */
