# Changelog

All notable changes to NULL_store. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## [Unreleased]

## [1.2.0] - 2026-12-31

### Added
- Download options: R3 in Downloads opens a menu for the highlighted download. It can verify the files or change
  between direct torrent and a Debrid service, and keeps the data that is already on the console.
- Verify files reads the files of a finished download again and downloads only missing or damaged parts. It runs only
  when asked. Stopping it before damage is found leaves the download ready to install.
- When the Debrid service of a download is turned off, has no key or fails, Cross asks whether to continue as a direct
  torrent.
- Seeding by hand: Cross on a finished torrent starts or stops sharing it, in the store or in the BG worker. It
  continues after a restart until stopped. A damaged piece is never sent to other people.
- Download method setting: direct torrent, always through a Debrid service, or ask each time. Each download keeps the
  method it was started with.
- The BG worker menu can update or repair an installed worker and start it afterwards. The store waits for the old
  worker to stop before it installs the new one.
- After the console cancels an installation (`0x80990019`), Triangle and "New installation" check the package again
  and register it as a new installation.
- A damaged download queue is recovered from its last good copy or from the readable entries. Recovered downloads
  start paused, and the original files are kept in a `queue-recovery-` folder.
- The number of active downloads is a setting from 1 to 99 (default 2) in Settings > Torrent client: Cross jumps
  to the next preset, D-pad Left/Right steps by one. Lowering it sends the extra running downloads back to the
  queue, keeping their files and place. The Downloads header shows the current limit.
- Torrent client settings screen (Settings > Torrent client, or OPTIONS on the Downloads tab): upload on/off,
  seeding after the download (until a ratio or for a time), download and upload speed limits, peer connection
  limit, DHT, port forwarding and encryption.
- Stalled torrents no longer fail. When no peer is found, or peers send no data, for too long, the torrent goes
  to the back of the queue and the next one starts. Both waits are settable (defaults 10 and 30 minutes).
- Port forwarding of the listening port with NAT-PMP or UPnP.
- Message stream encryption (MSE) in the torrent engine.
- An Ubuntu 24.04 toolbox/distrobox that matches CI (`make box-setup`, `box-test`, `box-package`), and `VERSION`.

### Changed
- The BG worker no longer starts the PS4 SSL and HTTP libraries, which it does not use, and writes to disk less often.
- Downloads saved by a BG worker that is not running are shown as view only until the worker is back.
- Transfers continue while downloaded data is written to the disk, and the downloaded size updates more often. This
  applies to direct torrents and Debrid downloads, in the store and in the BG worker.
- An active download shows its size in tenths of a megabyte, also past the first gigabyte, where it could stand still for
  minutes on a slow connection.
- Torrents ask a new peer for more data sooner and hand the requests of a silent peer to another one after a second or
  two. Debrid downloads save several parts together.
- Packages from a Debrid download can be installed only when the download has finished.
- Version numbers have three parts, such as 1.2.0. The package checks fail when the store in the package has another
  version.
- Debrid downloads continue after an expired link or a temporary error of the service, can be cancelled at any point,
  and check every file against the hashes in the torrent. Only damaged parts are downloaded again.
- The torrent engine is split into modules under `src/torrent` and no longer depends on NULL_store or the Orbis SDK.
- Pieces are verified and written on a worker thread; hashing is faster and lost requests are given back sooner.
- `torrent_run` returns 2 when it gives up waiting for peers or data (files kept, retry later).

### Fixed
- Resuming a torrent first read everything it had already downloaded, which took minutes for a large game. It now checks
  a sample and connects at once. The rest is read only when that sample is damaged or a file is missing, and by
  **Verify files**.
- A torrent with one source could stand still when that source did not send a certain piece, because the same piece was
  asked for again each time. The other missing pieces are now fetched first.
- Setup guides and advertisements from the default catalogue were listed as games. They are now left out, also when a
  page of the source holds nothing else.
- The packaged BG worker could not open network connections because the console refuses `fcntl` there. DNS and HTTPS
  sockets now use the socket option for PS4, and an error names the step that failed.
- A Debrid part is written only when the range the service answers with is exactly the one that was asked for.
- Pausing a Debrid download during a retry keeps the parts that have already arrived.
- A failed request no longer writes its address to the network log, because Debrid links work without a login.
- A download can be removed with its files while every download slot is busy.
- A BG worker that failed to start could leave the store waiting without a reason on screen. The step that failed is
  now shown and written to the log.
- The BG worker could run at full speed and write to its log without a break after a network error on its listening
  sockets. It now waits before trying again.
- Closing the store or stopping the BG worker could take up to 90 seconds while a page was being read. The request now
  ends at once.
- Opening the BG worker's icon on the PS4 home screen closed it again at once, and doing it twice could end in a black
  screen and a restart. It now shows a notice that points to **Downloads** and closes after a few seconds.
- Running out of memory or failing to start a thread stops one transfer instead of the BG worker or the store.
- `service.log` could grow without a limit. It is now rotated at 1 MB.
- A finished download could end up paused, could not be installed and went back to the queue when resumed. It now
  stays ready to install, and downloads that an earlier version left in that state are repaired on start.
- A Debrid download with every byte on the console contacted the service again when resumed, and failed if the service
  refused. It now counts as finished and can be installed, without the service and without a check.
- A download could not start when the source site was busy for a moment, and the message blamed the internet
  connection. The store now asks the site again for up to 30 seconds. It also reads a game page and its torrent file
  once instead of twice when the download is started from the details.
- The store could freeze for seconds during a transfer because it read a settings file while the disk was busy.
- Cross on a finished download could do nothing visible. The row now shows whether it is seeded, with peers, uploaded
  data and speed, and a message says why it cannot be seeded or that the BG worker needs an update.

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
