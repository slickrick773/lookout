CXX ?= c++
# Keep the Clang warning gate. GCC reports warnings even for tests that deliberately
# pass short buffers. Use STRICT=1 to make warnings fatal on either compiler.
ifndef STRICT
STRICT := $(if $(findstring clang,$(shell $(CXX) --version)),1,0)
endif
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra $(if $(filter 1,$(STRICT)),-Werror)
# Skateboard: the kit, Core and its fixtures. Copied into kit/ at the commit in skateboard.pin (tools/kit_copy.py).
SKATEBOARD ?= kit
KIT = $(addprefix $(SKATEBOARD)/src/,core.cpp presentation.cpp views.cpp catalog_views.cpp canvas.cpp font5x7.cpp skateboard.cpp)
INCLUDES = -I$(SKATEBOARD)/include -Isrc
TESTS = recon sections settings upload_settings node_update_app board_update_app card_holds charge window strip detector journal spectrum direction alert_trail crew home_buttons glossary radar radar_hop scan_pace_auto air_alerts twin_watch air_followup air_kept pairing pairing_app node_comings truck_group own_watch own_clients own_rule
# The crew pad's test holds the codes as they are typed, and is not in the public copy.
ifeq ($(wildcard tests/crew_test.cpp),)
TESTS := $(filter-out crew,$(TESTS))
endif
PREVIEWS = recon settings shell release card_holds
# Nor is this drawing.
ifeq ($(wildcard previews/card_holds_preview.cpp),)
PREVIEWS := $(filter-out card_holds,$(PREVIEWS))
endif

.PHONY: test free-number-test board-clock-test pin-check logging-check journal-read previews $(addsuffix -test,$(TESTS)) $(addsuffix -preview,$(PREVIEWS))

# Built files go in build/, which git ignores.
test: public-export-test passive-start-test wifi-memory-test crew-scan-test flasher-test map-page-test upload-plan-test gpx-track-test gpx-earlier-test mount-backoff-test free-number-test board-clock-test coverage-recovery-test recording-file-test radar-bench-test vendor-index-test battery-delivery-test node-return-test pin-check logging-check watchlist-check fixture-ble-test ble-hearing-test delivery-bench-test air-wiring-test $(addsuffix -test,$(TESTS))
	@python3 -c "import numpy, cairo" 2>/dev/null || echo "NOT RUN: part of the map tools' tests. They need numpy and pycairo for python3."
	@echo "lookout: all desk tests passed"

.PHONY: air-wiring-test
air-wiring-test:
	python3 tests/air_wiring_test.py
	python3 tests/self_update_wiring_test.py

.PHONY: passive-start-test
passive-start-test:
	python3 tests/passive_start_test.py
	python3 tests/recovery_test.py

.PHONY: wifi-memory-test
wifi-memory-test:
	python3 tests/wifi_memory_test.py

.PHONY: public-export-test
public-export-test:
	@if [ -f tests/public_export_test.py ]; then python3 tests/public_export_test.py; else echo "public export test: not in this copy"; fi

.PHONY: crew-scan-test
crew-scan-test:
	@if [ -f tests/crew_scan_test.py ]; then python3 tests/crew_scan_test.py; else echo "crew scan test: not in this copy"; fi

.PHONY: map-page-test
map-page-test:
	node --test web/maps/test/maps.test.mjs

.PHONY: flasher-test
flasher-test:
	node --test web/flasher/test/flasher.test.mjs
	python3 web/flasher/test/assemble_test.py

.PHONY: radar-bench-test
radar-bench-test:
	@if [ -f tests/radar_bench_test.py ]; then python3 tests/radar_bench_test.py; else echo "radar bench test: not in this copy"; fi

.PHONY: vendor-index-test
vendor-index-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/vendor_index_test.cpp -o build/vendor-index-test
	python3 tests/vendor_index_test.py

.PHONY: ble-hearing-test
ble-hearing-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/ble_hearing_test.cpp -o build/ble-hearing-test
	./build/ble-hearing-test

.PHONY: fixture-ble-test
fixture-ble-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/fixture_ble_test.cpp -o build/fixture-ble-test
	./build/fixture-ble-test
	$(CXX) $(CXXFLAGS) $(INCLUDES) -DLOOKOUT_TRACKER_RECEIPTS=1 tests/fixture_ble_test.cpp -o build/tracker-receipt-test
	./build/tracker-receipt-test

