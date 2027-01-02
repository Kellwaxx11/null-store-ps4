<div align="center">
  <img src="screenshots/nullstore-logo.png" width="160" alt="NULL_store logo">
  <h1>NULL_store</h1>
  <p><strong>PS4 homebrew game catalogue and BitTorrent download manager for HEN-enabled consoles.</strong></p>
  <p>Browse game listings, queue downloads, install compatible PKG files and manage the optional background download worker.</p>
  <p>YOUR SYSTEM. YOUR RULES.</p>
  <p>
    <a href="../../releases/latest"><img alt="Download the PS4 package" src="https://img.shields.io/badge/Download-PS4%20PKG-087652?style=for-the-badge"></a>
    <a href="https://www.youtube.com/watch?v=04Qp9h_wZIk"><img alt="Watch the video" src="https://img.shields.io/badge/Watch-Video-087652?style=for-the-badge"></a>
    <a href="ROADMAP.md"><img alt="View the roadmap" src="https://img.shields.io/badge/View-Roadmap-12332A?style=for-the-badge"></a>
    <a href="TESTING.md"><img alt="Read the test guide" src="https://img.shields.io/badge/Read-Test%20guide-12332A?style=for-the-badge"></a>
  </p>
</div>

![PS4 homebrew game catalogue in NULL_store](screenshots/catalogue.png)

## Install NULL_store 1.2.0

The [release page](../../releases/latest) lists published builds. For 1.2.0, install **`NULL_store-PS4-1.2.0.pkg`** with HEN active, then open NULL_store from the PS4 home screen. The store includes the background download engine. You can start downloading with the store open or set up the optional **BG worker** in **Downloads → L3**.

## Video walkthrough

