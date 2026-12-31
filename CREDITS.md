# What Lookout is built on, and whom to thank

Lookout itself, and the kit it is built on (`kit/`), are slickrick773's, under the GNU General Public License,
version 3: [LICENSE](LICENSE). The other licences' texts are in `licenses/`.

Additional permission under GNU GPL version 3 section 7: if you modify Lookout, or any covered work, by linking or
combining it with the libraries Espressif Systems publishes only in compiled form (the Wi-Fi, Bluetooth and radio
libraries of ESP-IDF and of the Arduino core for ESP32), the licensors of Lookout grant you additional permission to
convey the resulting work. Corresponding Source for a non-source form of such a combination shall include the source
code of the parts of Lookout used, and need not include the source code of those libraries.

## Other people's code inside the firmware

Read from the linker's own maps, not from memory: the 3.5" handheld's image, and the node's for the XIAO and for the
T-Dongle, which link the same things as each other. The Arduino libraries a node uses are Wi-Fi, Network, BLE and Preferences.

| What | Whose | Licence | In |
| --- | --- | --- | --- |
| Arduino core for ESP32, 3.3.12, and its Wi-Fi, BLE, SD, FS, LittleFS, SPI, Wire, I2S and Preferences libraries | Espressif, the Arduino project, Ivan Grokhotkov, Paul Stoffregen, Hernando Barragan and others | **LGPL 2.1 or later** (the `BLE` library and some files: Apache 2.0) | 3.5" handheld and nodes |
| ESP-IDF 5.5, with the Wi-Fi, Bluetooth and radio libraries that come as binaries | Espressif Systems | Apache 2.0 | 3.5" handheld and nodes |
| `librftest.a`, `libbttestmode.a`, from ESP-IDF 5.5.5 | Espressif Systems | Apache 2.0 | 3.5" handheld, for its SPECTRUM page |
| FreeRTOS kernel | Amazon.com and others | MIT | 3.5" handheld and nodes |
| lwIP | Swedish Institute of Computer Science | BSD | 3.5" handheld and nodes |
| wpa_supplicant | Jouni Malinen and contributors | BSD | 3.5" handheld and nodes |
| Mbed TLS; and three files of its 3.6.7, changed and made one, in `kit/include/skateboard/core/chachapoly.h` | Arm and contributors | [Apache 2.0](licenses/Apache-2.0.txt) | 3.5" handheld and nodes |
| newlib | Red Hat and others | BSD and alike | 3.5" handheld and nodes |
| FatFs | ChaN | FatFs licence (BSD style) | 3.5" handheld |
| TLSF allocator | Matthew Conte | BSD | 3.5" handheld and nodes |
| cJSON | Dave Gamble and contributors | MIT | 3.5" handheld and nodes |
| Mozilla's list of certificate authorities, for uploads | Mozilla | [MPL 2.0](https://www.mozilla.org/MPL/2.0/); the list itself is in [ESP-IDF](https://github.com/espressif/esp-idf/tree/v5.5/components/mbedtls/esp_crt_bundle) | 3.5" handheld |
| SPIFFS | Peter Andersson | MIT | 3.5" handheld |
| esp_littlefs | Brian Pugh | MIT | 3.5" handheld |
| littlefs | The littlefs authors, Arm | BSD | 3.5" handheld |
| GCC's support libraries | Free Software Foundation | GPL 3 with the runtime exception, which allows this use | 3.5" handheld and nodes |
| TFT_eSPI 2.5.43 | Bodmer; parts by Adafruit | FreeBSD, MIT, BSD | 3.5" handheld |
| XPowersLib | lewis he | MIT | 3.5" handheld |
| ESP32-C5-BSP | slickrick773; the parts by others are listed there | MIT, Apache 2.0 for five files, TFT_eSPI's for eight | 3.5" handheld |
| Skateboard | slickrick773 | GPL 3, with Lookout; its code is in `kit/` | 3.5" handheld and nodes |

### The 4.3" handheld

Read the same way from its own image. It is built with ESP-IDF alone: no Arduino core, so nothing in it is LGPL.

