# Test NULL_store 1.2.0 on your PS4

## Known test environment

Past console checks covered catalogue browsing, foreground downloads and in-app PKG installation on PS4 system software **13.00** with HEN active. The exact HEN/GoldHEN build was not recorded. Transfers after closing the store still need testing across firmware and HEN versions.

**Firmware 14.02** has open crash reports from earlier builds for [starting the worker](https://github.com/lastrowcritic/null-store-ps4/issues/19) and [launching a game during a transfer](https://github.com/lastrowcritic/null-store-ps4/issues/21). On that version, check the advice in **Downloads → L3** and keep downloads in the foreground. Other versions and consoles where firmware detection fails should show the regular menu.

Install **`NULL_store-PS4-1.2.0.pkg`** with HEN active. This single package includes the BG worker and its download engine. Keep the PS4 awake during the checks and use content you have permission to download.

## Test checklist

| Check | What to do | What to look for |
| --- | --- | --- |
| Verify the store version | In the catalogue, press **Options**. | The bottom of **Settings** should show **NULL_store v1.2.0**. |
| Browse and search | Open the catalogue. Press **Triangle** to search, then **Square** to save a favorite. | Search narrows results and the saved title appears in Favorites. |
| Choose a version | Open a game with multiple versions, choose **Select version**, highlight a source and press **X**. | The game page shows your chosen release and focuses **Download**. The queue changes only after you confirm the download. |
| Try a download | In **Settings → Download method**, choose **Ask each time**. Press **X** on **Download**, choose a file if prompted, then select **Direct torrent**. Open **Go to downloads**. | The queue opens on the matching job. Transfer speed depends on reachable peers. |
| Browse screenshots | With **Official artwork** enabled, select a screenshot and press **X**. Try **Left / Right**, then **Circle**. | The screenshot fills the viewer, the counter follows your selection and **Circle** returns to the game. |
| Play a trailer | On a page with **Play trailer**, press **L3**. Try **Circle** while loading, then reopen it. | The loading indicator animates as the player buffers the start of the video. On a server with range support, playback starts while the rest streams in the background. Try a slow connection and check that the player refills its buffer before resuming. **Circle** returns to the listing. |
| Cancel a download | Highlight a job in Downloads, press **Square** and choose whether to remove its files. Repeat with another job using the other option. | Both jobs leave the list. Only the files selected for deletion are removed. |
| Resume a transfer | Start an authorized transfer long enough to pause. Pause it, close the app, reopen it, and resume. | The same job remains listed and continues from saved progress. Even with many gigabytes saved, it connects to peers within a few seconds. |
| Pause a finished download | Press **X** several times on a finished torrent, then **Triangle**. Close and reopen the store and repeat. | The download never returns to the queue and **Triangle** always lists its packages. |
| Seed a finished torrent | With uploading on in **Settings → Torrent client**, press **X** on a finished torrent. Press **X** again to stop. | The row shows seeding with peers and uploaded data, then returns to finished. |
| Ask to seed what cannot be seeded | Press **X** on a finished Debrid download, and on a finished torrent with uploading off. Repeat with an older BG worker running. | A message gives the reason. With the older worker, it asks to update the BG worker with **L3**. |
| Finish a Debrid download without the service | Use a Debrid download from an earlier version that is paused or failed at 100%. Remove the API key or disconnect the internet, then update the BG worker. | The download becomes ready to install without a check and without contacting the service. |
| Continue a Debrid download as a torrent | Turn the Debrid service off in **Settings**, then press **X** on an unfinished Debrid download and choose **Direct torrent**. Repeat with **R3**, once with the BG worker running and once without it. | The download continues from peers. The data already on the console is checked and kept. |
| Start a download while the source is busy | Open several games and press **Download** quickly after each other. | A busy source is asked again. `network.log` shows `GET again` lines, and an error appears only if the site keeps refusing. |
| Compare the transfer speed | Download the same torrent with the BG worker and then only in the store. Repeat with a Debrid service. | The downloaded size changes every few seconds, also past 1 GB, and the screen does not freeze. The `Transport` lines in `torrent.log` show the peers that send data, late requests and how long saves take. |
| Verify a finished download | Highlight it, press **R3** and choose **Verify files**. Repeat and press **X** during the check. | Intact files report no damage and nothing is downloaded. After stopping, the download can still be installed. |
| Start the BG worker | Open **Downloads → L3 → Install BG worker**, confirm with **X** and wait for **Installed**. Press **Circle**, then **L3 → Start BG worker**. | The BG worker menu should say “Running. You can close NULL_store.” Follow the transfer checks below. |
| Open the BG worker from the home screen | Close any running game first. With the BG worker stopped, open its icon on the PS4 home screen, wait until it has closed and open it again. Then open it twice in a row. Repeat with the BG worker running and a download active. | Each time a notice points to **Downloads**, and the home screen stays usable. With the BG worker running, the download continues. `service.log` has a “Home screen answer” line for each opening that started a new process. |
| Install a PKG | Highlight a completed download with a compatible, complete PKG. Press **Triangle**, select the package, and confirm. | The status should reach **Installed**. The PS4 may omit percentages. Check Notifications for the system result. |

## Check catalogue filtering

Open the updated store with existing catalogue data. Check PS4 Torrent before and after **Refresh catalogue**. The factory reset guide and other instructions should no longer appear as versions of a game called **PS4**. Switch between grouped and separate listings, then search for **Hard Reset** and **Minecraft**. The filter keeps legitimate titles that mention the console and games without a known PlayStation title ID.

## Check interrupted transfers and installations

- Use a direct torrent you control. Keep the seed offline for more than 10 minutes, then bring it online. Repeat with a connected peer that sends no data for more than 30 minutes. The download should start without pressing **X**. With both slots busy, add a third transfer and check that an idle torrent gives it a turn, keeps its saved pieces and retries automatically. Repeat with the updated BG worker.
- Pause a Real-Debrid transfer partway through and reopen the store. Check that the total stays constant after resuming and the progress bar stays below 100% until the download finishes.
- If the store recovers a damaged queue, verify that the recovered rows start paused. Check that a new download can be added and remains queued after reopening. Keep the original data and never interrupt power to create this condition.
- If a cancelled installation already reports `0x80990019`, check PS4 Notifications for its status. Open the download with **Triangle**. **X** retries its existing task. When the old installation is cancelled or removed, choose **Triangle → New installation**. **Circle** should return to the package list without starting a task. **X** should confirm and recheck the package before requesting a new task. Check that the file remains available and only one installation runs.

## Check removal while both download slots are busy

1. Use disposable test files. Leave one transfer paused and one completed, then start two other transfers and verify that both are downloading.
2. Press **Square** on the paused item and confirm **Remove and delete files** once. Check that the entry and its files disappear while both transfers continue. Repeat with the completed item. Refresh Downloads and reopen the store. Neither item should return.
3. Repeat with two quick removals. Check that each confirmation applies to the selected item. Choose the keep-files option on a third test item and verify that its folder remains intact.
4. Run these checks with the store managing downloads and with BG worker **01.07** running. If an earlier worker has pending removals, updating it should finish them without another confirmation.

## Check history after a store update

1. On a test console with an older BG worker already running, record a completed item and a partial transfer. Install the updated store and open **Downloads** before changing the worker. The list should appear automatically. Check the titles, totals and progress. Previously removed items should stay hidden.
2. With a compatible older worker, confirm that **X** pauses and resumes a transfer. **Square** should open the removal dialog. Press **Circle** to cancel. Check that **Triangle** opens the installer for a completed download. If communication is interrupted, only the saved history should be read-only.
3. Choose **L3 → Update and start BG worker** or **Repair and start BG worker** and press **X**. Verify that the open store takes over the queue before the installation starts. Check the installer log for the in-place BGFT update and a single registration with option `0x10008`. There should be no removal or direct overwrite attempts. On a refusal, confirm that in-app downloads still work.

## Check background transfer progress

1. With the BG worker running, choose a direct torrent large enough to keep downloading for several minutes. Wait until the downloaded byte count is increasing. Record the job ID, byte count and time. On a fresh install, the first column of each job row in `/data/null-store/downloads.tsv` is the job ID and the sixth is the downloaded byte count.
2. Record the worker's process ID (PID) and sequence number from `worker.heartbeat` in the same folder. The fields are build ID, PID, sequence number and timestamp.
3. Use **Close Application** on the PS4 to close NULL_store, then stay on the PS4 home screen. While NULL_store stays closed, compare two later samples of the same job. Look for an increasing downloaded byte count and new `Resume saved` checkpoints in `torrent.log` with more verified pieces. Partial block counts can drop as pieces finish.
4. Confirm the worker kept the same PID and its sequence number advanced. The full engine can write heartbeats at irregular intervals. Allow time for another sample before drawing conclusions. Use the byte counts and checkpoints to confirm transfer progress.
5. Reopen NULL_store and check that **Downloads** shows the same job with the progress recorded while the store was closed. If the job stalled, note whether peers were available and whether the worker kept reporting the same PID.

## Check TorBox in the BG worker

1. Use **Downloads → L3** to update or repair the worker if needed. Check the first field of `worker.heartbeat` against the bundled `assets/worker/build-id.txt`.
2. With a configured TorBox account, retry an authorized transfer in **Downloads**. The **Test torrent connection** command checks direct torrents only.
3. Check `service.log` for the request to `api.torbox.app`. A successful add should show an HTTP success code and the job should progress. An HTTP error indicates a response from the server. A socket failure with `status=0` gives no information about the subscription. Keep keys, tokens and download links out of reports.

## Check BG worker shutdown and recovery

1. Select **Downloads → L3 → Stop BG worker**. Check `service.log` for the queue lock release and the result of `sceLncUtilUnregisterDaemon`. The open store should take over the same downloads. If the PS4 says the worker is still closing, check the runtime ID in `installer.log`.
2. Once shutdown finishes, choose **Start BG worker** again. Check `service-setup.log` for a successful launch and `service.log` for the new process. Verify that the queue and saved progress survived the restart.
3. If an update is available, choose **Update and start BG worker**. If the PS4 lost the installation task, choose **Repair and start BG worker**. Confirm and keep the installation window open until the worker starts.
4. If a previous build failed, choose **Install BG worker** when offered, wait for verification, then choose **Start BG worker** separately. If startup remains blocked, leave the launch record intact and use foreground downloads until a newer worker build is available.

## Known limitations

- A title can appear more than once when separate catalogue providers list the same game or release.
- The BG worker does not support downloads in rest mode or automatic startup after reboot.
- NULL_store installs compatible complete PKG files. Extract archives or join split packages first.
- Torrent speed depends on peers that can reach you. With port forwarding enabled in Torrent client, NULL_store asks the router to forward its torrent port (NAT-PMP, then UPnP) and `torrent.log` has a `Port mapping:` line saying whether that worked. If it says no router answered, forward TCP 6881 to the console by hand. Peers that require encryption are retried with message stream encryption automatically.

## Report a problem

Include your PS4 firmware and HEN version, the steps you tried, the console clock time and the exact message shown. On a fresh install, logs are in `/data/null-store/`. Share only relevant excerpts. Remove account details, tokens, network addresses and download links.

| Problem | Log |
| --- | --- |
| Torrent stays on connecting or fails | `torrent.log` |
| BG worker cannot start or stop | `service-setup.log`, `service.log` and `installer.log` |
| Download stalls after closing the store | Report the sampled times, PID, sequence numbers, downloaded byte counts and checkpoint counts. |
| Black screen when opening the store or a game | `app.log`. Record the console clock time and whether the PS button responds. |
| Trailer fails to play | `app.log` records the startup buffer, time spent waiting for a refill, and the number of stalls. |
| PKG installation fails | `installer.log` or `installer-<uid>.log` |
