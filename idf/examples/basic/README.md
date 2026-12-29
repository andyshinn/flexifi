# Basic example

Connects to a saved network, or opens the setup network `Flexifi-Setup`. Join it with a phone and choose
your network on the page that opens. If no page opens, go to `http://192.168.4.1`.

```bash
idf.py set-target esp32   # or esp32s3
idf.py build flash monitor
```

The log shows the portal starting and stopping, and the address once connected:

```
I (5301) basic: join 'Flexifi-Setup' to set up Wi-Fi
I (48214) basic: connected as 192.168.1.42
```

`sdkconfig.defaults` sets the HTTP header limit that some browsers need, and the size of the flash and the
app partition.
