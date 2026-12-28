# Changelog

All notable changes to NULL_store. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## [Unreleased]

### Added
- The number of active downloads is a setting from 1 to 99 (default 2) in Settings > Download Settings: Cross jumps
  to the next preset, D-pad Left/Right steps by one. Lowering it sends the extra running downloads back to the
  queue, keeping their files and place. The Downloads header shows the current limit.
- Download Settings screen (Settings > Download Settings, or OPTIONS on the Downloads tab): upload on/off,
  seeding after the download (until a ratio or for a time), download and upload speed limits, peer connection
  limit, DHT, port forwarding and encryption.
- Stalled torrents no longer fail. When no peer is found, or peers send no data, for too long, the torrent goes
  to the back of the queue and the next one starts. Both waits are settable (defaults 10 and 30 minutes).
- Port forwarding of the listening port with NAT-PMP or UPnP.
- Message stream encryption (MSE) in the torrent engine.
- An Ubuntu 24.04 toolbox/distrobox that matches CI (`make box-setup`, `box-test`, `box-package`), and `VERSION`.

### Changed
- The bundled cover thumbnail pack (70 MB) is no longer in the repository. Covers are fetched and cached on the device; `tools/restore_covers.sh` brings the pack back.
- The torrent engine is split into modules under `src/torrent` and no longer depends on NULL_store or the Orbis SDK.
- Pieces are verified and written on a worker thread; hashing is faster and lost requests are given back sooner.
- `torrent_run` returns 2 when it gives up waiting for peers or data (files kept, retry later).
- A game description keeps up to 4000 bytes, and the game page ends the last line it can show with "..." when more text
  is left out. Descriptions are never cut in the middle of a character.

### Fixed
- Long metadata descriptions from custom sources are cut to the same limit instead of being dropped.
- Encrypted incoming peers whose first byte is 0x13 are no longer mistaken for plain BitTorrent handshakes.
- The install picker lists `.rar`, `.zip` and `.7z` archives again. A file with a three-character name, such as
  `a.b`, used to stop the scan of its download folder, so none of its archives were listed.

## [1.1.0] - 2026-11-25

### Added
- Game screenshots and trailers, and a presentation of queued downloads.
- Background worker actions shown by install and runtime state; installed worker verification and recovery from
  uninstall errors.
- Support for removing the worker; the built-in catalogues, covers and phone additions are kept offline.
- Documentation of the bundled worker installation and credits for storefront and source setup contributors.

### Changed
- Sources are configurable and connected to the Piglet store; the packaged download worker is integrated.

### Fixed
- Packaged worker launch; store startup work is deferred.
- Worker startup is guarded and the store closes on display failure.
- Paging, and retrying saved torrents.

## [1.0.0] - 2026-11-17

### Added
- First public release of NULL_store.
