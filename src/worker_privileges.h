#pragma once

#include <string>

// Packaged download worker only. Asks the GoldHEN SDK for the same permission the rooted
// service gets, so the worker's local listener can bind. Returns false, with the reason in
// `error`, when the SDK is absent or refuses. Only the SDK call is linked into the worker.
bool workerGrantPrivileges(std::string& error);
