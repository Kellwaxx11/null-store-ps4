# Host checks (macOS / Linux): the torrent engine, the download queue, the
# service protocol, the installer adapter and the store's state, built with the
# host compiler under ASan/UBSan. Included by the Makefile.
build/test_worker_entry: tests/test_worker_entry.cpp src/worker_entry.cpp src/worker_entry.h src/worker_launch_attempt.h
	@mkdir -p build
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -idirafter $(TOOLCHAIN)/include $< -o $@
.PHONY: test-worker-entry
test: test-worker-entry
test-worker-entry: build/test_worker_entry
	./build/test_worker_entry

build/test_network_ps4: tests/test_network_ps4.cpp src/network_ps4.cpp src/network_ps4.h build/trusted_roots.h
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -idirafter $(TOOLCHAIN)/include $< -lpthread -o $@
.PHONY: test-network
test: test-network
test-network: build/test_network_ps4
	./build/test_network_ps4
build/test_sony_art: tests/test_sony_art.cpp src/sony_art.h src/json_lite.h
	@mkdir -p build
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -Isrc $< -o $@
.PHONY: test-sony-art
test: test-sony-art
test-sony-art: build/test_sony_art
	./build/test_sony_art
# The torrent engine as a host library: one object per module, built under ASan/UBSan.
TORRENT_HOST_FLAGS := -D_DEFAULT_SOURCE -DPORTAL_HOST -D_POSIX_C_SOURCE=200809L -std=c11 -O1 -g -fsanitize=address,undefined
TORRENT_HOST_OBJS := $(patsubst src/torrent/%.c,build/torrent_host/%.o,$(TORRENT_SRC_HOST))
TORRENT_HOST_DEPS := src/torrent/internal.h src/torrent.h src/torrent_magnet.h src/path_info.h src/net_compat.h src/torrent/platform.h
build/torrent_host/%.o: src/torrent/%.c $(TORRENT_HOST_DEPS)
	@mkdir -p $(@D)
	$(HOST_CC) $(TORRENT_HOST_FLAGS) -c $< -o $@
build/libtorrent_host.a: $(TORRENT_HOST_OBJS)
	rm -f $@
	$(HOST_AR) rcs $@ $^
build/torrent_driver: tests/torrent_driver.c build/libtorrent_host.a
	$(HOST_CC) -D_DEFAULT_SOURCE -std=c11 -O1 -g -fsanitize=address,undefined $^ -lpthread -o $@
build/test_torrent_unit: tests/test_torrent_unit.c build/libtorrent_host.a $(TORRENT_HOST_DEPS)
	$(HOST_CC) -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -std=c11 -O1 -g -fsanitize=address,undefined $< build/libtorrent_host.a -lpthread -o $@
# The socket test compiles net.c itself so that it can substitute connect().
build/test_torrent_socket: tests/test_torrent_socket.c src/torrent/net.c build/libtorrent_host.a $(TORRENT_HOST_DEPS)
	$(HOST_CC) -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -std=c11 -O1 -g -fsanitize=address,undefined $< build/libtorrent_host.a -lpthread -o $@
build/test_download_manager: tests/test_download_manager.cpp src/download_manager.cpp src/download_manager.h src/download_model.h src/queue_store.h build/libtorrent_host.a
	$(HOST_CXX) -DPORTAL_HOST -std=c++17 -O1 -g -fsanitize=address,undefined tests/test_download_manager.cpp src/download_manager.cpp src/debrid.cpp build/libtorrent_host.a -lpthread -o $@
build/queue_driver: tests/queue_driver.cpp src/download_manager.cpp src/download_manager.h src/queue_store.h build/libtorrent_host.a
	$(HOST_CXX) -DPORTAL_HOST -std=c++17 -O1 -g -fsanitize=address,undefined tests/queue_driver.cpp src/download_manager.cpp src/debrid.cpp build/libtorrent_host.a -lpthread -o $@
