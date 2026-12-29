# Flexifi API for ESP-IDF

This describes the **ESP-IDF component**. The Arduino library in the same repository has other options, other JSON and a WebSocket: nothing here applies to it.

- The C++ API is documented in [idf/include/flexifi.hpp](idf/include/flexifi.hpp).
- The HTTP interface below is for your own setup page, or for a phone app that sets up the device. It is stable: within version 2 its routes, fields and states stay as they are. New JSON fields may be added, so ignore those you do not know.

## Your own page

```cpp
extern const char page_start[] asm("_binary_page_html_start");  // EMBED_FILES "page.html"
extern const char page_end[] asm("_binary_page_html_end");

flexifi::Options options;
options.server = server;
options.page = std::string_view(page_start, page_end - page_start);
```

| Option | Default | |
| --- | --- | --- |
| `Options::page` | empty | A complete HTML page in UTF-8. It is sent unchanged and used instead of `theme`; `title` is not used either. It is not copied, so it must outlive the `Flexifi` object. |
| `Options::page_gzip` | `false` | The page is gzip-compressed. It is always sent with `Content-Encoding: gzip`, whatever the browser accepts. Needs `max_resp_headers` of at least 3 in `httpd_config_t`; the default is 8. |
| `CONFIG_FLEXIFI_BUILTIN_PAGES` | on | In `menuconfig` under *Component config → Flexifi*. Turn it off to leave the built-in pages out of the firmware. `begin()` then returns `ESP_ERR_INVALID_ARG` if `Options::page` is empty. |

Put styles and scripts into the page itself: a phone on the setup network has no internet access. [idf/examples/own_page](idf/examples/own_page) is a complete example.

## Where it answers

The routes exist while the portal is open, and answer only on the device's setup network, at `http://192.168.4.1/` unless the app changed that address. A request through any other network gets a `404`.