[![Watch the NULL_store video on YouTube](https://img.youtube.com/vi/04Qp9h_wZIk/hqdefault.jpg)](https://www.youtube.com/watch?v=04Qp9h_wZIk)

The video and some screenshots show earlier builds. The instructions below use the 1.2.0 menu labels.

## Browse and download a game

1. In the catalogue, highlight a game and press **X**. Press **Triangle** to search, enter a title and confirm on the keyboard. **L2 / R2** turn pages and the **touchpad** changes the sort order. **Square** saves or removes a favorite.
2. If a game has several listings, open **Select version**. Compare the source, version and size where available. Use **Up / Down** and press **X** to select one. You return to the game page with **Download** highlighted. You can still pick **Change version**.
3. Press **X** on **Download**. If the source offers several files, highlight one and press **X**. If prompted, choose **Direct torrent** or your configured Debrid provider before the store adds the transfer to the queue.
4. Once queued, **Go to downloads** opens that transfer. You can also use **L1 / R1** to reach the **Downloads** tab from the catalogue.

![Game page with a selected release, Download, screenshots and Play trailer](screenshots/game-page.jpg)

<details>
<summary>See the version picker</summary>

![Version picker with the source, version and size on separate rows for each release](screenshots/version-picker.jpg)

</details>

### Screenshots and trailers

To load official media, press **Options** in the catalogue and enable **Official artwork**. Press **Down** to reach the thumbnails, choose one with **Left / Right** and press **X** for fullscreen. **Left / Right** browse the screenshots and **Circle** returns to the game page.

Select **Play trailer** and press **X**, or press **L3** on the game page. On servers that support streaming, the player buffers a few seconds before starting and keeps fetching ahead during playback. If the connection slows, the player refills its buffer before resuming. Press **Circle** to stop playback and further requests. A server that requires a full download gets a separate loading message. If the PS4 cannot open or play a linked preview, the QR code lets you try the same link on your phone. Games without a trailer link have no trailer action.

<details>
<summary>See the fullscreen viewer and trailer loading screen</summary>

![Fullscreen game screenshot with a picture counter and controller hints](screenshots/fullscreen.jpg)

![Trailer loading indicator with the Circle shortcut to go back](screenshots/trailer-loading.jpg)

</details>

## Manage downloads

| In Downloads | Control |
| --- | --- |
| Pause or resume the highlighted transfer | **X** |
| Seed a finished torrent, or stop seeding | **X** |
| Verify the files, or change between direct torrent and Debrid | **R3** |
| Remove a transfer and choose whether to keep its files | **Square** |
| Install a package from a completed transfer | **Triangle**, select a compatible `.pkg`, then **X** |
| Open the **BG worker** menu | **L3** |

![Downloads tab with transfer progress, speed and peer counts](screenshots/downloads.png)

**If a direct torrent is waiting for seeds**, leave it running. It keeps looking for peers. When both slots are busy and another download is queued, a torrent can give up its slot after 10 minutes without peers or 30 minutes without data. It keeps its progress and retries automatically. Press **X** to pause it. For the same behavior in the background, update the BG worker from **Downloads → L3**.

**To remove a download**, press **Square** and choose whether to keep its files. **Remove and delete files** also deletes the download folder and its saved progress. The entry disappears when the queue accepts the request. If the download is active, the app waits for it to stop writing before deleting its files. If deletion fails, the entry returns with an error. Update the BG worker to **01.07** to process removals while both download slots are busy.

**A finished download stays ready to install.** Once every piece has been checked, pausing, resuming or seeding does not change that. This also applies to a Debrid download that has all its data, even if the service is no longer available.

**To verify a finished download**, highlight it, press **R3** and choose **Verify files**. Use this if an installation keeps failing. The store reads every file again, which can take a while for a large game, and downloads only missing or damaged parts. Nothing is verified unless you ask for it. Press **X** to stop. If no damage was found by then, the download is still ready to install.

**To change how a download is transferred**, highlight it, press **R3** and choose direct torrent or your Debrid service. The data already on the console is kept. If a Debrid service is turned off or its key has expired, **X** on the download also asks which method to use. To do this while the BG worker is running, update it from **Downloads → L3**.

**To seed a finished torrent**, highlight it and press **X**. Other people can then download it from you until you press **X** again. To share every torrent after it finishes, use **Settings → Torrent client**. Uploading must be turned on there. Downloads made through a Debrid service are not seeded. The row shows **Seeding** with the number of peers and the data uploaded, or the reason why it is not shared. To verify or seed in the background, update the BG worker from **Downloads → L3**.

**To change where future downloads go**, open **Options → Download location** from the catalogue. Choose a drive, open a folder and select the current folder. Existing transfers keep their original locations.

**To install a game**, download the base package first, then its updates or DLC. Archives and split packages need extracting or joining first. The PS4 reports the installation result in Notifications. On some consoles the status goes directly from **Installing** to **Installed**.

**If an installation was cancelled** and the PS4 reports `0x80990019`, open the completed download with **Triangle**. **X** retries the existing task. Check PS4 Notifications first. Only if the old task was cancelled or removed, press **Triangle → New installation** and confirm with **X**. The store checks the task and downloaded package again before asking the PS4 for a new installation.

After a power cut, open **Downloads** with the original drive connected. Recovered entries start paused. Press **X** to check the saved data and resume. If the original folder is unknown, select the same parent folder you used before in download settings and retry. The store keeps the original damaged queue files in a `queue-recovery-…` folder under its data directory. If no usable snapshot, matching records or torrent metadata survive, the store leaves the files in place and cannot rebuild the queue.

### Keep downloads running after closing the store

**On firmware 14.02 we recommend downloading with NULL_store open.** Users of earlier builds reported crashes [starting the worker](https://github.com/lastrowcritic/null-store-ps4/issues/19) and [launching a game during a background transfer](https://github.com/lastrowcritic/null-store-ps4/issues/21). Both reports remain unresolved. The menu shows this advice only when the PS4 reports firmware 14.02.

1. In **Downloads**, press **L3**. Choose **Install BG worker** and press **X** to confirm. Wait for **Installed**, then press **Circle** to close the installation window.
2. Press **L3** again and choose **Start BG worker**. Wait for the message “Running. You can close NULL_store.” Keep the PS4 awake with HEN active.
3. To return downloads to the open store, choose **Stop BG worker**. To remove the worker, choose **Uninstall BG worker** and confirm. Your queue and downloaded files are kept.

![Background downloads menu showing the actions for an installed, running worker](screenshots/background-service.png)

The BG worker has no screen of its own. Its icon on the PS4 home screen only shows a notice and does not start or stop anything. Use **Downloads → L3** instead.

After a reboot, reactivate HEN and choose **Start BG worker** again.

### Update or recover the BG worker

After a store update, you can still manage transfers with a compatible older BG worker. If the worker cannot perform a new command, the store prompts you to update. **View only** means you are looking at saved history while the store reconnects. Controls return automatically once a live queue is available.

Open **Downloads → L3**. Choose **Update and start BG worker** or **Repair and start BG worker**, then confirm with **X**. If a worker is running, the store asks it to stop and takes over the queue before requesting an in-place update. Leave the installer open until the worker starts.

| What you see | Next step |
| --- | --- |
| **Update and start BG worker** | An update is available or the store could not verify the installed version. Confirm the update and keep the installation window open until the worker starts. |
| **Repair and start BG worker** | A prior launch or update failed. Confirm the repair and wait for the worker to start. |
| **Install the BG worker to try again.** | Choose **Install BG worker**. Once installation is verified, close the window and choose **L3 → Start BG worker**. |
| **Startup failed. Update NULL_store to try again.** | Keep the store open for downloads until you have a newer worker build. Reinstalling the same build leaves the startup block in place. |
| **The PS4 is still closing the BG worker.** | Wait for shutdown to finish. If the message persists, restart the PS4, reactivate HEN and reopen the worker menu. |
| **PS4 declined an update or removal (0x8099008B)** | Keep the store open to continue downloads. If the error persists, restart the PS4, reactivate HEN and retry the update. |

These steps keep your queue and downloaded files. Leave the startup records in place so the store can detect interrupted launches.

## Catalogue sources and settings

PS4 Torrent, GameTorrent and Love Games are ready on first launch. The store opens a bundled catalogue and refreshes listings from those sites in the background. **Options → Refresh catalogue** starts a manual refresh. **Options → Catalog source** lets you filter by site, press **Square** to switch between grouped and separate listings, or scan a QR code to add a source from your phone. You can also import [sources.json from USB](SOURCES.md).

In **Settings → Download method**, choose **Direct torrent**, **Always use Debrid**, or **Ask each time**. Direct torrents download from reachable peers. To use Real-Debrid, AllDebrid, Premiumize, TorBox or Debrid-Link, choose a service in Settings and enter its API key. With **Ask each time**, the store offers direct torrent and your configured provider before adding a transfer. Each queued transfer keeps its chosen method when it resumes, until you change it in **Downloads → R3**.

The interface supports English, Brazilian Portuguese, Spanish, Turkish, French and Italian. [PS4 test guide](TESTING.md)

## Known limitations and test status

- The store groups matching listings. Titles with different names and no shared title ID can still appear separately.
- Transfers can be slow or fail when trackers are unavailable or no compatible peers can be reached.
- Package installation supports complete compatible `.pkg` files. Extract archives or join split packages first.
- The BG worker requires HEN to remain active and the console to stay awake. Rest mode and automatic startup are unsupported.
- PS4 may omit installation percentages. Check Notifications for the final system result.

Console testing has been performed on PS4 system software **13.00** with HEN active. The exact HEN/GoldHEN build was not recorded, and other firmware/HEN combinations have not been verified. Catalogue browsing, foreground transfers and in-app PKG installation have been tried on-console. In a separate console test, the bundled worker continued verifying pieces and saving progress after the store closed. Other firmware and HEN combinations still need [testing](TESTING.md).

## Frequently asked questions

### Do I need a separate download for the BG worker?

No. The main store package includes the worker. Install and start it from **Downloads → L3** if you want to close the store during a transfer.

### Can NULL_store change the language inside a game?

NULL_store uses the console language for its menus. The languages available inside a game depend on that game's release and settings. Check the listing before downloading.

## Disclaimer

NULL_store is a BitTorrent client for listings from third-party sites. This project publishes the app with its optional BG worker. It does not host, store or distribute game files through this repository or a NULL_store server.

The app saves downloads on your PS4 and may upload pieces of those files to other BitTorrent peers during a transfer. **Settings → Torrent client** turns uploading off, limits speeds and connections, and can keep sharing a finished download until an upload ratio or a time is reached. Sharing after the download is off by default. You can also start and stop it for one torrent in **Downloads**. Check your local laws and only download or share content you have permission to use.

## Source and building

The source code and host tests are available in this repository. See [BUILDING.md](BUILDING.md) for build requirements and [ROADMAP.md](ROADMAP.md) for planned improvements. NULL_store is released under [GPL-3.0](LICENSE). Third-party components retain their respective licenses.

## Contribute a change

Fixes, features, translations and console test reports are welcome. **Open pull requests against the `dev` branch.** `main` holds releases.

1. Fork the repository and create a branch from `dev`.
2. Make one focused change, with a test when it changes behaviour.
3. Run `make test`.
4. Push the branch to your fork and open a pull request with **`dev`** as the base. GitHub preselects `main`, so change it.
5. Describe what changes, how you tested it and what you could not check.

[CONTRIBUTING.md](CONTRIBUTING.md) has the exact commands and the rules for commit messages and pull request descriptions.

**Working with Claude or Codex?** [AGENTS.md](AGENTS.md) gives coding agents the project map, compatibility rules, checks and pull request steps. Claude Code and Codex load it automatically when you open this folder. Review the result yourself before you submit it.

## Thanks

Special thanks to nett00n for the faster torrent engine, the torrent client settings and the Ubuntu build toolbox in 1.2.0. [Torrent engine PR](https://github.com/lastrowcritic/null-store-ps4/pull/27)

Special thanks to Phoenixx1202 for the Piglet storefront redesign, grouped game listings, Debrid support and translations. [Storefront redesign PR](https://github.com/lastrowcritic/null-store-ps4/pull/6)

Thanks to notnameddev for phone-based catalogue setup, and to everyone who tested builds and reported issues. [Phone setup PR](https://github.com/lastrowcritic/null-store-ps4/pull/5)

Thanks to ntamas94 for magnet-link downloads, the BTDigg, BT4G, The Pirate Bay, BitSearch and Torrents-CSV sources, the Hungarian interface and the update check from the fork's releases.

Thanks to Kellwa for direct Real-Debrid PKG downloads, parallel archive downloads, the archive picker, and game descriptions and metadata in the store.

## Third-party software

Trailer playback uses [FFmpeg 8.1.3](https://ffmpeg.org/releases/ffmpeg-8.1.3.tar.xz) for H.264 video and AAC audio. The package includes the [LGPL notice](assets/licenses/FFmpeg-LGPL-2.1.txt).

The store renders with the precompiled Piglet shader binaries of the SDL2 PS4 port by cpasjuste, under the zlib license ([notice](third_party/piglet_shaders/LICENSE-SDL.txt)), and uses the public-domain [stb](third_party/stb/LICENSE) libraries for images and fonts. WebP artwork is decoded with [libwebp](third_party/libwebp/README.nullstore.txt) 1.4.0, under its [BSD license](third_party/libwebp/COPYING). Letters the store's ABeeZee font lacks (Turkish ğ, ş, İ) come from the Inter font, under the SIL Open Font License ([license](assets/LICENSE-font-fallback.txt)).

[Latest release checksums](../../releases/latest/download/SHA256SUMS.txt)
