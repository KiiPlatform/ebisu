# kmqtt {#kmqtt_readme}

`kmqtt` is a compact MQTT 3.1 and 3.1.1 client for resource-limited devices.
It is an `ebisu_mqtt_t`, the MQTT client core's `ebisu_mqtt.h` describes,
which `kii`'s push task drives, so most applications use `kii` or `tio` and
never call `kmqtt` themselves.

`kmqtt` does no networking of its own: it runs on an `ebisu_socket_t` the
application supplies, which also does TLS. It has no task of its own, and
allocates nothing: what it sends is built in a buffer of the application's, and
each message it receives is read into it.

## Supported features

- CONNECT in MQTT 3.1 or 3.1.1, with a client identifier, a user name and a
  password, a keep-alive, a clean session or a session the broker keeps, and a
  will at QoS 0 or 1, retained or not. CONNACK's return code and Session Present
  are given back.
- SUBSCRIBE to one or more topic filters at once, each at QoS 0 or 1, and
  SUBACK's code for each.
- PUBLISH at QoS 0 and 1, of a payload of any size: a message larger than the
  buffer goes out a buffer at a time. At QoS 1, kmqtt gives the message its
  packet identifier, and a message sent again keeps the one it had.
- Messages received at QoS 0 and 1, acknowledged at QoS 1 once handed over.
  One too large for the buffer is dropped, and acknowledged all the same.
- The keep-alive: PINGREQ early enough for a receive that runs into its
  timeout, and the connection taken for lost when its PINGRESP doesn't come.
- What MQTT 3.1.1 doesn't let a broker send is refused, and the connection
  closed: a packet out of place, one with other flags or of another length than
  its type has, a message at QoS 2, a PUBACK of no message sent on the
  connection, a topic that isn't one.

## Limitations

- No QoS 2, no UNSUBSCRIBE, and no MQTT 5.
- One operation at a time, from one task: subscribe waits for its SUBACK, and
  wait is where kmqtt receives and keeps the connection alive, so the caller
  calls it often enough.

## Set up a `kmqtt_t`

```c
    kmqtt_t mqtt;
    char mqtt_buff[2048];

    kmqtt_init(&mqtt);
    kmqtt_set_socket(&mqtt, &mqtt_sock_ctx.base, 15);
    kmqtt_set_buff(&mqtt, mqtt_buff, sizeof(mqtt_buff));
    kmqtt_set_system(&mqtt, system);
```

- **Socket**: an `ebisu_socket_t`, blocking, with a send timeout and the
  receive timeout given with it. A socket with `recv_wait` lets `wait` return
  within its timeout, rather than once a receive does.
- **Buffer**: holds CONNECT, its credentials and will included, SUBSCRIBE, and
  each message received, its topic included. CONNECT is cleared from it once
  sent.
- **System**: its `monotonic_ms` times the keep-alive; without one, the time is
  estimated from the receive timeouts and waits. Its `delay_ms` is waited with
  after a receive that waited for nothing, on a socket without `recv_wait`.

Then `kmqtt_t`'s `base` is the client: its `connect`, `subscribe`, `publish`,
`wait` and `disconnect` are as `ebisu_mqtt.h` describes.

## Building

`kmqtt` is built as part of ebisu, as described in the
[top-level README](https://github.com/KiiPlatform/ebisu/blob/master/README.md#building),
as `libebisu_kmqtt`, which links `libebisu_core`.