| What | Whose | Licence |
| --- | --- | --- |
| ESP-IDF 6.1, with the Wi-Fi, Bluetooth and radio libraries that come as binaries | Espressif Systems | Apache 2.0 |
| `esp_codec_dev` 1.5.10, for the sound chip | Espressif Systems | [Apache 2.0](licenses/Apache-2.0.txt) |
| NimBLE | The Apache Software Foundation, with Espressif's changes | Apache 2.0 |
| TinyCrypt | Intel | BSD |
| FreeRTOS kernel | Amazon.com and others | MIT |
| lwIP | Swedish Institute of Computer Science | BSD |
| wpa_supplicant | Jouni Malinen and contributors | BSD |
| Mbed TLS 4.1 and TF-PSA-Crypto; and `chachapoly.h` as above, from Mbed TLS 3.6.7 | Arm and contributors | [Apache 2.0](licenses/Apache-2.0.txt) |
| picolibc, and the newlib it comes from | Keith Packard, Red Hat and others | BSD and alike |
| FatFs | ChaN | FatFs licence (BSD style) |
| TLSF allocator | Matthew Conte | BSD |
| The undefined-behaviour checks' runtime | Linaro | BSD |
| Mozilla's list of certificate authorities, for uploads and updates | Mozilla | [MPL 2.0](https://www.mozilla.org/MPL/2.0/); the list itself is in [ESP-IDF](https://github.com/espressif/esp-idf/tree/v6.1/components/mbedtls/esp_crt_bundle) |
| GCC's support libraries, C++'s among them | Free Software Foundation | GPL 3 with the runtime exception, which allows this use |
| Skateboard | slickrick773 | GPL 3, with Lookout; its code is in `kit/` |

### The ESP32-S31-Zero node

Read the same way from its own image. It too is built with ESP-IDF alone, with nothing LGPL in it.

| What | Whose | Licence |
| --- | --- | --- |
| ESP-IDF 6.1, with the Wi-Fi, Bluetooth and radio libraries that come as binaries | Espressif Systems | Apache 2.0 |
| Bluedroid, the Bluetooth host | The Android Open Source Project, Broadcom and others, with Espressif's changes | [Apache 2.0](licenses/Apache-2.0.txt) |
| FreeRTOS kernel | Amazon.com and others | MIT |
| lwIP | Swedish Institute of Computer Science | BSD |
| wpa_supplicant | Jouni Malinen and contributors | BSD |
| Mbed TLS 4.1 and TF-PSA-Crypto; and `chachapoly.h` as above, from Mbed TLS 3.6.7 | Arm and contributors | [Apache 2.0](licenses/Apache-2.0.txt) |
| picolibc, and the newlib it comes from | Keith Packard, Red Hat and others | BSD and alike |
| TLSF allocator | Matthew Conte | BSD |
| GCC's support libraries, C++'s among them | Free Software Foundation | GPL 3 with the runtime exception, which allows this use |
| Skateboard | slickrick773 | GPL 3, with Lookout; its code is in `kit/` |

## Map data

Maps, and the plate readers marked on them, are drawn from [OpenStreetMap](https://www.openstreetmap.org/copyright), © OpenStreetMap contributors,
under the Open Database Licence. None comes with Lookout but pictures of one in these pages; a file you make carries the credit, and the board shows it.

## Thanks, for facts and ideas (no code)

- [SGT. WARHOG](https://github.com/0ct0sec/SGTWARHOG) by 0ct0 (MIT): how the C5's radio can be read raw, and the idea of
  an arrow from turning on the spot. SPECTRUM and FIND's dial follow it.
- [flock-you](https://github.com/colonelpanichacks/flock-you) by colonelpanichacks (MIT), which names nitekry
  (OrdoOuroboros), DeFlockJoplin and nsm_barii: what Flock's battery packs call themselves and how its cameras ask for
  Wi-Fi.
- [AirGuard](https://github.com/seemoo-lab/AirGuard) by SEEMOO Lab (Apache 2.0): which two bits tell an AirTag from an
  iPhone.
- The Bluetana study, [*Please Pay Inside*](https://www.usenix.org/conference/usenixsecurity19/presentation/bhaskar) (Bhaskar and
  others, USENIX Security 2019): which Bluetooth modules were found in fuel-pump skimmers, and how they show themselves.
- [esp-sdr](https://github.com/ESPARGOS/esp-sdr) notes by ESPARGOS: the figures of the radio's filters.

The rest of the watch list is from the IEEE and Bluetooth SIG registries and from what devices say of themselves in
public. File formats and interfaces are those WiGLE, WarDrift, WDG Wars, WarDriveGo, Biscuit and Wireshark publish.

## The LGPL part

The Arduino core is LGPL 2.1 and is linked into the 3.5" handheld's image and each node's. Its text is in `licenses/`, and a zip of the image's
compiled parts goes beside each release so that it can be linked again with a changed core. The same zip holds
the source of the core and of its libraries as they were built, in `arduino-source/`. Lookout's 3.5" handheld
builds the core's SD library with one file changed (a block the card rejects is sent again); the changed file says
so at its top and the script that makes the change is in the zip.
