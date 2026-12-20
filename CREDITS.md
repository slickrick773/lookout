# What Lookout is built on, and whom to thank

Lookout itself, and the kit it is built on (`kit/`), are slickrick773's, under the GNU General Public License,
version 3: [LICENSE](LICENSE). The other licences' texts are in `licenses/`.

Additional permission under GNU GPL version 3 section 7: if you modify Lookout, or any covered work, by linking or
combining it with the libraries Espressif Systems publishes only in compiled form (the Wi-Fi, Bluetooth and radio
libraries of ESP-IDF and of the Arduino core for ESP32), the licensors of Lookout grant you additional permission to
convey the resulting work. Corresponding Source for a non-source form of such a combination shall include the source
code of the parts of Lookout used, and need not include the source code of those libraries.

## Other people's code inside the firmware

Read from the linker's own maps, not from memory: the handheld's image, and the node's for the XIAO and for the
T-Dongle, which link the same things as each other. The Arduino libraries a node uses are Wi-Fi, Network, BLE and Preferences.

| What | Whose | Licence | In |
| --- | --- | --- | --- |
| Arduino core for ESP32, 3.3.12, and its Wi-Fi, BLE, SD, FS, LittleFS, SPI, Wire, I2S and Preferences libraries | Espressif, the Arduino project, Ivan Grokhotkov, Paul Stoffregen, Hernando Barragan and others | **LGPL 2.1 or later** (the `BLE` library and some files: Apache 2.0) | handheld and nodes |
| ESP-IDF 5.5, with the Wi-Fi, Bluetooth and radio libraries that come as binaries | Espressif Systems | Apache 2.0 | handheld and nodes |
| `librftest.a`, `libbttestmode.a`, from ESP-IDF 5.5.5 | Espressif Systems | Apache 2.0 | handheld, for its SPECTRUM page |
| FreeRTOS kernel | Amazon.com and others | MIT | handheld and nodes |
| lwIP | Swedish Institute of Computer Science | BSD | handheld and nodes |
| wpa_supplicant | Jouni Malinen and contributors | BSD | handheld and nodes |
| Mbed TLS | Arm and contributors | Apache 2.0 | handheld and nodes |
| newlib | Red Hat and others | BSD and alike | handheld and nodes |
| FatFs | ChaN | FatFs licence (BSD style) | handheld |
| TLSF allocator | Matthew Conte | BSD | handheld and nodes |
| cJSON | Dave Gamble and contributors | MIT | handheld and nodes |
| Mozilla's list of certificate authorities, for uploads | Mozilla | [MPL 2.0](https://www.mozilla.org/MPL/2.0/); the list itself is in [ESP-IDF](https://github.com/espressif/esp-idf/tree/v5.5/components/mbedtls/esp_crt_bundle) | handheld |
| SPIFFS | Peter Andersson | MIT | handheld |
| esp_littlefs | Brian Pugh | MIT | handheld |
| littlefs | The littlefs authors, Arm | BSD | handheld |
| GCC's support libraries | Free Software Foundation | GPL 3 with the runtime exception, which allows this use | handheld and nodes |
| TFT_eSPI 2.5.43 | Bodmer; parts by Adafruit | FreeBSD, MIT, BSD | handheld |
| XPowersLib | lewis he | MIT | handheld |
| ESP32-C5-BSP | slickrick773; the parts by others are listed there | MIT, Apache 2.0 for five files, TFT_eSPI's for eight | handheld |
| Skateboard | slickrick773 | GPL 3, with Lookout; its code is in `kit/` | handheld and nodes |

## Thanks, for facts and ideas (no code)

- [SGT. WARHOG](https://github.com/0ct0sec/SGTWARHOG) by 0ct0 (MIT): how the C5's radio can be read raw, and the idea of
  an arrow from turning on the spot. SPECTRUM and FIND's dial follow it.
- [flock-you](https://github.com/colonelpanichacks/flock-you) by colonelpanichacks (MIT), which names nitekry
  (OrdoOuroboros), DeFlockJoplin and nsm_barii: what Flock's battery packs call themselves and how its cameras ask for
  Wi-Fi.
- [AirGuard](https://github.com/seemoo-lab/AirGuard) by SEEMOO Lab (Apache 2.0): which two bits tell an AirTag from an
  iPhone.
- [esp-sdr](https://github.com/ESPARGOS/esp-sdr) notes by ESPARGOS: the figures of the radio's filters.

The rest of the watch list is from the IEEE and Bluetooth SIG registries and from what devices say of themselves in
public. File formats and interfaces are those WiGLE, WarDrift, WDG Wars, WarDriveGo, Biscuit and Wireshark publish.

## The LGPL part

The Arduino core is LGPL 2.1 and is linked into each image. Its text is in `licenses/`, and a zip of the image's
compiled parts goes beside each release so that it can be linked again with a changed core. The same zip holds
the source of the core and of its libraries as they were built, in `arduino-source/`. Lookout's handheld
builds the core's SD library with one file changed (a block the card rejects is sent again); the changed file says
so at its top and the script that makes the change is in the zip.
