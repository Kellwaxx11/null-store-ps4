// NULL_store - PS4 entry point.
#include <orbis/SystemService.h>
#include <orbis/libkernel.h>

#include "app/Application.h"

int main()
{
    ns::Application app;
    const int result = app.run(); // only returns when start-up failed
    // Give the log a moment to reach storage, then ask the system to close the
    // title: returning from main is not a clean exit for this kind of title.
    sceKernelUsleep(200000);
    // The store closes through LoadExec("exit") here. This is the path tested on the console in
    // builds 162 to 165 (the Close NULL_store dialog closed the store and the worker kept running),
    // and upstream uses it too. The no-LoadExec rule covers the worker and service processes only.
    // Close NULL_store reaches this point through the quit flag alone: it does not touch the worker.
    sceSystemServiceLoadExec("exit", nullptr);
    return result;
}
