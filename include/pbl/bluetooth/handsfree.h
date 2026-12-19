/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/bluetooth/link.h>
#include <pbl/drivers/audio.h>

/**
 * @defgroup bluetooth_handsfree Hands-free
 * @ingroup bluetooth
 * @brief The calls of a peer, taken with a microphone and a speaker.
 *
 * The device is the hands-free side of the Hands-Free Profile over Bluetooth Classic. The
 * subsystem is a client of the Classic link (@ref bluetooth_link). It connects the hands-free
 * service of the peer over the links the device asks for, follows the calls of the peer, and
 * carries their audio between the peer and the audio streams of a microphone and a speaker.
 *
 * It serves as many peers at a time as the host has hands-free services
 * (@c CONFIG_NIMBLE_BLE_BREDR_HFP_HF_MAX_CONNECTIONS), each event with the address of the peer
 * it is about. A command, as the status, is for the peer whose address it is given, or without
 * one for the peer the commands go to: the one whose call has its audio here, else the one they
 * went to before while it has a call, else the first that has a call, else one whose service
 * is connected. Answering without an address goes to a peer whose call rings first. The audio
 * of one call is here at a time.
 * With @c CONFIG_BT_HANDSFREE_AEC the echo of the speaker is taken out of the microphone, and
 * with @c CONFIG_BT_HANDSFREE_PLC the audio lost on the way is made up; it is silence otherwise.
 *
 * With the phone book (@ref bluetooth_phonebook) built in, the subsystem also holds its syncs
 * back during the audio of a call, and gives the name of who calls.
 *
 * The speaker and the microphone each have a gain of the profile, 0 to
 * @ref PBL_BT_HANDSFREE_VOLUME_MAX, which the device and the peer tell each other. At the highest
 * the speaker is @c speaker_headroom_mdb under its highest gain and the microphone at
 * @c mic_gain_mdb; each step under it takes @c volume_step_mdb off. Both start at the highest.
 * The two devices are set to their gains each time the audio of a call starts, and while it is
 * here: between calls they may serve others, at other gains.
 *
 * The events are given on the thread of the Bluetooth host. The functions may be called from
 * any thread, also from an event: they run on that thread and wait for it.
 *
 * The functions return 0 or a negative errno. A status in an event is 0, a code of the
 * Bluetooth host if the host or the peer failed, a positive @c BLE_HS_* of host/ble_hs.h, or a
 * negative errno if the device did, as when the microphone or the speaker could not start.
 * @{
 */

/** @brief Longest number, without its terminator. */
#define PBL_BT_HANDSFREE_NUMBER_MAX 32U
/** @brief Highest volume, and highest microphone gain. */
#define PBL_BT_HANDSFREE_VOLUME_MAX 15U