.PHONY: delivery-bench-test
delivery-bench-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) tests/bench_delivery_test.cpp -o build/delivery-bench-test
	./build/delivery-bench-test

.PHONY: node-return-test
node-return-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) tests/node_return_test.cpp -o build/node-return-test
	./build/node-return-test

.PHONY: battery-delivery-test
battery-delivery-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) tests/battery_delivery_test.cpp -o build/battery-delivery-test
	./build/battery-delivery-test

logging-check:
	@python3 tests/logging_check.py

pin-check:
	@python3 tools/kit_copy.py

# The desk reader for journal files taken off a card.
journal-read:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tools/read_journal.cpp -o build/read-journal

$(addsuffix -test,$(TESTS)): %-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -pthread $(INCLUDES) $(KIT) tests/$*_test.cpp -o build/$*-test
	./build/$*-test

previews: $(addsuffix -preview,$(PREVIEWS))

$(addsuffix -preview,$(PREVIEWS)): %-preview:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) -Ipreviews $(KIT) previews/$*_preview.cpp -o build/$*-preview
	cd build && ./$*-preview

.PHONY: watchlist-check
watchlist-check:
	@python3 tests/watchlist_test.py

# The ride report (tools/ride_report.py) on a made-up card.
.PHONY: ride-report-check
test: ride-report-check
ride-report-check:
	@python3 tests/ride_report_test.py

# The clock reader (tools/read_clock.py) on made-up GPS lines.
.PHONY: read-clock-check
test: read-clock-check
read-clock-check:
	@python3 tests/read_clock_test.py

# The spectrum report (tools/spectrum_report.py) on a made-up sweep.
.PHONY: spectrum-report-check
test: spectrum-report-check
spectrum-report-check:
	@python3 tests/spectrum_report_test.py

.PHONY: alert-facts-test
test: alert-facts-test
alert-facts-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(KIT) tests/alert_facts_test.cpp -o build/alert-facts-test
	./build/alert-facts-test

.PHONY: drone-map-test
test: drone-map-test
drone-map-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(KIT) tests/drone_map_test.cpp -o build/drone-map-test
	./build/drone-map-test
.PHONY: drone-relay-test
test: drone-relay-test
drone-relay-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/drone_relay_test.cpp -o build/drone-relay-test
	./build/drone-relay-test
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/drone_sayer_test.cpp -o build/drone-sayer-test
	./build/drone-sayer-test
	@python3 tests/drone_wiring_test.py

.PHONY: node-productive-test
test: node-productive-test
node-productive-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/node_productive_test.cpp -o build/node-productive-test
	./build/node-productive-test

.PHONY: wardrive-feed-test
test: wardrive-feed-test
wardrive-feed-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/wardrive_feed_test.cpp -o build/wardrive-feed-test
	./build/wardrive-feed-test

.PHONY: phone-device-feed-test
test: phone-device-feed-test
phone-device-feed-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/phone_device_feed_test.cpp -o build/phone-device-feed-test
	./build/phone-device-feed-test

.PHONY: recording-file-test
recording-file-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/recording_file_test.cpp -o build/recording-file-test
	./build/recording-file-test

.PHONY: gpx-earlier-test
gpx-earlier-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/gpx_earlier_test.cpp -o build/gpx-earlier-test
	./build/gpx-earlier-test

.PHONY: upload-plan-test
upload-plan-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/upload_plan_test.cpp -o build/upload-plan-test
	./build/upload-plan-test

# WDG Wars' upload address, played on this computer (127.0.0.1 only), and the board's request to it.
.PHONY: wdgwars-mock-test
test: wdgwars-mock-test
wdgwars-mock-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/wdgwars_mock_test.cpp -o build/wdgwars-mock-test
	python3 tests/wdgwars_mock_test.py

# The card's small files through the cable (docs/CARD_OVER_USB.md): the handheld's logic, then the
# two computer-side tools and the flasher page's card step against that logic as a program with a
# folder for a card. No port is opened.
.PHONY: card-put-test
test: card-put-test
card-put-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/card_put_test.cpp -o build/card-put-test
	./build/card-put-test
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/card_put_device.cpp -o build/card-put-device
	python3 tests/card_send_test.py
	node --test web/flasher/test/card_put.test.mjs
	node --test web/flasher/test/card_step.test.mjs

