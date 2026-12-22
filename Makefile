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
TESTS = recon sections settings upload_settings node_update_app charge window strip detector journal spectrum direction alert_trail crew home_buttons glossary radar radar_hop scan_pace_auto air_alerts air_followup
# The crew pad's test holds the codes as they are typed, and is not in the public copy.
ifeq ($(wildcard tests/crew_test.cpp),)
TESTS := $(filter-out crew,$(TESTS))
endif
PREVIEWS = recon settings shell release

.PHONY: test free-number-test board-clock-test pin-check logging-check journal-read previews $(addsuffix -test,$(TESTS)) $(addsuffix -preview,$(PREVIEWS))

# Built files go in build/, which git ignores.
test: passive-start-test wifi-memory-test crew-scan-test flasher-test upload-plan-test gpx-track-test gpx-earlier-test mount-backoff-test free-number-test board-clock-test coverage-recovery-test recording-file-test radar-bench-test vendor-index-test battery-delivery-test node-return-test pin-check logging-check watchlist-check fixture-ble-test ble-hearing-test delivery-bench-test air-wiring-test $(addsuffix -test,$(TESTS))
	@echo "lookout: all desk tests passed"

.PHONY: air-wiring-test
air-wiring-test:
	python3 tests/air_wiring_test.py

.PHONY: passive-start-test
passive-start-test:
	python3 tests/passive_start_test.py
	python3 tests/recovery_test.py

.PHONY: wifi-memory-test
wifi-memory-test:
	python3 tests/wifi_memory_test.py

.PHONY: crew-scan-test
crew-scan-test:
	@if [ -f tests/crew_scan_test.py ]; then python3 tests/crew_scan_test.py; else echo "crew scan test: not in this copy"; fi

.PHONY: flasher-test
flasher-test:
	node --test web/flasher/test/flasher.test.mjs
	python3 web/flasher/test/assemble_test.py

.PHONY: radar-bench-test
radar-bench-test:
	python3 tests/radar_bench_test.py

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

.PHONY: node-roles-test
test: node-roles-test
node-roles-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/node_roles_test.cpp -o build/node-roles-test
	./build/node-roles-test

.PHONY: node-rotation-test
test: node-rotation-test
node-rotation-test:
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) tests/node_rotation_test.cpp -o build/node-rotation-test
	./build/node-rotation-test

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
