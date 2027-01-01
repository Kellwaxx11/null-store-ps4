# Test NULL_store on your PS4

## Known test environment

Console testing has been performed on PS4 system software **13.00** with HEN active. The exact HEN/GoldHEN build was not recorded. Other firmware and HEN combinations have not been verified. Catalogue browsing, foreground transfers, and in-app PKG installation have been tried on-console. The Background Service's transfer continuity after closing NULL_store needs further testing across console setups.

Install the latest NULL_store package with HEN active and keep the PS4 awake during transfer checks. [Latest package](../../releases/latest)

## Test checklist

| Check | What to do | What to look for |
| --- | --- | --- |
| Browse and search | Open the catalogue. Press **Triangle** to search, then **Square** to save a favorite. | Search narrows results and the saved title appears in Favorites. |
| Choose a version | Open a game with multiple versions, choose **Select version**, highlight a source and press **X**. | The game page shows your chosen release and focuses **Download**. The queue changes only after you confirm the download. |
| Try a download | Press **X** on **Download** and choose a torrent if prompted. Open **Go to downloads**. | The queue opens on the matching job. Transfer speed depends on reachable peers. |
| Real-Debrid package | Configure a Real-Debrid API key and download a torrent containing a `.pkg`. Also test `.zip`, `.rar` and `.7z` files. | A valid direct `.pkg` is queued in the PS4 system downloader and appears in **Notifications → Downloads**. Archives still download through NULL_store. If BGFT rejects the direct task, NULL_store falls back to its in-app downloader. |
| Browse screenshots | With **Official artwork** enabled, select a screenshot and press **X**. Try **Left / Right**, then **Circle**. | The screenshot fills the viewer, the counter follows your selection and **Circle** returns to the game. |
| Play a trailer | On a page with **Play trailer**, press **L3**. Try **Circle** while loading, then reopen it. | The loading indicator animates as the player buffers the start of the video. On a server with range support, playback starts while the rest streams in the background. Try a slow connection and check that the player refills its buffer before resuming. **Circle** returns to the listing. |
| Cancel a download | Highlight a job in Downloads, press **Square** and choose whether to remove its files. Repeat with another job using the other option. | Both jobs leave the list. Only the files selected for deletion are removed. |
| Resume a transfer | Start an authorized transfer long enough to pause. Pause it, close the app, reopen it, and resume. | The same job remains listed and continues from saved progress. |
| Test Background Service | In **Downloads → L3**, install the included worker, then select **Start worker**. Wait until the worker menu offers **Pause worker**, start a transfer, close NULL_store, wait, then reopen it. Keep the console awake and HEN active. | The transfer should advance while NULL_store is closed. This is the feature that needs the most additional testing across firmware/HEN versions. |
| Test worker restart rules | 1. Restart the PS4. 2. **Start worker** once. 3. **Pause worker**. 4. **Start worker** again. 5. **Stop worker**. 6. **Start worker** again. 7. Restart the PS4. 8. **Start worker** again. | Step 2 launches the worker. Step 4 resumes it, and `service-setup.log` shows no `sceLncUtilLaunchApp` call for that Start. Step 6 shows "Restart the PS4 to start the worker again." Step 8 launches the worker once more. The restart-rule check is unverified on console until these logs show it. |
| Start the worker after a restart (build with verified-build record) | 1. Restart the PS4 (do not reinstall). 2. Open **Downloads → L3** and check the rows and status line. 3. **Start worker** (must launch). 4. Wait 35 s. 5. **Pause worker**, then **Resume worker**. 6. **Stop worker**. 7. **Start worker** (must show "Restart the PS4 to start the worker again."). 8. Restart the PS4. 9. **Start worker** again without reinstalling. | Each row set matches the state (below). Step 3 launches without `sceLncUtilLaunchApp` being refused. `service-setup.log` has one `Worker launch gate: ...` line per Start. If the gate is `launch-and-check`, the log also has `Worker build verified over IPC; record written`. After step 9 the gate is `verified` (record), and a later restart keeps it that way. Unverified on console. |
| Install a PKG | Highlight a completed download with a compatible, complete PKG. Press **Triangle**, select the package, and confirm. | The status should reach **Installed**. The PS4 may omit percentages; check Notifications for the system result. |

## Known limitations

- A title can appear more than once when separate catalogue providers list the same game or release.
- The Background Service does not support downloads in rest mode or automatic startup after reboot.
- Torrent speed depends on peers that can reach you. NULL_store asks the router to forward its torrent port (NAT-PMP, then UPnP) and `torrent.log` has a `Port mapping:` line saying whether that worked. If it says no router answered, forward TCP 6881 to the console by hand. Peers that require encryption are retried with message stream encryption automatically.
- NULL_store installs compatible complete PKG files; archives and split packages need to be extracted or joined first.

## Report a problem

Include your PS4 firmware and HEN version, the steps you tried, and the exact message shown. On a fresh install, logs are in `/data/null-store/`.

| Problem | Log |
| --- | --- |
| Torrent stays on connecting or fails | `torrent.log` |
| Install update does not open the Package Installer | Unverified on console. Check the dialog text and the path `/data/pkg/NULL_store-update.pkg`. For **Open PS4 Settings**, `service-setup.log` should hold one `sceLncUtilLaunchApp begin: Settings NPXS20101` line and one `returned raw=` line. A negative return shows the manual path and nothing else; the call is never retried. Title ID NPXS20101 is from the PS Developer Wiki Title ID page. |
| Background Service cannot start | `service-setup.log` and `service.log`. Look for `boot clocks:` lines: they give wall time, clock 5 (uptime, used for the boot time), clock 4 (monotonic, for comparison), and process age. The clock 5 reading is unverified on the console. If `trusted=0`, the store refuses Start while a boot marker exists, and that refusal can persist across a reboot (the marker is not cleared). When the wall-clock delta and the uptime delta since a marker differ by more than 30 s, the log says `clock disagreement` with both deltas, and the marker counts as this boot (fail closed). This also refuses Start after a reboot whose uptime has already passed the marker's uptime. Also `worker-boot-launch.txt` and `worker-boot-exit.txt` in `/data/null-store/`, which hold the boot time, uptime, and wall time of the last launch and the last exit. |
| Black screen when opening the store or a game | `app.log`. Record the console clock time and whether the PS button responds. |
| Trailer fails to play | `app.log` records the startup buffer, time spent waiting for a refill, and the number of stalls. |
| PKG installation fails | `installer.log` or `installer-<uid>.log` |

## TODO: translations to review

- The worker menu labels and status lines (**Start worker**, **Resume worker**, **Pause worker**, **Stop worker**, **Install worker**, **Reinstall worker**, and the status lines such as "Worker paused" and "Restart the PS4 to start the worker again.") are English only. They were not in the translation table before, so they fall back to English. Add rows for them in every language once the wording is settled.
- The gate messages "The installed worker is outdated…", "The worker is not installed…" and "The last worker start has not finished…" are English only for the same reason.

- The Install update texts (dialog, buttons, messages) have rows in every language the store supports. They were written without a native-speaker review. Hungarian and Turkish are the least certain. Check them on the console before a release.
- The menu path `Settings > Debug Settings > Game > Package Installer` stays in English in every language, and the console's own menu names in each language are unverified. Check the localized names on the console and update the rows.