# The zip WiGLE is sent, opened by Python's reader.
.PHONY: wigle-zip-test
test: wigle-zip-test
wigle-zip-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/wigle_zip_test.cpp -o build/wigle-zip-test
	python3 tests/wigle_zip_test.py

.PHONY: gpx-track-test
gpx-track-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/gpx_track_test.cpp -o build/gpx-track-test
	python3 tests/gpx_track_test.py

# The 3.5" handheld's external memory, every piece of it at once, and the source read for pieces not counted.
.PHONY: external-memory-test
test: external-memory-test
external-memory-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/external_memory_test.cpp -o build/external-memory-test
	./build/external-memory-test

.PHONY: ride-capacity-test
test: ride-capacity-test
ride-capacity-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/ride_capacity_test.cpp -o build/ride-capacity-test
	./build/ride-capacity-test

.PHONY: card-loss-test
test: card-loss-test
card-loss-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/card_loss_test.cpp -o build/card-loss-test
	./build/card-loss-test

.PHONY: node-diagnostics-test
test: node-diagnostics-test
node-diagnostics-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/node_diagnostics_test.cpp -o build/node-diagnostics-test
	./build/node-diagnostics-test

.PHONY: node-update-plan-test node-image-check
test: node-update-plan-test node-image-check
node-update-plan-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/node_update_plan_test.cpp -o build/node-update-plan-test
	./build/node-update-plan-test
# The signing tool (tools/node_image.py) on a made-up image and a key made for the test.
node-image-check:
	@python3 tests/node_image_test.py

# The card pack (tools/card_pack.py) on made-up images and a key made for the test, with folders under build/ for cards.
.PHONY: card-pack-check
test: card-pack-check
card-pack-check:
	@python3 tests/card_pack_test.py

# Node images in the handheld's own flash: the reader (src/node_pack.h) from a buffer, then the tool
# (tools/node_pack.py) on made-up images, its pack read back by that reader.
.PHONY: node-pack-test
test: node-pack-test
node-pack-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/node_pack_test.cpp -o build/node-pack-test
	./build/node-pack-test
	@python3 tests/node_pack_test.py

.PHONY: classic-seek-test
test: classic-seek-test
classic-seek-test:
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/classic_seek_test.cpp -o build/classic-seek-test
	./build/classic-seek-test
.PHONY: node-greeting-test
test: node-greeting-test
node-greeting-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/node_greeting_test.cpp -o build/node-greeting-test
	./build/node-greeting-test
.PHONY: classic-waiting-test
test: classic-waiting-test
classic-waiting-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/classic_waiting_test.cpp -o build/classic-waiting-test
	./build/classic-waiting-test

.PHONY: node-roles-test
test: node-roles-test
node-roles-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/node_roles_test.cpp -o build/node-roles-test
	./build/node-roles-test

.PHONY: manager-map-test
test: manager-map-test
manager-map-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(KIT) tests/manager_map_test.cpp -o build/manager-map-test
	./build/manager-map-test
	python3 tests/make_squares_test.py
	python3 tests/render_squares_test.py
# The same map on a board with no room for whole squares (src/map_picture.h). zlib stands in for the chip's own inflater.
.PHONY: map-picture-test
test: map-picture-test
map-picture-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -pthread $(INCLUDES) $(KIT) tests/map_picture_test.cpp -lz -o build/map-picture-test
	./build/map-picture-test
# Plate readers as mapped where the card is another task's (src/map_cameras.h): the list read there, a part of
# the map at a time, and drawn here.
.PHONY: map-cameras-test
test: map-cameras-test
map-cameras-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -pthread $(INCLUDES) $(KIT) tests/map_cameras_test.cpp -o build/map-cameras-test
	./build/map-cameras-test
# Plate readers as mapped, marked on that map (src/manager_cameras.h): the card's list read a block at a time, one
# written over at random, a card pulled, and the marks.
.PHONY: manager-cameras-test
test: manager-cameras-test
manager-cameras-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(KIT) tests/manager_cameras_test.cpp -o build/manager-cameras-test
	./build/manager-cameras-test
# Passing a mapped plate reader or city camera (src/reader_ahead.h) and its bar (src/mapped_bar.h): when, once, and behind anything heard.
.PHONY: reader-ahead-test
test: reader-ahead-test
reader-ahead-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(KIT) tests/reader_ahead_test.cpp -o build/reader-ahead-test
	./build/reader-ahead-test
