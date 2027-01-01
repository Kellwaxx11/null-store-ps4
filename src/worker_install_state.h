#pragma once
// What the store reports about the worker install. Kept apart from installer.h so the host tests can use it.
enum class WorkerInstallState { Unchecked, Unknown, Missing, Current, Different, Installed, Installing };
