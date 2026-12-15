.. _bt_hfp:

Hands Free Profile (HFP)
########################

Audio connection
****************

HFP does not register an SCO server and does not set up or disconnect SCO links; the application
owns them through the :ref:`bt_sco` API.

The AG calls the ``sco_request`` callback of :c:struct:`bt_hfp_ag_cb` when it needs an audio
connection. The HF calls the ``sco_request`` callback of :c:struct:`bt_hfp_hf_cb` when it sets up
the audio connection itself, that is when codec negotiation is not supported by both sides. The
application gets the voice setting with :c:func:`bt_hfp_ag_voice_setting_get` or
:c:func:`bt_hfp_hf_voice_setting_get`, the ACL connection with :c:func:`bt_hfp_ag_get_conn` or
:c:func:`bt_hfp_hf_get_conn`, and sets up the link with :c:func:`bt_sco_chan_connect`. An error
returned from ``sco_request`` fails the audio connection. For an incoming link, the ``accept``
callback of the application's SCO server gets the voice setting from the HFP instance on the same
ACL connection.

Neither the AG nor the HF tracks the audio connection. The application gets the link state from
the operations of its :c:struct:`bt_sco_chan`. Both roles ask the application through the
synchronous ``is_audio_connected`` callback whether a link exists, connecting or connected.

The AG calls ``sco_request`` whenever its call state needs audio, also when a link already
exists, for example for the in-band ring tone of an incoming call; the application returns 0 and
keeps the link if it already has one, whatever the codec. The AG reports the in-band ring tone
right after ``sco_request`` returns 0, so the application starts the link setup before it
returns. The AG calls ``sco_release`` when all calls end without an audio
connection requested with :c:func:`bt_hfp_ag_audio_connect` or by the HF, and when the SLC is
disconnected, before the ``disconnected`` callback. The application then disconnects its link with
:c:func:`bt_sco_chan_disconnect`, or ignores the call if it has no link. If ``is_audio_connected``
reports a link, the AG replies ERROR to AT+BCC from the HF, :c:func:`bt_hfp_ag_audio_connect`
returns ``-ECONNREFUSED``, and the link keeps its role when a call starts, so a link set up
without a call is not released when the call ends. Without the callback the AG behaves as if no
link exists.

If ``is_audio_connected`` of the HF reports a link, :c:func:`bt_hfp_hf_audio_connect` returns
``-ECONNREFUSED`` and :c:func:`bt_hfp_hf_turn_off_ecnr` (AT+NREC=0) returns ``-EBUSY``. If it
reports no link, :c:func:`bt_hfp_hf_ready_to_accept_audio` (AT+BVRA=2) returns ``-ENOTCONN``.
The callback also reports a link that is being set up, so the application calls
:c:func:`bt_hfp_hf_ready_to_accept_audio` only after the link is connected. Without the callback
the HF sends these commands without checking the link: the application calls
:c:func:`bt_hfp_hf_audio_connect` only without a link and :c:func:`bt_hfp_hf_turn_off_ecnr` only
before the link is set up.

When the device runs the AG and the HF role, including on the same ACL connection, the
application decides which role gets an incoming link.

API Reference
*************

Hands Free Profile (HFP) Unit
=============================

.. doxygengroup:: bt_hfp


Hands Free Profile - Audio Gateway (HFP-AG)
===========================================

.. doxygengroup:: bt_hfp_ag