# The handheld's own part of it and of its maps, as it is written, over files in memory for a card. The chip's unpacking header is an
# empty one here: the test has a stand-in for what it holds. What holds the makers' names and what reads a saved drive are cut out of
# main.cpp as they stand there, each from its own first line to the line that begins what comes after it.
.PHONY: handheld-maps-test
test: handheld-maps-test
handheld-maps-test:
	@mkdir -p build/handheld-sdk && : > build/handheld-sdk/miniz.h
	sed -n '/^namespace vendorLookup {$$/,/^\/\/ FILES: /p' firmware/ws_c5_35/src/main.cpp > build/handheld-sdk/makers_names.h
	sed -n '/^namespace drivefacts {$$/,/^static void task(void\*) {$$/p' firmware/ws_c5_35/src/main.cpp | sed '$$d' > build/handheld-sdk/saved_drive.h
	$(CXX) $(CXXFLAGS) $(INCLUDES) -Ibuild/handheld-sdk $(KIT) tests/handheld_maps_test.cpp -o build/handheld-maps-test
	./build/handheld-maps-test

.PHONY: manager-watch-test
test: manager-watch-test
manager-watch-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_watch_test.cpp -o build/manager-watch-test
	./build/manager-watch-test
.PHONY: manager-deal-test
test: manager-deal-test
manager-deal-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_deal_test.cpp -o build/manager-deal-test
	./build/manager-deal-test
.PHONY: manager-roster-test
test: manager-roster-test
manager-roster-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_roster_test.cpp -o build/manager-roster-test
	./build/manager-roster-test
.PHONY: manager-record-test
test: manager-record-test
manager-record-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_record_test.cpp -o build/manager-record-test
	./build/manager-record-test

.PHONY: manager-update-test
test: manager-update-test
manager-update-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_update_test.cpp -o build/manager-update-test
	./build/manager-update-test
# The 4.3" board's own update (src/manager_ota.h): the build stamp, a description, the card's files checked in
# order, one update from the check to the restart, and an image on trial. No card and no flash.
.PHONY: manager-ota-test
test: manager-ota-test
manager-ota-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_ota_test.cpp -o build/manager-ota-test
	./build/manager-ota-test
# The same update fetched from the release page (src/manager_ota_fetch.h): where the two files are, what is asked,
# an answer's first lines, and which answers that send the board elsewhere are followed. No network: made-up answers.
.PHONY: manager-ota-fetch-test
test: manager-ota-fetch-test
manager-ota-fetch-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_ota_fetch_test.cpp -o build/manager-ota-fetch-test
	./build/manager-ota-fetch-test
# The board's signing tool (tools/board_image.py) on a made-up image and keys made for the test and thrown away; and
# what it writes checked by src/manager_ota.h itself, built once for each key header (tests/board_image_device.cpp).
.PHONY: board-image-check
test: board-image-check
board-image-check:
	@mkdir -p build
	@python3 tests/board_image_test.py
# The handheld's DRIVE with a map on its card, over a made-up one: build/handheld-map/*.ppm.
ifneq ($(wildcard previews/handheld_map_preview.cpp),)
.PHONY: handheld-map-preview
handheld-map-preview:
	@mkdir -p build/handheld-map
	$(CXX) $(CXXFLAGS) $(INCLUDES) -Ipreviews $(KIT) previews/handheld_map_preview.cpp -o build/handheld-map-preview
	cd build/handheld-map && ../handheld-map-preview
.PHONY: map-legend
# The guide's picture of the marks. Needs ffmpeg.
map-legend:
	@mkdir -p build/handheld-map
	$(CXX) $(CXXFLAGS) $(INCLUDES) -Ipreviews $(KIT) previews/map_legend_preview.cpp -o build/map-legend
	cd build/handheld-map && ../map-legend
	ffmpeg -loglevel error -y -i build/handheld-map/map-legend.ppm -map_metadata -1 -fflags +bitexact docs/map-legend.png
