# ESP-NOW room sensor

This ESP32-C3 firmware reads temperature and relative humidity from an SHT31
module at I²C address `0x44` and sends a sample every 30 seconds. The kitchen panel
shows the latest valid sample in its bottom-right card and marks it old after
three minutes without a valid update from that sender.

Connect the SHT31 module using 3.3 V and a common ground. Set SDA, SCL and the
radio channel in the **Room sensor** menu. Defaults are GPIO 4, GPIO 5 and
channel 1. The channel must match the access point used by the kitchen panel
in station mode. The sender can run without joining the Wi-Fi network, and
the panel must enter station mode to initialize its ESP-NOW receiver.
[SHT31 datasheet](https://sensirion.com/media/documents/213E6A3B/63A5A569/Datasheet_SHT3x_DIS.pdf) · [ESP-NOW documentation](https://docs.espressif.com/projects/esp-idf/en/v5.4.4/esp32c3/api-reference/network/esp_now.html)

From the repository root, with ESP-IDF 5.4 activated:

```sh
mkdir -p AI_OTHER/build/room-sensor
idf.py -C examples/room-sensor -B "$PWD/AI_OTHER/build/room-sensor" \
  -D SDKCONFIG="$PWD/AI_OTHER/build/room-sensor/sdkconfig" menuconfig
idf.py -C examples/room-sensor -B "$PWD/AI_OTHER/build/room-sensor" \
  -D SDKCONFIG="$PWD/AI_OTHER/build/room-sensor/sdkconfig" build
```

Flash the example to the separate sensor ESP32-C3. Keep only the intended
transmitter active when starting the panel. This version binds the first valid
source MAC for the current boot and uses an unencrypted broadcast for room
telemetry. Power off the transmitter for three minutes to check the stale
indicator, then restart it to check recovery on the next panel refresh.

The seven-byte packet starts with `4B 43 01`. Bytes 3–4 contain signed
temperature in hundredths of a degree Celsius, little endian. Bytes 5–6
contain unsigned relative humidity in hundredths of a percent, little endian.
Frame length, version and physical ranges are checked on the panel.