/** @brief What happened. */
enum pbl_bt_handsfree_event_type {
  /** The hands-free service of the peer connected. */
  PBL_BT_HANDSFREE_EVENT_SERVICE_CONNECTED,
  /** Connecting to the hands-free service failed: @c status. */
  PBL_BT_HANDSFREE_EVENT_SERVICE_FAILED,
  /** The hands-free service disconnected. */
  PBL_BT_HANDSFREE_EVENT_SERVICE_DISCONNECTED,
  /** The peer told one of its indicators: @c indicator. */
  PBL_BT_HANDSFREE_EVENT_INDICATOR,
  /** The state of the call changed: @c call. */
  PBL_BT_HANDSFREE_EVENT_CALL,
  /** The incoming call rings. Told every few seconds. */
  PBL_BT_HANDSFREE_EVENT_RING,
  /** Who calls, told with every ring by peers that know: @c caller. */
  PBL_BT_HANDSFREE_EVENT_CALLER,
  /** The peer, asked, gave the name of who calls: @c caller. */
  PBL_BT_HANDSFREE_EVENT_CALLER_NAME,
  /**
   * The audio of the call is here: @c audio. The streams start once the function returns, which
   * is the time to give the speaker the power it needs. If the audio is given back from the
   * event, with @ref pbl_bt_handsfree_set_audio, they do not start, and
   * @ref PBL_BT_HANDSFREE_EVENT_AUDIO_DISCONNECTED follows.
   */
  PBL_BT_HANDSFREE_EVENT_AUDIO_CONNECTED,
  /**
   * The audio could not be had: @c audio_failed. If it is the microphone and the speaker that
   * failed to start, the audio is given back to the peer, and
   * @ref PBL_BT_HANDSFREE_EVENT_AUDIO_DISCONNECTED follows.
   */
  PBL_BT_HANDSFREE_EVENT_AUDIO_FAILED,
  /** The audio of the call is gone, and the streams stopped. */
  PBL_BT_HANDSFREE_EVENT_AUDIO_DISCONNECTED,
  /** The peer set the volume, which the speaker follows: @c volume. */
  PBL_BT_HANDSFREE_EVENT_VOLUME,
  /** The peer set the microphone gain, which the microphone follows: @c mic_gain. */
  PBL_BT_HANDSFREE_EVENT_MIC_GAIN,
  /**
   * Whether the peer plays its ring tone over the audio of the call: @c inband_ring. Told when
   * the service of a peer that does connects, and when the peer changes it.
   */
  PBL_BT_HANDSFREE_EVENT_INBAND_RING,
  /**
   * The peer answered a command of the application, or did not: @c command. One for each
   * command it was sent, in their order; what the subsystem tells the peer by itself is left
   * out.
   */
  PBL_BT_HANDSFREE_EVENT_COMMAND,
};

/** @brief State of the call. */
enum pbl_bt_handsfree_call {
  /** No call. */
  PBL_BT_HANDSFREE_CALL_IDLE,
  /** A call comes in, not answered yet. */
  PBL_BT_HANDSFREE_CALL_INCOMING,
  /** A call is being placed, not answered yet. */
  PBL_BT_HANDSFREE_CALL_OUTGOING,
  /** A call is in course. */
  PBL_BT_HANDSFREE_CALL_ACTIVE,
};

/** @brief Kind of a number, as peers tell it. They may tell others. */
enum pbl_bt_handsfree_number_type {
  /** The peer did not say. */
  PBL_BT_HANDSFREE_NUMBER_TYPE_NONE = 0,
  /** Not known, as is usual of a national number. */
  PBL_BT_HANDSFREE_NUMBER_TYPE_UNKNOWN = 129,
  /** International, with the prefix of its country. */
  PBL_BT_HANDSFREE_NUMBER_TYPE_INTERNATIONAL = 145,
};

/** @brief What became of a command. */
enum pbl_bt_handsfree_result {
  /** The peer accepted it. */
  PBL_BT_HANDSFREE_RESULT_ACCEPTED,
  /** The peer refused it. */
  PBL_BT_HANDSFREE_RESULT_REJECTED,
  /** The peer did not answer in time. Its service stays connected. */
  PBL_BT_HANDSFREE_RESULT_TIMED_OUT,
  /** It could not be sent. */
  PBL_BT_HANDSFREE_RESULT_FAILED,
};

/** @brief What a peer tells about itself and its calls. */
enum pbl_bt_handsfree_indicator {
  /** Whether it has service: 0 or 1. */
  PBL_BT_HANDSFREE_INDICATOR_SERVICE,
  /** Whether a call is in course: 0 or 1. */
  PBL_BT_HANDSFREE_INDICATOR_CALL,
  /** Call being set up: 0 none, 1 incoming, 2 outgoing, 3 outgoing and ringing. */
  PBL_BT_HANDSFREE_INDICATOR_CALLSETUP,
  /** Calls on hold: 0 none, 1 one held and one active, 2 all held. */
  PBL_BT_HANDSFREE_INDICATOR_CALLHELD,
  /** Signal strength: 0 to 5. */
  PBL_BT_HANDSFREE_INDICATOR_SIGNAL,
  /** Whether it roams: 0 or 1. */
  PBL_BT_HANDSFREE_INDICATOR_ROAM,
  /** Battery charge: 0 to 5. */
  PBL_BT_HANDSFREE_INDICATOR_BATTERY,
  /** @cond INTERNAL_HIDDEN */
  PBL_BT_HANDSFREE_INDICATOR_COUNT,
  /** @endcond */
};