endif
# PAIRING on both screens, from made-up digits: build/pairing-renders/*.ppm.
ifneq ($(wildcard previews/pairing_preview.cpp),)
.PHONY: pairing-preview
pairing-preview:
	@mkdir -p build/pairing-renders
	$(CXX) $(CXXFLAGS) $(INCLUDES) -Ipreviews $(KIT) previews/pairing_preview.cpp -o build/pairing-preview
	cd build/pairing-renders && ../pairing-preview
endif
# An alert's DETAILS with what it says of earlier drives, at the three sizes: build/met-before-renders/*.ppm.
ifneq ($(wildcard previews/met_before_preview.cpp),)
.PHONY: met-before-preview
met-before-preview:
	@mkdir -p build/met-before-renders
	$(CXX) $(CXXFLAGS) $(INCLUDES) -Ipreviews $(KIT) previews/met_before_preview.cpp -o build/met-before-preview
	cd build/met-before-renders && ../met-before-preview
endif
# BOARD UPDATE at 800 by 480 as the application shows it, from made-up builds: build/board-update-renders/*.ppm.
ifneq ($(wildcard previews/board_update_preview.cpp),)
.PHONY: board-update-preview
board-update-preview:
	@mkdir -p build/board-update-renders
	$(CXX) $(CXXFLAGS) $(INCLUDES) -Ipreviews $(KIT) previews/board_update_preview.cpp -o build/board-update-preview
	cd build/board-update-renders && ../board-update-preview
endif
# A drive sent to the services from the 4.3" board (src/manager_upload.h): the keys file, what is due, the
# run and its marks, on a made-up card under build/manager-upload and a made-up network. Nothing is joined.
.PHONY: manager-upload-test
test: manager-upload-test
manager-upload-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_upload_test.cpp -o build/manager-upload-test
	./build/manager-upload-test
.PHONY: manager-near-test
test: manager-near-test
manager-near-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_near_test.cpp -o build/manager-near-test
	./build/manager-near-test
.PHONY: manager-drive-test
test: manager-drive-test
manager-drive-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_drive_test.cpp -o build/manager-drive-test
	./build/manager-drive-test
# What stands at the board's place on the map: an arrow while it goes, a dot while it stands (src/way_heading.h).
.PHONY: way-heading-test
test: way-heading-test
way-heading-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/way_heading_test.cpp -o build/way-heading-test
	./build/way-heading-test
.PHONY: ble-follow-test board43-wiring-test
test: ble-follow-test board43-wiring-test
ble-follow-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(KIT) tests/ble_follow_test.cpp -o build/ble-follow-test
	./build/ble-follow-test
board43-wiring-test:
	@python3 tests/board43_wiring_test.py
.PHONY: driven-way-test
test: driven-way-test
driven-way-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/driven_way_test.cpp -o build/driven-way-test
	./build/driven-way-test
.PHONY: saved-card-test
test: saved-card-test
saved-card-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -pthread $(INCLUDES) $(KIT) tests/saved_card_test.cpp -o build/saved-card-test
	./build/saved-card-test
	python3 tests/saved_card_wiring_test.py
.PHONY: manager-drive-report-test
test: manager-drive-report-test
manager-drive-report-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -pthread $(INCLUDES) $(KIT) tests/manager_drive_report_test.cpp -o build/manager-drive-report-test
	./build/manager-drive-report-test
.PHONY: manager-pace-test
test: manager-pace-test
manager-pace-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_pace_test.cpp -o build/manager-pace-test
	./build/manager-pace-test
.PHONY: manager-holds-test
test: manager-holds-test
manager-holds-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_holds_test.cpp -o build/manager-holds-test
	./build/manager-holds-test
.PHONY: manager-mount-test
test: manager-mount-test
manager-mount-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -pthread $(INCLUDES) tests/manager_mount_test.cpp -o build/manager-mount-test
	./build/manager-mount-test
.PHONY: manager-matches-test
test: manager-matches-test
manager-matches-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_matches_test.cpp -o build/manager-matches-test
	./build/manager-matches-test
.PHONY: manager-names-test
test: manager-names-test
manager-names-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_names_test.cpp -o build/manager-names-test
	./build/manager-names-test
.PHONY: manager-sound-test
test: manager-sound-test
manager-sound-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_sound_test.cpp -o build/manager-sound-test
	./build/manager-sound-test
.PHONY: manager-keep-test
test: manager-keep-test
manager-keep-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_keep_test.cpp -o build/manager-keep-test
	./build/manager-keep-test
