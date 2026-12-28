# Flexifi with your own setup page

The setup page of this example is [main/page.html](main/page.html): under 4 KB, with no other files. It lists the networks nearby, connects to one and shows the result. The built-in pages are left out of the firmware.

| File | What it does |
| --- | --- |
| `main/page.html` | The page. Change it as you like. |
| `main/CMakeLists.txt` | Embeds the page with `EMBED_FILES`. |
| `main/main.cpp` | Passes it to Flexifi as `Options::page`. |
| `sdkconfig.defaults` | Turns the built-in pages off with `CONFIG_FLEXIFI_BUILTIN_PAGES=n`. |
| `main/idf_component.yml` | Gets Flexifi from the ESP Component Registry, or from the repository around this example. |

## Build

You need ESP-IDF 6.1 or later and an ESP32 or ESP32-S3 with 4 MB of flash.

```
idf.py set-target esp32
idf.py flash monitor
```

Join the Wi-Fi network `Flexifi-Setup`. Your phone should open the page by itself; if not, go to `http://192.168.4.1/`.

Inside a clone of the repository, its folder must be named `flexifi`.

## When you write your own

[API.md](../../../API.md) in the component describes the requests the page can make. Two things are easy to miss:

- While the device connects, its setup network moves to the channel of the new network, and the phone loses contact for a moment. Requests fail or hang then. The page gives each one a timeout and keeps asking `/status`.
- Anyone nearby can choose a network name. Show names with `textContent`, never with `innerHTML`.

To send a larger page compressed, embed the output of `gzip -9 page.html` and also set `Options::page_gzip`.