/** @brief An event. */
struct pbl_bt_handsfree_event {
  /** What happened, which tells the member that holds the rest. */
  enum pbl_bt_handsfree_event_type type;
  /** Address of the peer it is about, @ref PBL_BT_LINK_ADDR_LEN bytes. */
  const uint8_t *addr;
  union {
    /** Why something failed. */
    int status;
    struct {
      /** Which one. */
      enum pbl_bt_handsfree_indicator id;
      /** Its value. */
      uint8_t value;
    } indicator;
    struct {
      /** State of the call. */
      enum pbl_bt_handsfree_call state;
      /** Number of the other end, empty if not known. */
      const char *number;
    } call;
    struct {
      /** Number of who calls. */
      const char *number;
      /** Its kind, such as a @ref pbl_bt_handsfree_number_type. */
      uint8_t type;
      /** Their name, or @c nullptr if it is not known, or not yet. */
      const char *name;
      /** Whether this number was already told for this call. */
      bool repeated;
    } caller;
    struct {
      /** Whether it is wideband speech, at 16 kHz, instead of narrowband, at 8 kHz. */
      bool wideband;
    } audio;
    struct {
      /** Why. */
      int status;
      /** Whether it was the microphone and the speaker that failed to start. */
      bool streams;
    } audio_failed;
    struct {
      /** Volume, 0 to @ref PBL_BT_HANDSFREE_VOLUME_MAX. */
      uint8_t gain;
    } volume;
    struct {
      /** Microphone gain, 0 to @ref PBL_BT_HANDSFREE_VOLUME_MAX. */
      uint8_t gain;
    } mic_gain;
    struct {
      /** Whether the ring tone of the peer comes over the audio of the call. */
      bool on;
    } inband_ring;
    struct {
      /** The command was a request to dial a number. */
      bool dial;
      /** What became of the command. */
      enum pbl_bt_handsfree_result result;
      /** 0 if it was accepted, a code of the host otherwise. */
      int status;
      /** Whether the peer said why it refused. */
      bool has_reason;
      /** Why: a code of the extended errors of the profile. */
      uint16_t reason;
    } command;
  };
};

/**
 * @brief Takes an event.
 *
 * @param event Event, valid during the call only.
 * @param arg Argument given to @ref pbl_bt_handsfree_init.
 */
typedef void pbl_bt_handsfree_event_fn(const struct pbl_bt_handsfree_event *event, void *arg);

/** @brief What the subsystem works with. It has to stay valid. */
struct pbl_bt_handsfree_config {
  /** Microphone: 16-bit capture of one channel at 8 kHz and 16 kHz. */
  const struct pbl_audio *mic;
  /** Speaker: 16-bit playback of one channel at 8 kHz and 16 kHz. */
  const struct pbl_audio *speaker;
  /**
   * Microphone gain at the highest gain of the profile, in mdB: the speaker, next to it, must
   * not saturate it.
   */
  int32_t mic_gain_mdb;
  /**
   * How far under its highest gain the speaker is at the highest volume, in mdB, to keep it out
   * of distortion.
   */
  int32_t speaker_headroom_mdb;
  /** What a step of the volume, or of the microphone gain, changes the gain by, in mdB. */
  int32_t volume_step_mdb;
#ifdef CONFIG_BT_HANDSFREE_AEC
  /**
   * Where the echo of the speaker is in the microphone, which depends on the audio path: the
   * delay and the span of the echo canceller, in ms (pbl/aec/aec.h).
   */
  uint32_t aec_delay_ms;
  /** See @c aec_delay_ms. */
  uint32_t aec_span_ms;
#endif
};