build/test_installer: tests/test_installer.cpp src/installer.cpp src/installer.h src/queue_store.h src/path_info.h src/install_log.h src/bgft_abi.h
	$(HOST_CXX) -DPORTAL_HOST -std=c++17 -O1 -g -fsanitize=address,undefined tests/test_installer.cpp src/installer.cpp -lpthread -o $@
build/test_install_cleanup: tests/test_install_cleanup.cpp src/install_cleanup.h src/download_paths.h src/path_info.h
	$(HOST_CXX) -DPORTAL_HOST -std=c++17 -O1 -g -fsanitize=address,undefined $< -o $@
test: build/controller-driver build/test_service_permissions build/test_sources build/test_sources_server build/test_qr build/torrent_driver build/test_torrent_unit build/test_torrent_socket build/test_download_manager build/queue_driver build/test_installer build/test_install_cleanup build/portal-service-host build/service-client-driver build/test_catalog
	$(PYTHON) -m unittest discover -s tests -v
	./build/test_service_permissions
	./build/test_sources
	./build/test_sources_server
	./build/test_qr
	./build/test_torrent_unit
	./build/test_torrent_socket
	./build/test_download_manager
	./build/test_installer
	./build/test_install_cleanup
	./build/test_catalog
build/portal-service-host: src/service_main.cpp src/service_server.cpp src/service_protocol.cpp src/download_manager.cpp src/providers.h src/catalog.h src/download_model.h src/service_protocol.h src/service_server.h src/download_manager.h src/queue_store.h build/libtorrent_host.a
	$(HOST_CXX) -DPORTAL_HOST -std=c++17 -O1 -g -fsanitize=address,undefined src/service_main.cpp src/service_server.cpp src/service_protocol.cpp src/download_manager.cpp src/debrid.cpp build/libtorrent_host.a -lpthread -o $@
build/service-client-driver: tests/service_client_driver.cpp src/service_client.cpp src/service_client.h src/service_protocol.cpp src/service_protocol.h
	$(HOST_CXX) -DPORTAL_HOST -std=c++17 -O1 -g -fsanitize=address,undefined tests/service_client_driver.cpp src/service_client.cpp src/service_protocol.cpp -lpthread -o $@
build/test_sources: tests/test_sources.cpp src/sources.h src/source_model.h
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined $< -o $@
build/test_sources_server: tests/test_sources_server.cpp src/sources_server.cpp src/sources.h
	$(HOST_CXX) -DPORTAL_HOST -std=c++17 -O1 -g -fsanitize=address,undefined $< src/sources_server.cpp -lpthread -o $@
build/test_qr: tests/test_qr.cpp src/qr.h src/qrcodegen.c
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined $< src/qrcodegen.c -o $@
build/test_service_permissions: tests/test_service_permissions.cpp src/service_start_ps4.cpp src/service_protocol.cpp src/service_files.h src/service_setup_log.h src/path_info.h
	$(HOST_CXX) -DPORTAL_HOST -std=c++17 -O1 -g -fsanitize=address,undefined -idirafter $(TOOLCHAIN)/include tests/test_service_permissions.cpp src/service_protocol.cpp -lpthread -o $@
build/controller-driver: tests/controller_driver.cpp src/download_controller.cpp src/download_controller.h src/service_client.cpp src/download_manager.cpp src/service_protocol.cpp src/queue_store.h src/catalog.h src/providers.h build/libtorrent_host.a
	$(HOST_CXX) -DPORTAL_HOST -std=c++17 -O1 -g -fsanitize=address,undefined tests/controller_driver.cpp src/download_controller.cpp src/service_client.cpp src/download_manager.cpp src/debrid.cpp src/service_protocol.cpp build/libtorrent_host.a -lpthread -o $@
build/test_provider_cache: tests/test_provider_cache.cpp src/providers.h src/queue_store.h
	$(HOST_CXX) -DPORTAL_HOST -std=c++17 -O1 -g -fsanitize=address,undefined $< -o $@
