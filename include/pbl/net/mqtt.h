/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <pbl/kernel/types.h>
#include <pbl/net/tls.h>

/**
 * @defgroup net_mqtt MQTT
 * @ingroup net
 * @brief MQTT 3.1.1 client, over TLS if asked.
 * A client keeps a connection to a broker. Its calls block the caller until done, taking in what
 * comes meanwhile, and messages to its subscriptions go to a callback on the caller's thread.
 * Between calls, pbl_net_mqtt_process() takes in what has come and keeps the connection alive: it
 * has to be called at least every half keep alive interval, or with a timeout, as it wakes up for
 * the interval itself. One thread at a time uses a client.
 * @code{.c}
 * static void on_message(const struct pbl_net_mqtt_message *msg, void *user) {
 *   printf("%s: %.*s\n", msg->topic, (int)msg->len, (const char *)msg->payload);
 * }
 * const struct pbl_net_mqtt_config cfg = {
 *   .host = "broker.example.com",
 *   .client_id = "device-1",
 *   .keep_alive = 60U,
 *   .clean_session = true,
 *   .on_message = on_message,
 * };
 * struct pbl_net_mqtt *c;
 * ret = pbl_net_mqtt_connect(&cfg, &c, nullptr, PBL_SEC(10));
 * ret = pbl_net_mqtt_subscribe(c, "sensors/+/temp", 1U, PBL_SEC(5));
 * for (;;) {
 *   ret = pbl_net_mqtt_process(c, PBL_SEC(1));
 * }
 * @endcode
 * @{
 */

/** @brief A message. */
struct pbl_net_mqtt_message {
  /** Topic. */
  const char *topic;
  /** Payload. */
  const void *payload;
  /** Length of @ref payload. */
  size_t len;
  /**
   * Quality of service: 0 at most once, 1 at least once, 2 exactly once. Exactly once holds within
   * a connection: what was in flight when one ended is not resumed with the session, so such a
   * message may be lost, or come twice.
   */
  uint8_t qos;
  /** Whether the broker keeps the message for later subscribers, or kept it. */
  bool retain;
};

/** @brief How a client connects. */
struct pbl_net_mqtt_config {
  /** Broker: a name or an address. Names resolve to IPv4 first, then IPv6. */
  const char *host;
  /** Port, 0 for 1883, or 8883 over TLS. */
  uint16_t port;
  /** CAs to check the broker against, and a certificate if it asks for one: TLS if set. */
  const struct pbl_net_tls_creds *tls;
  /** Client identifier, empty for the broker to assign one to a clean session. */
  const char *client_id;
  /** User name, or none. */
  const char *username;
  /** Password, or none; only with a user name. */
  const char *password;
  /** Keep alive interval in seconds, 0 for none. */
  uint16_t keep_alive;
  /**
   * Whether to start a new session rather than resume the one the broker keeps: its subscriptions,
   * and the messages it queued for them, which come once pbl_net_mqtt_process() is called.
   */
  bool clean_session;
  /** Message the broker publishes if the connection ends without pbl_net_mqtt_disconnect(). */
  const struct pbl_net_mqtt_message *will;
  /**
   * Called for each message to a subscription, once even for those at least once. It may publish
   * at quality of service 0, and call nothing else of the client.
   */
  void (*on_message)(const struct pbl_net_mqtt_message *msg, void *user);
  /** Passed to @ref on_message. */
  void *user;
};

/** @brief A client. */
struct pbl_net_mqtt;

/**
 * @brief Connect to a broker.
 * Takes one of @c CONFIG_NET_MQTT_CLIENTS clients.
 * @param cfg How to connect, kept in use until pbl_net_mqtt_disconnect().
 * @param[out] c Client.
 * @param[out] session_present Whether the broker resumed a session, or none.
 * @param timeout How long connecting may take.
 * @return 0, @c -EINVAL for a configuration that cannot be used, @c -ENOMEM without a client free,
 * @c -ENOENT for a name that does not resolve, @c -ECONNREFUSED if the broker refuses the client,
 * @c -EACCES if it refuses its credentials, @c -EPROTONOSUPPORT if it does not take MQTT 3.1.1,
 * @c -EPROTO for an answer that is not MQTT, @c -ETIMEDOUT, or an error of the connection or the
 * TLS session.
 */
int pbl_net_mqtt_connect(const struct pbl_net_mqtt_config *cfg, struct pbl_net_mqtt **c,
                         bool *session_present, pbl_timeout_t timeout);

/**
 * @brief Publish a message.
 * At quality of service 1 and 2, waits for the broker to acknowledge it. A message whose
 * acknowledgement has not come when the connection ends is for the caller to publish again.
 * @param c Client.
 * @param msg Message, to a topic without wildcards.
 * @param timeout How long to wait.
 * @return 0, @c -EINVAL for a bad topic or quality of service, @c -EBUSY at quality of service 1 or
 * 2 from @ref pbl_net_mqtt_config.on_message, or an error as for pbl_net_mqtt_process().
 */
int pbl_net_mqtt_publish(struct pbl_net_mqtt *c, const struct pbl_net_mqtt_message *msg,
                         pbl_timeout_t timeout);

/**
 * @brief Subscribe to a topic filter.
 * @param c Client.
 * @param filter Topic filter, with @c + for any one level and a trailing @c # for any levels below.
 * @param qos Highest quality of service to receive at.
 * @param timeout How long to wait.
 * @return The quality of service granted, @c -EINVAL for a bad filter or quality of service,
 * @c -EACCES if the broker refuses the subscription, @c -EBUSY from
 * @ref pbl_net_mqtt_config.on_message, or an error as for pbl_net_mqtt_process().
 */
int pbl_net_mqtt_subscribe(struct pbl_net_mqtt *c, const char *filter, uint8_t qos,
                           pbl_timeout_t timeout);

/**
 * @brief Unsubscribe from a topic filter.
 * @param c Client.
 * @param filter Topic filter, as subscribed.
 * @param timeout How long to wait.
 * @return 0, @c -EINVAL for a bad filter, @c -EBUSY from @ref pbl_net_mqtt_config.on_message, or
 * an error as for pbl_net_mqtt_process().
 */
int pbl_net_mqtt_unsubscribe(struct pbl_net_mqtt *c, const char *filter, pbl_timeout_t timeout);

/**
 * @brief Take in what comes, and keep the connection alive.
 * @param c Client.
 * @param timeout How long to wait for something to come.
 * @return Messages given to @ref pbl_net_mqtt_config.on_message, @c -EMSGSIZE for a message longer
 * than @c CONFIG_NET_MQTT_RX_LEN, acknowledged but dropped, or ending the connection if its topic
 * alone is, @c -EBUSY from @ref pbl_net_mqtt_config.on_message, or an error that ends the
 * connection: @c -EPROTO for what is not MQTT, @c -ETIMEDOUT for a broker that stops answering,
 * @c -ECONNRESET for a broker that closes, @c -ENOTCONN once the connection has ended, or an error
 * of the connection or the TLS session.
 */
int pbl_net_mqtt_process(struct pbl_net_mqtt *c, pbl_timeout_t timeout);

/**
 * @brief Disconnect, and release the client.
 * The broker drops the will. The client is released even if the connection ended before.
 * @param c Client.
 * @return 0, or an error of the connection.
 */
int pbl_net_mqtt_disconnect(struct pbl_net_mqtt *c);

/** @} */