/** @brief Counters of the audio of the call, from when it last connected. */
struct pbl_bt_handsfree_audio_stats {
  /** Packets received. */
  unsigned int rx_packets;
  /** Packets or frames that came damaged, or did not come once the peer had sent some. */
  unsigned int rx_bad;
#ifdef CONFIG_BT_HANDSFREE_PLC
  /** Of those, the ones made up. */
  unsigned int rx_concealed;
#endif
  /** Packets or frames sent. */
  unsigned int tx_packets;
  /** Packets or frames not sent: the controller had enough waiting, or no room. */
  unsigned int tx_dropped;
  /** Times the speaker had nothing to play. */
  unsigned int underruns;
  /** Times the microphone had no room to capture into. */
  unsigned int overruns;
  /** Times there was nothing of the microphone to send. */
  unsigned int tx_gaps;
  /** Times samples of the peer were dropped: the speaker was late, or had no room for them. */
  unsigned int playback_drops;
  /** Times samples of the microphone were dropped: they were late. */
  unsigned int capture_drops;
  /** Periods the speaker or the microphone missed. */
  unsigned int xruns;
};

/** @brief State of the subsystem, as far as a peer goes. */
struct pbl_bt_handsfree_status {
  /** Whether there is a peer with a link the rest is about: @c addr. */
  bool link;
  /** Address of that peer. */
  uint8_t addr[PBL_BT_LINK_ADDR_LEN];
  /** Whether the hands-free service of the peer is connected. */
  bool service;
  /** Whether this peer can accept a dial command now. */
  bool can_dial;
  /** Whether the audio of a call of the peer is here. */
  bool audio;
  /** Whether that audio is wideband speech. */
  bool wideband;
  /** State of the call. */
  enum pbl_bt_handsfree_call call;
  /** Volume the speaker is at, 0 to @ref PBL_BT_HANDSFREE_VOLUME_MAX. */
  uint8_t volume;
  /** Gain the microphone is at, 0 to @ref PBL_BT_HANDSFREE_VOLUME_MAX. */
  uint8_t mic_gain;
  /** Whether the peer plays its ring tone over the audio of the call. */
  bool inband_ring;
  /** Counters of the audio. */
  struct pbl_bt_handsfree_audio_stats stats;
#ifdef CONFIG_BT_HANDSFREE_AEC
  /** Whether the echo canceller is on. */
  bool aec;
  /** How much weaker the echo comes out of the canceller, in dB. */
  int aec_attenuation_db;
  /** The share of it its filter gives, in dB. */
  int aec_filter_attenuation_db;
  /** Where the canceller finds the echo, in samples after the speaker gets it. */
  unsigned int aec_delay;
#endif
};

/**
 * @brief Initialize the subsystem.
 *
 * Call it once the host and the Classic link are initialized, before the host starts. It takes
 * the synchronous data of the host.
 *
 * @param config What to work with.
 * @param fn Called with the events.
 * @param arg Argument for @p fn.
 * @return 0, @c -ENOTSUP if the microphone or the speaker cannot do both rates, @c -ENOMEM
 *         without room for their buffers, another negative errno of theirs, or @c -EIO if the
 *         host refuses the profile.
 */
int pbl_bt_handsfree_init(const struct pbl_bt_handsfree_config *config,
                          pbl_bt_handsfree_event_fn *fn, void *arg);

/**
 * @brief Answer the incoming call.
 *
 * @param addr Address of the peer whose call it is, @ref PBL_BT_LINK_ADDR_LEN bytes, or
 *        @c nullptr for a peer whose call rings, or else the peer the commands go to.
 * @return 0 if the peer was told, with a @ref PBL_BT_HANDSFREE_EVENT_COMMAND to follow, as for
 *         the other commands; @c -ENOTCONN without such a peer, or if its service is not
 *         connected; @c -EBUSY if it has too many commands to answer yet; @c -EINVAL if the
 *         host does not take the command; @c -EIO if it fails otherwise.
 */