| Route | Purpose |
| --- | --- |
| `GET /`, `GET /portal` | The setup page |
| [`GET /scan`](#get-scan) | Start a scan |
| [`GET /networks.json`](#get-networksjson) | The networks found |
| [`POST /connect`](#post-connect) | Connect to a network, and save it if that works |
| [`GET /status`](#get-status) | Progress and result |
| [`POST /reset`](#post-reset) | Forget all saved networks |

- Any other URL on the setup network, unless the app handles it itself, gets a `302` to the setup page, so that phones open it by themselves.
- There is no login: anyone who can join the setup network can use these routes. It is open, and passwords cross it unencrypted, unless you set `Options::ap_password` or `generate_password`.

## Common to all JSON routes

- Answers are `application/json` with status `200`, also when something failed: check `success`.
- `/scan`, `/connect` and `/reset` answer `{"success": <boolean>, "message": "<text>"}`. The message is English text for the user. Its wording may change, so do not test for it.
- `"Busy. Please try again."` means that the device has too many requests waiting. Nothing was started.
- `success: true` means that the work has started, not that it is done. Ask `/status` for the result.
- Only `/connect` takes a body. If another route gets one, the device closes the connection without an answer.
- **Requests can fail or hang** while the device scans, and while it connects, because its setup network then moves to the channel of the new network. Give each request a timeout of a few seconds, and keep asking `/status`, once a second.

## `GET /scan`

Starts a scan. The portal also does this by itself when it opens.

| Answer | Meaning |
| --- | --- |
| `{"success":true,"message":"Scan initiated"}` | Started, or one was already in progress |
| `{"success":false,"message":"Scan throttled. Please wait 4 more seconds."}` | The last scan ended less than 5 seconds ago. Its results are still there. |
| `{"success":false,"message":"Busy. Please try again."}` | See above |

Then ask `/status` until `scan_in_progress` is `false`, and read `/networks.json`. A scan that gives no result is given up after 15 seconds. During a connection attempt it waits until the attempt ends.

## `GET /networks.json`

The result of the last scan that worked.

```json
{"networks":[{"ssid":"Home","rssi":-52,"secure":true},{"ssid":"Café","rssi":-71,"secure":false}]}
```

| Field | Type | |
| --- | --- | --- |
| `ssid` | string | The network's name. Anyone nearby can choose it, so show it as text, never as HTML. |
| `rssi` | number | Signal strength in dBm; closer to 0 is stronger |
| `secure` | boolean | `false` for an open network |

There are at most 20 networks, strongest first, one entry per name. The list is empty before the first scan ends. Hidden networks and names that are not valid UTF-8 are left out.

## `POST /connect`

Connects to a network. The body is `application/x-www-form-urlencoded`, as a `URLSearchParams` object gives it:

```
ssid=Home&password=correct+horse
```

| Field | |
| --- | --- |
| `ssid` | Required, 1 to 32 bytes. Send it in UTF-8, as `/networks.json` gives it. |
| `password` | Required, but empty for an open network. Otherwise a passphrase of 8 to 63 bytes, or a key of 64 hexadecimal digits. |
| one per [parameter](#parameters) | Optional |

| Answer | Meaning |
| --- | --- |
| `{"success":true,"message":"Connection initiated"}` | The attempt starts. It replaces one in progress, and ends the current connection. |
| `{"success":false,"message":"Invalid request"}` | `ssid` or `password` is missing, or not encoded correctly |
| `{"success":false,"message":"The name can have up to 32 characters. A password needs 8 to 64."}` | A value has the wrong length or contains a zero byte |
| `{"success":false,"message":"<text for the user>"}` | The value of a parameter is not valid |
| `{"success":false,"message":"Busy. Please try again."}` | See above |

After `success: false`, nothing was connected or saved. Only the length and zero bytes are checked: other mistakes, such as 64 characters that are not hexadecimal, make the attempt fail.

The body needs a `Content-Length` and can have up to 512 bytes, plus `id.size() + 2 + 3 * max_length` for each parameter. That sum can be at most 9999, or `begin()` fails. If it is larger or chunked, or takes more than 2 seconds to arrive, the device closes the connection without an answer.

The attempt ends after `Options::connect_timeout_ms`, 15 seconds by default. Ask `/status` until `connect_state` is no longer `connecting`. The network is saved only if the connection works. The portal then normally stays open for 15 more seconds, so that the page can show the result, and closes. There are two exceptions:

- It closes earlier if `Options::portal_timeout_ms` runs out first.
- It stays open if the new connection is lost in that time.

So if the page gets no more answers, it cannot know the result: the device may have connected, or the portal may have timed out.

## `GET /status`

```json
{"wifi_state":"connected","ssid":"Home","ip":"192.168.1.23","scan_in_progress":false,"connect_state":"connected","reset_state":"none"}
```

| Field | Type | |
| --- | --- | --- |
| `wifi_state` | string | `disconnected`, `connecting` or `connected`. Also follows the device's own attempts with saved networks. |
| `ssid` | string | The network it is connected or connecting to, or empty |
| `ip` | string | The device's address on that network. Empty unless connected. |
| `scan_in_progress` | boolean | A scan is running or waiting to start |
| `connect_state` | string | The latest attempt from `/connect` or the app's own `connect()`, see below |
| `reset_state` | string | The latest `/reset` or `forget_all()`, see below |
| `parameters` | object | Only if the app declared [parameters](#parameters) |

| `connect_state` | |
| --- | --- |
| `none` | No attempt since the device started |
| `connecting` | In progress |
| `connected` | It worked. This stays if the connection is lost later, so check that `wifi_state` is `connected` too, and that `ssid` is the network you asked for. |
| `failed` | Wrong password, network not found, or no answer in time. The device does not say which. |

| `reset_state` | |
| --- | --- |
| `none` | No reset since the device started |
| `pending` | In progress |
| `done` | The networks are erased |
| `failed` | Flash could not be written. The networks are still saved. |

## `POST /reset`

Erases all saved networks. It does not end the current connection, and it does not erase parameters: the app does that with `Flexifi::forget_parameters()`. Send no body.

| Answer | Meaning |
| --- | --- |
| `{"success":true,"message":"Configuration reset"}` | Accepted. Ask `/status` until `reset_state` is no longer `pending`. |
| `{"success":false,"message":"Busy. Please try again."}` | See above |

## Parameters

An app can ask for values of its own, such as the address of a server, by declaring them in `Options::parameters`. The type `Parameter` is in [common/flexifi/parameter.hpp](common/flexifi/parameter.hpp). The built-in pages show a field for each one. Your own page has to bring its own fields.

- **Sending:** add one form field per parameter to `POST /connect`, named like its `id`. Send a checkbox as `1` or `0`. A browser leaves out a box that is not checked, so add the `0` yourself.
- **Keeping:** a field that is missing keeps the saved value. So does an empty field of the type `Password`.
- **Errors:** if a value is not valid, `/connect` answers `success: false` with a message for the user, and nothing is connected or saved.
- **Saving:** the values are saved once that connection works, before the app's `connected` callback runs. A failed attempt changes nothing.
- **Reading:** `/status` has the current values as strings, or the defaults if none are saved. Those of the type `Password` are left out.

```json
"parameters":{"mqtt_host":"mqtt.example.com","use_tls":"1"}
```

In the app:

| | |
| --- | --- |
| `std::string Flexifi::parameter(const std::string& id) const` | The saved value, or the default |
| `esp_err_t Flexifi::forget_parameters()` | Erases the saved values. `forget_all()` and `POST /reset` erase only networks. |