.PHONY: manager-clients-test
test: manager-clients-test
manager-clients-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_clients_test.cpp -o build/manager-clients-test
	./build/manager-clients-test
# CAPTURE on a manager: a capture written to a made-up card under build/manager-capture and read back; then
# Lookout's own CAPTURE page and REC CAPTURE setting over it, at the board's size.
.PHONY: manager-capture-test
test: manager-capture-test
manager-capture-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_capture_test.cpp -o build/manager-capture-test
	./build/manager-capture-test
	$(CXX) $(CXXFLAGS) -pthread $(INCLUDES) $(KIT) tests/manager_capture_app_test.cpp -o build/manager-capture-app-test
	./build/manager-capture-app-test
# A manager's track, what its drive came to and its POI; then its card laid out as a handheld's, the files
# beside a drive and a saved drive read back. The second writes a made-up card under build/manager-card.
.PHONY: manager-track-test manager-card-test
test: manager-track-test manager-card-test
manager-track-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_track_test.cpp -o build/manager-track-test
	./build/manager-track-test
manager-card-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_card_test.cpp -o build/manager-card-test
	./build/manager-card-test
.PHONY: manager-packs-test
test: manager-packs-test
manager-packs-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(KIT) tests/manager_packs_test.cpp -o build/manager-packs-test
	./build/manager-packs-test
	python3 tests/map_pack_test.py
	python3 tests/make_map_test.py
	python3 tests/make_cameras_test.py
	python3 tests/map_helper_test.py
	python3 tests/maps_guide_test.py
# SPECTRUM on the 4.3" board from sixteen energy readings (src/manager_spectrum.h): its arithmetic and its page.
.PHONY: manager-spectrum-test
test: manager-spectrum-test
manager-spectrum-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(KIT) tests/manager_spectrum_test.cpp -o build/manager-spectrum-test
	./build/manager-spectrum-test
# SPECTRUM's bursts of raw samples on the 4.3" board (src/manager_burst.h): the rate, the marker, the bands,
# the sweep's side of the radio's arbiter, a burst's shape and the sweep's steps on that board.
.PHONY: manager-burst-test manager-burst-preview
ifneq ($(wildcard tests/manager_burst_test.cpp),)
test: manager-burst-test
endif
manager-burst-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_burst_test.cpp -o build/manager-burst-test
	./build/manager-burst-test
# The cable's words that only that board's bench build knows (firmware/s31_43c_manager/bench). Not in the public copy.
.PHONY: bench-words-test
ifneq ($(wildcard tests/bench_words_test.cpp),)
test: bench-words-test
endif
bench-words-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) -Ifirmware/s31_43c_manager/bench tests/bench_words_test.cpp -o build/bench-words-test
	./build/bench-words-test
# The handheld's SPECTRUM page at 800 by 480 as that build shows it, from made-up air, and a handheld's own beside it: build/burst-renders/*.ppm.
ifneq ($(wildcard previews/manager_burst_preview.cpp),)
manager-burst-preview:
	@mkdir -p build/burst-renders
	$(CXX) $(CXXFLAGS) -DLOOKOUT_SPECTRUM_WIDE=800 $(INCLUDES) -Ipreviews $(KIT) previews/manager_burst_preview.cpp -o build/manager-burst-preview
	cd build/burst-renders && ../manager-burst-preview
endif
# SPECTRUM's page on a board wider than a handheld (src/spectrum_page.h), its picture 800 across.
.PHONY: spectrum-wide-test
test: spectrum-wide-test
spectrum-wide-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -DLOOKOUT_SPECTRUM_WIDE=800 $(INCLUDES) $(KIT) tests/spectrum_wide_test.cpp -o build/spectrum-wide-test
	./build/spectrum-wide-test
.PHONY: manager-logs-test
test: manager-logs-test
manager-logs-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_logs_test.cpp -o build/manager-logs-test
	./build/manager-logs-test
	python3 tests/manager_logs_report_test.py
.PHONY: manager-feed-test
test: manager-feed-test
manager-feed-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(KIT) tests/manager_feed_test.cpp -o build/manager-feed-test
	./build/manager-feed-test
# That board's own Wi-Fi scan while it holds no node (src/manager_solo.h).
.PHONY: manager-solo-test
test: manager-solo-test
manager-solo-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(KIT) tests/manager_solo_test.cpp -o build/manager-solo-test
	./build/manager-solo-test
