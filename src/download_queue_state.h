#pragma once

// Ready and WorkerUpdate both represent an editable live queue. Only the
// latter has a compatible worker that differs from the bundled build.
enum class DownloadQueueState { Loading, Ready, WorkerUpdate, Saved, Unavailable };
