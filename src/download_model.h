#pragma once
#include "sources.h"
#include "providers.h"
enum class DownloadState {Queued, Active, Pausing, Paused, Complete, Failed, Cancelled};
inline const char* stateName(DownloadState s){switch(s){case DownloadState::Queued:return "Queued";case DownloadState::Active:return "Downloading";case DownloadState::Pausing:return "Pausing";case DownloadState::Paused:return "Paused";case DownloadState::Complete:return "Complete";case DownloadState::Failed:return "Failed";default:return "Cancelled";}}
inline bool isDiagnosticTorrent(const std::string&url){return url=="https://webtorrent.io/torrents/big-buck-bunny.torrent";}
struct DownloadRow {int id=0,gameId=0;std::string title,url,page,phase,error,infoHash,outputDir;bool removed=false,deleteFiles=false;DownloadState state=DownloadState::Queued;uint64_t done=0,total=0;double rate=0;unsigned peers=0;
    // Scheduler only. Keep the display order and saved queue format unchanged.
    uint64_t retryOrder=0;
    // Check of a finished download. It is saved as Complete until damage is found.
    bool verify=false;
    // Chosen while the download was still running; written down once that has stopped. -1 for none.
    int nextMethod=-1;
    // Sharing a finished download never changes its state, so it can always be installed.
    int seed=0; // 0 no, 1 until the limit in Settings, 2 until stopped by hand
    uint64_t seedUploaded=0,seedElapsed=0;double seedRetryAt=0;
};
// The service protocol carries no seeding field; the phase tells the store.
inline bool seedingDownload(const DownloadRow& job) {
    return job.state==DownloadState::Complete && (job.phase=="Seeding" || job.phase=="Waiting to seed" || job.phase.compare(0,9,"Seeding: ")==0);
}
// Why the last request to seed a finished download was refused.
inline bool seedingRefused(const DownloadRow& job) {
    return job.state==DownloadState::Complete && (job.phase=="Debrid downloads are not seeded." ||
        job.phase=="Uploads are off in the torrent client settings." || job.phase=="This download cannot be seeded.");
}
inline std::string bytesText(uint64_t n){const char*u[]={"B","KB","MB","GB","TB"};double value=n;int i=0;while(value>=1024&&i<4){value/=1024;++i;}char s[48];snprintf(s,sizeof s,i?"%.1f %s":"%.0f %s",value,u[i]);return s;}

// Keep tenths of a megabyte visible while the transfer is running, even on multi-GB packages.
inline std::string downloadSizeText(uint64_t bytes) {
    constexpr uint64_t mb = 1024 * 1024;
    if (bytes < mb) return bytesText(bytes);
    char text[48];
    snprintf(text, sizeof text, "%.1f MB", double(bytes) / mb);
    return text;
}