# RADAR on a board with many ears: a mark lies by the radio that hears the thing loudest.
# A handheld's sweep handed to that board (src/hand_over.h).
.PHONY: hand-over-test
test: hand-over-test
hand-over-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(KIT) tests/hand_over_test.cpp -o build/hand-over-test
	./build/hand-over-test
.PHONY: manager-radar-test
test: manager-radar-test
manager-radar-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(KIT) tests/manager_radar_test.cpp -o build/manager-radar-test
	./build/manager-radar-test
.PHONY: manager-phone-test
test: manager-phone-test
manager-phone-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(KIT) tests/manager_phone_test.cpp -o build/manager-phone-test
	./build/manager-phone-test
.PHONY: manager-page-test
test: manager-page-test
manager-page-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(KIT) tests/manager_page_test.cpp -o build/manager-page-test
	./build/manager-page-test

.PHONY: position-say-test
test: position-say-test
position-say-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/position_say_test.cpp -o build/position-say-test
	./build/position-say-test

# A manager's alerts said on to the handhelds beside it: the sender's repeats and the listener telling each once
# with half the frames lost (src/told_alerts.h), then the same through two boards' pages.
.PHONY: skimmer-test told-alerts-test told-app-test
test: skimmer-test told-alerts-test told-app-test
skimmer-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/skimmer_test.cpp -o build/skimmer-test
	./build/skimmer-test

told-alerts-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/told_alerts_test.cpp -o build/told-alerts-test
	./build/told-alerts-test
told-app-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -pthread $(INCLUDES) $(KIT) tests/told_app_test.cpp -o build/told-app-test
	./build/told-app-test

# Alerts on the board that manages the nodes, as the handheld has them (src/manager_alerts.h): told again, the
# holder's own devices kept, a tag's places, a notice lighting the screen, a drone's own words. Then that the
# board's firmware is wired to it, read from its source.
.PHONY: manager-alerts-test
test: manager-alerts-test
manager-alerts-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -pthread $(INCLUDES) -I$(SKATEBOARD)/platform $(KIT) tests/manager_alerts_test.cpp -o build/manager-alerts-test
	./build/manager-alerts-test
	python3 tests/manager_alerts_wiring_test.py

.PHONY: node-rotation-test
test: node-rotation-test
node-rotation-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/node_rotation_test.cpp -o build/node-rotation-test
	./build/node-rotation-test

.PHONY: node-board-choice-test
test: node-board-choice-test
node-board-choice-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/node_board_choice_test.cpp -o build/node-board-choice-test
	./build/node-board-choice-test

.PHONY: node-kept-handheld-test
test: node-kept-handheld-test
node-kept-handheld-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/node_kept_handheld_test.cpp -o build/node-kept-handheld-test
	./build/node-kept-handheld-test

.PHONY: node-scan-plan-test
test: node-scan-plan-test
node-scan-plan-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/node_scan_plan_test.cpp -o build/node-scan-plan-test
	./build/node-scan-plan-test

.PHONY: node-record-test
test: node-record-test
node-record-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/node_record_test.cpp -o build/node-record-test
	./build/node-record-test

.PHONY: client-record-test
test: client-record-test
client-record-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/client_record_test.cpp -o build/client-record-test
	./build/client-record-test

.PHONY: node-led-test
test: node-led-test
node-led-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/node_led_test.cpp -o build/node-led-test
	./build/node-led-test

.PHONY: node-screen-test
test: node-screen-test
node-screen-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/node_screen_test.cpp -o build/node-screen-test
	./build/node-screen-test

.PHONY: channel-activity-test
test: channel-activity-test
channel-activity-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/channel_activity_test.cpp -o build/channel-activity-test
	./build/channel-activity-test

.PHONY: node-channel-record-test
test: node-channel-record-test
node-channel-record-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/node_channel_record_test.cpp -o build/node-channel-record-test
	./build/node-channel-record-test

.PHONY: pcap-capture-test
test: pcap-capture-test
pcap-capture-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/pcap_capture_test.cpp -o build/pcap-capture-test
	./build/pcap-capture-test

.PHONY: mount-backoff-test
free-number-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/free_number_test.cpp -o build/free-number-test
	./build/free-number-test

board-clock-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/board_clock_test.cpp -o build/board-clock-test
	./build/board-clock-test