test: test-provider-cache
.PHONY: test-provider-cache
test-provider-cache: build/test_provider_cache
	./build/test_provider_cache
build/test_service_files: tests/test_service_files.cpp src/service_files.h src/path_info.h src/queue_store.h
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined $< -o $@
build/test_file_info: tests/test_file_info.c src/path_info.h
	$(HOST_CC) -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE -std=c11 -O1 -g -fsanitize=address,undefined $< -o $@
test: test-service-files
.PHONY: test-service-files
test-service-files: build/test_service_files build/test_file_info
	./build/test_service_files
	./build/test_file_info
build/test_installer_ps4: tests/test_installer_ps4.cpp src/installer_ps4.cpp src/installer.h src/bgft_abi.h src/install_log.h src/worker_package.h
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -idirafter $(TOOLCHAIN)/include $< -o $@
build/test_installer_retry: tests/test_installer_retry.cpp src/installer.cpp src/installer.h src/bgft_abi.h src/queue_store.h
	$(HOST_CXX) -DPORTAL_HOST -std=c++17 -O1 -g -fsanitize=address,undefined tests/test_installer_retry.cpp src/installer.cpp -lpthread -o $@
test: test-installer-adapter
build/test_startup_ps4: tests/test_startup_ps4.cpp src/startup_ps4.h src/install_log.h
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -idirafter $(TOOLCHAIN)/include $< -o $@
build/test_installer_progress: tests/test_installer_progress.cpp src/installer.cpp src/installer.h src/queue_store.h
	$(HOST_CXX) -DPORTAL_HOST -std=c++17 -O1 -g -fsanitize=address,undefined tests/test_installer_progress.cpp src/installer.cpp -lpthread -o $@
test-installer-adapter: build/test_installer_ps4 build/test_installer_retry build/test_startup_ps4 build/test_installer_progress
	./build/test_installer_ps4
	./build/test_installer_retry
	./build/test_startup_ps4
	./build/test_installer_progress
build/qr_test.o: src/qrcodegen.c src/qrcodegen.h
	$(HOST_CC) -std=c11 -O1 -g -fsanitize=address,undefined -c $< -o $@
build/test_catalog: tests/test_catalog.cpp src/ui/StoreState.h src/title_names.h src/ui/I18n.cpp src/ui/I18n.h src/torrent_settings.h src/torrent.h src/installer.h src/providers.h src/path_info.h build/qr_test.o
	$(HOST_CXX) -DPORTAL_HOST -std=c++17 -O1 -g -fsanitize=address,undefined -Isrc -idirafter $(TOOLCHAIN)/include $< src/ui/I18n.cpp build/qr_test.o -o $@
build/test_queue_handoff: tests/test_queue_handoff.cpp src/download_controller.cpp src/download_controller.h src/service_client.cpp src/service_client.h src/download_manager.cpp src/download_manager.h src/service_protocol.cpp src/queue_store.h build/libtorrent_host.a
	$(HOST_CXX) -DPORTAL_HOST -std=c++17 -O1 -g -fsanitize=address,undefined -idirafter $(TOOLCHAIN)/include tests/test_queue_handoff.cpp src/download_controller.cpp src/service_client.cpp src/download_manager.cpp src/debrid.cpp src/service_protocol.cpp build/libtorrent_host.a -lpthread -o $@
.PHONY: test-queue-handoff
test: test-queue-handoff
test-queue-handoff: build/test_queue_handoff build/portal-service-host
	./build/test_queue_handoff "$(CURDIR)/build/portal-service-host"
build/test_text_input: tests/test_text_input.cpp src/text_input_ps4.cpp src/text_input_ps4.h
	$(HOST_CXX) -DPORTAL_HOST -std=c++17 -O1 -g -fsanitize=address,undefined -idirafter $(TOOLCHAIN)/include $< -o $@
.PHONY: test-text-input
test: test-text-input
test-text-input: build/test_text_input
	./build/test_text_input