int pbl_bt_handsfree_answer(const uint8_t *addr);

/**
 * @brief Reject the incoming call, or end the one in course.
 *
 * @param addr Address of the peer whose call it is, or @c nullptr for the peer the commands go
 *        to.
 * @return 0 or a negative errno, as @ref pbl_bt_handsfree_answer.
 */
int pbl_bt_handsfree_hangup(const uint8_t *addr);

/**
 * @brief Place a call.
 *
 * @param addr Address of the peer to place it with, or @c nullptr for the peer the commands go
 *        to.
 * @param number Number to call.
 * @return 0 or a negative errno, as @ref pbl_bt_handsfree_answer; @c -EINVAL for what is not a
 *         number, or @c -EBUSY if a call or command is already in progress.
 */
int pbl_bt_handsfree_dial(const uint8_t *addr, const char *number);

/**
 * @brief Set the volume: the speaker is set to it, now or when the audio of a call starts, and
 * the peer told.
 *
 * The peer told is the one the commands go to. Without the service of a peer, the peer is told
 * when its service connects, as it is every time. A volume the peer sets takes its place.
 *
 * @param gain Volume, 0 to @ref PBL_BT_HANDSFREE_VOLUME_MAX.
 * @return 0, with a @ref PBL_BT_HANDSFREE_EVENT_COMMAND to follow if the peer was told now;
 *         @c -EINVAL for a volume out of range; @c -EBUSY or @c -EIO as
 *         @ref pbl_bt_handsfree_answer.
 */
int pbl_bt_handsfree_set_volume(uint8_t gain);

/**
 * @brief Set the microphone gain: the microphone is set to it, now or when the audio of a call
 * starts, and the peer told.
 *
 * As @ref pbl_bt_handsfree_set_volume.
 *
 * @param gain Gain, 0 to @ref PBL_BT_HANDSFREE_VOLUME_MAX.
 * @return 0, @c -EINVAL for a gain out of range, or @c -EBUSY or @c -EIO as
 *         @ref pbl_bt_handsfree_answer.
 */
int pbl_bt_handsfree_set_mic_gain(uint8_t gain);

/**
 * @brief Take the audio of the call, or give it back to the peer.
 *
 * Giving it back while it is being taken cancels that, and no event follows. Giving it back
 * from @ref PBL_BT_HANDSFREE_EVENT_AUDIO_CONNECTED refuses audio the peer brought: the
 * microphone and the speaker are not started. No @ref PBL_BT_HANDSFREE_EVENT_COMMAND follows
 * either way.
 *
 * @param addr Address of the peer whose call it is, or @c nullptr for the peer the commands go
 *        to.
 * @param on Whether the device has the audio.
 * @return 0; @c -ENOTCONN without such a peer, or if its service is not connected;
 *         @c -EALREADY if the audio is here or being taken already; @c -EBUSY or @c -EIO as
 *         @ref pbl_bt_handsfree_answer.
 */
int pbl_bt_handsfree_set_audio(const uint8_t *addr, bool on);

#ifdef CONFIG_BT_HANDSFREE_AEC
/**
 * @brief Turn the echo canceller on or off. It is on at first.
 *
 * While it is on, a peer whose service connects is told not to cancel echo or reduce noise
 * itself.
 *
 * @param on Whether the echo of the speaker is taken out of the microphone.
 */
void pbl_bt_handsfree_set_aec(bool on);
#endif

/**
 * @brief Get the state of the subsystem, as far as a peer goes.
 *
 * @param addr Address of the peer, or @c nullptr for the peer the commands go to, or without
 *        one a peer with a link.
 * @param[out] status Where to write it. The gains, the counters and the figures of the echo
 *        canceller are those of the device, whatever the peer.
 * @return 0, or @c -ENOENT if there is no link to the peer given.
 */
int pbl_bt_handsfree_get_status(const uint8_t *addr, struct pbl_bt_handsfree_status *status);

/** @} */