mount-backoff-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/mount_backoff_test.cpp -o build/mount-backoff-test
	./build/mount-backoff-test

.PHONY: journal-pull-test
test: journal-pull-test
journal-pull-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/journal_pull_test.cpp -o build/journal-pull-test
	./build/journal-pull-test

.PHONY: card-question-test
test: card-question-test
card-question-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/card_question_test.cpp -o build/card-question-test
	./build/card-question-test

.PHONY: coverage-recovery-test
coverage-recovery-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/coverage_recovery_test.cpp -o build/coverage-recovery-test
	./build/coverage-recovery-test

.PHONY: finder-test
test: finder-test
finder-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/finder_test.cpp -o build/finder-test
	./build/finder-test

# Who has a managing board's own radio (src/own_radio.h): the meeting channel, a sweep's turns, FIND's hold.
.PHONY: own-radio-test
test: own-radio-test
own-radio-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/own_radio_test.cpp -o build/own-radio-test
	./build/own-radio-test

# A node lent to a managing board to sit on a channel for it (src/manager_lend.h, src/node_lend.h), each word
# between them as its frame. The frames are Skateboard's (Lend, Lent, Readings).
.PHONY: manager-lend-test
test: manager-lend-test
manager-lend-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_lend_test.cpp -o build/manager-lend-test
	./build/manager-lend-test

# FIND through a lent node: what is asked at each pass and what the page says (src/manager_lend_follow.h), the
# dealing with a node lent out (src/manager_deal.h), and a node that cannot after all (src/node_lend.h).
.PHONY: manager-lend-follow-test
test: manager-lend-follow-test
manager-lend-follow-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_lend_follow_test.cpp -o build/manager-lend-follow-test
	./build/manager-lend-follow-test

.PHONY: manager-row-pace-test
test: manager-row-pace-test
manager-row-pace-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/manager_row_pace_test.cpp -o build/manager-row-pace-test
	./build/manager-row-pace-test

# Which things were told on earlier drives (src/met_before.h), and what an alert's DETAILS says of it.
.PHONY: met-before-test
test: met-before-test
met-before-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(KIT) tests/met_before_test.cpp -o build/met-before-test
	./build/met-before-test
	python3 tests/met_before_wiring_test.py
# The 4.3" board's own part of it, as it is written, over a folder for a card. The SDK's headers are empty ones here: the test has
# stand-ins for what they hold.
ifneq ($(wildcard firmware/s31_43c_manager/main/manager_met_run.h),)
.PHONY: met-before-board-test
test: met-before-board-test
met-before-board-test:
	@mkdir -p build/met-board-sdk/freertos
	@for name in esp_heap_caps freertos/FreeRTOS freertos/semphr; do : > build/met-board-sdk/$$name.h; done
	$(CXX) $(CXXFLAGS) $(INCLUDES) -Ibuild/met-board-sdk -Ifirmware/s31_43c_manager/main tests/met_before_board_test.cpp -o build/met-before-board-test
	./build/met-before-board-test
endif

# What a saved drive came to (src/drive_summary.h), and the same reader on a computer.
.PHONY: drive-summary-test read-drive
test: drive-summary-test
drive-summary-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/drive_summary_test.cpp -o build/drive-summary-test
	./build/drive-summary-test
read-drive:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tools/read_drive.cpp -o build/read-drive

# The handheld's own count of what SEND ALL would send, taken word for word from its firmware and run at the
# desk: it fails if that count returns nothing for drives that are due.
.PHONY: handheld-send-all-check
test: handheld-send-all-check
handheld-send-all-check:
	@mkdir -p build
	python3 tests/handheld_send_all_check.py

# Pairing by cable: tools/pair.py against the boards' own logic (src/pairing.h), several made-up boards at once.
.PHONY: pair-tool-test
test: pair-tool-test
pair-tool-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/pairing_device.cpp -o build/pairing-device
	python3 tests/pair_test.py
	node --test web/flasher/test/pair_step.test.mjs

# The rate the handheld charges its battery at, and SETTINGS' BATTERY row (src/battery_size.h), with the board's own part.
.PHONY: battery-size-test
test: battery-size-test
battery-size-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(KIT) tests/battery_size_test.cpp -o build/battery-size-test
	./build/battery-size-test
	python3 tests/battery_charge_wiring_test.py