build/test_debrid: tests/test_debrid.cpp src/debrid.cpp src/debrid.h src/json_lite.h src/catalog.h
	@mkdir -p build
	$(HOST_CXX) -DPORTAL_HOST -std=c++17 -O1 -g -fsanitize=address,undefined -Isrc tests/test_debrid.cpp src/debrid.cpp -o $@
.PHONY: test-debrid
test: test-debrid
test-debrid: build/test_debrid
	./build/test_debrid
build/test_i18n: tests/test_i18n.cpp src/ui/I18n.cpp src/ui/I18n.h
	@mkdir -p build
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -Isrc tests/test_i18n.cpp src/ui/I18n.cpp -o $@
build/test_names_list: tests/test_names_list.cpp src/names_model.h
	@mkdir -p build
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -Isrc tests/test_names_list.cpp -o $@
.PHONY: test-names-list
test: test-names-list
test-names-list: build/test_names_list
	./build/test_names_list
build/test_update: tests/test_update.cpp src/update_model.h src/json_min.h
	@mkdir -p build
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -Isrc tests/test_update.cpp -o $@
.PHONY: test-update
test: test-update
test-update: build/test_update
	./build/test_update
.PHONY: test-i18n
test: test-i18n
test-i18n: build/test_i18n
	./build/test_i18n
build/test_archive_paths: tests/test_archive_paths.cpp src/archive_path.h
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined $< -o $@
build/test_worker_launch_records: tests/test_worker_launch_records.cpp src/worker_launch_attempt.h
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -Isrc $< -o $@
.PHONY: test-archive-paths
test: test-archive-paths
test-archive-paths: build/test_archive_paths
	./build/test_archive_paths
# The archive extractor on the host, with the vendored libarchive, zlib and xz built for it.
ARCHIVE_HOST_OBJS := $(patsubst %.c,build/host/vendor/%.o,$(ARCHIVE_C) $(ZLIB_C) $(XZ_C))
build/host/vendor/third_party/libarchive/%.o: EXTRA_CFLAGS := -DHAVE_CONFIG_H -include third_party/libarchive/src/config.h -U__FreeBSD__ -Ithird_party/libarchive/src -Ithird_party/zlib/src -Ithird_party/xz/src/liblzma/api -Ithird_party/xz/src/liblzma
build/host/vendor/third_party/xz/%.o: EXTRA_CFLAGS := -include third_party/xz/ps4_config.h -Ithird_party/xz/src/common -Ithird_party/xz/src/liblzma/common -Ithird_party/xz/src/liblzma/check -Ithird_party/xz/src/liblzma/lz -Ithird_party/xz/src/liblzma/rangecoder -Ithird_party/xz/src/liblzma/lzma -Ithird_party/xz/src/liblzma/delta -Ithird_party/xz/src/liblzma/simple -Ithird_party/xz/src/liblzma/api
build/host/vendor/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	@$(HOST_CC) -O1 -g -w $(EXTRA_CFLAGS) -c $< -o $@
build/test_archive_extractor: tests/test_archive_extractor.cpp src/archive_extractor.cpp src/archive_extractor.h src/archive_path.h src/download_paths.h src/data_root.h src/path_info.h src/install_log.h $(ARCHIVE_HOST_OBJS)
	@mkdir -p build
	$(HOST_CXX) -std=c++17 -O1 -g -w -DPORTAL_HOST -DPORTAL_DESCRIPTOR_STAT -fsanitize=address,undefined -Isrc -Ithird_party/libarchive/src tests/test_archive_extractor.cpp src/archive_extractor.cpp $(ARCHIVE_HOST_OBJS) -o $@
.PHONY: test-archive-extractor
test: test-archive-extractor
test-archive-extractor: build/test_archive_extractor
	./build/test_archive_extractor
