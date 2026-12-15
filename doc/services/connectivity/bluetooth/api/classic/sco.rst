.. _bt_sco:

Synchronous Connection-Oriented (SCO) links
###########################################

SCO and eSCO links carry voice between two BR/EDR devices on top of an ACL connection.

An application registers one :c:struct:`bt_sco_server` with :c:func:`bt_sco_server_register` to
accept incoming links. Its ``accept`` callback selects the channel by the ACL connection in
:c:struct:`bt_sco_accept_info`, sets :c:member:`bt_sco_chan.voice_setting` and returns the channel.
It may also change the :c:struct:`bt_sco_chan_param` that the request is accepted with. Without a
server, or when ``accept`` fails, returns no channel or a channel that has a link, the request is
rejected.

:c:func:`bt_sco_chan_connect` sets up an outgoing link on an ACL connection with the voice setting
of the channel. Passing ``NULL`` as :c:struct:`bt_sco_chan_param` uses the stack defaults for the
packet types, bandwidth, latency and retransmission effort. :c:func:`bt_sco_chan_disconnect`
disconnects the link. The channel operations report when the link is up and when it is down.
The channel is still valid during the ``disconnected`` callback; after it returns, the stack clears
:c:member:`bt_sco_chan.sco` and calls the optional ``released`` callback, from which the
application may free or reuse the channel.

The host does not carry SCO data; the voice path is set up between the controller and the audio
interface of the platform.

API Reference
*************

.. doxygengroup:: bt_sco
