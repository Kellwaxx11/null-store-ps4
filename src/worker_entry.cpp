#include "worker_entry.h"
#include "service_log.h"
#include "ui/I18n.h"
#include <cstdio>
#include <cstring>
#include <orbis/SystemService.h>
#include <orbis/libkernel.h>

// The worker has no screen, but its icon can be opened from the home screen. Leaving at once made the
// app quit while the system was still opening it, and opening it again could take the console down.
// Say where downloads are managed and stay until the system has finished opening the app.
static void answerHomeScreen() {
    int32_t language = 0;
    if (sceSystemServiceParamGetInt(ORBIS_SYSTEM_SERVICE_PARAM_ID_LANG, &language) == 0)
        ns::setLanguage(ns::languageFromConsole(language));
    SERVICE_LOG("Opened from the home screen; hiding the splash screen");
    serviceLogFlush();
    const int splash = sceSystemServiceHideSplashScreen();
    OrbisNotificationRequest request = {};
    request.type = NotificationRequest;
    request.targetId = -1;
    request.useIconImageUri = 1;
    snprintf(request.iconUri, sizeof request.iconUri, "cxml://psnotification/tex_icon_system");
    snprintf(request.message, sizeof request.message, "%s",
             ns::tr("The BG worker has no screen. Open NULL_store and go to Downloads."));
    const int notified = sceKernelSendNotificationRequest(0, &request, sizeof request, 0);
    SERVICE_LOG("Home screen answer: splash=0x%08X notification=0x%08X", static_cast<unsigned>(splash),
                static_cast<unsigned>(notified));
    serviceLogFlush();
    (void)splash;
    (void)notified;
    sceKernelUsleep(5000000);
}

int main(int argc, char** argv) {
    // LaunchApp may supply the executable name before the caller's argument.
    const char* argument = argv && (argc == 1 || argc == 2) ? argv[argc - 1] : nullptr;
    const bool requested = argument && std::strcmp(argument, kWorkerStartArgument) == 0;
#if !defined(PORTAL_HOST) && defined(PORTAL_SERVICE_DAEMON)
    serviceLogReopen();
#endif
    SERVICE_LOG("Worker entry reached; argument count=%d, start requested=%d", argc, requested);
    int result = 0;
    if (requested) result = runPackagedWorker();
    else answerHomeScreen();
    SERVICE_LOG("Worker requested process exit; result=%d", result);
    serviceLogFlush();
    const int exitResult = sceSystemServiceLoadExec("exit", nullptr);
    SERVICE_LOG("Worker process exit returned 0x%08X", static_cast<unsigned>(exitResult));
    (void)exitResult;
    return result;
}