build/test_description_wrap: tests/test_description_wrap.cpp src/graphics/Renderer.cpp src/graphics/Renderer.h src/graphics/Font.cpp src/graphics/Font.h src/graphics/Image.cpp src/core/Log.cpp src/ui/Theme.h $(WEBP_HOST_OBJS)
	@mkdir -p build
	$(HOST_CXX) -DPORTAL_HOST -DNS_HOST -std=c++17 -O1 -g -fsanitize=address,undefined -Isrc -Ithird_party -Ithird_party/libwebp $< src/graphics/Renderer.cpp src/graphics/Font.cpp src/graphics/Image.cpp src/core/Log.cpp $(WEBP_HOST_OBJS) -o $@
test: test-description-wrap
.PHONY: test-description-wrap
test-description-wrap: build/test_description_wrap
	./build/test_description_wrap
build/test_game_details: tests/test_game_details.cpp src/game_details.h src/catalog.h src/catalog_groups.h
	$(HOST_CXX) -DPORTAL_HOST -std=c++17 -O1 -g -fsanitize=address,undefined -Isrc $< -o $@
test: test-game-details
.PHONY: test-game-details
test-game-details: build/test_game_details
	./build/test_game_details

.PHONY: test-native-storage
test: test-native-storage
build/test_native_storage: tests/test_native_storage.c src/native_storage.h
	@mkdir -p build
	$(HOST_CC) -std=c11 -O1 -g -fsanitize=address,undefined $< -o $@
test-native-storage: build/test_native_storage
	./build/test_native_storage

# Worker verification after a restart (record, install state, launch gate) and the worker menu rows (pure logic).
build/test_worker_record: tests/test_worker_record.cpp src/worker_record.h src/worker_launch_gate.h src/worker_install_state.h src/worker_package.h src/json_lite.h
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -Isrc tests/test_worker_record.cpp -o $@
.PHONY: test-worker-record
test: test-worker-record
test-worker-record: build/test_worker_record
	./build/test_worker_record

build/test_worker_menu: tests/test_worker_menu.cpp src/ui/worker_menu.h src/worker_install_state.h
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -Isrc tests/test_worker_menu.cpp -o $@
.PHONY: test-worker-menu
test: test-worker-menu
test-worker-menu: build/test_worker_menu
	./build/test_worker_menu

build/test_worker_paused: tests/test_worker_paused.cpp src/worker_paused_state.h src/worker_boot_state.h src/service_client.cpp src/service_client.h src/service_protocol.cpp src/service_protocol.h
	$(HOST_CXX) -DPORTAL_HOST -std=c++17 -O1 -g -fsanitize=address,undefined -Isrc tests/test_worker_paused.cpp src/service_client.cpp src/service_protocol.cpp -lpthread -o $@
.PHONY: test-worker-paused
test: test-worker-paused
test-worker-paused: build/test_worker_paused
	./build/test_worker_paused

# Worker start decision and boot markers (pure logic), and the control commands against a live service loop.
build/test_worker_start_decision: tests/test_worker_start_decision.cpp src/worker_boot_state.h
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -Isrc tests/test_worker_start_decision.cpp -o $@
.PHONY: test-worker-start-decision
test: test-worker-start-decision
test-worker-start-decision: build/test_worker_start_decision
	./build/test_worker_start_decision

build/test_worker_control: tests/test_worker_control.cpp src/service_server.cpp src/service_server.h src/service_protocol.cpp src/service_protocol.h src/download_manager.cpp src/download_manager.h src/debrid.cpp src/worker_boot_state.h build/libtorrent_host.a
	$(HOST_CXX) -DPORTAL_HOST -std=c++17 -O1 -g -fsanitize=address,undefined -Isrc tests/test_worker_control.cpp src/service_server.cpp src/service_protocol.cpp src/download_manager.cpp src/debrid.cpp build/libtorrent_host.a -lpthread -o $@
.PHONY: test-worker-control
test: test-worker-control
test-worker-control: build/test_worker_control
	./build/test_worker_control
