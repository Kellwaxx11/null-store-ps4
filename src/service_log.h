#pragma once

#if !defined(PORTAL_HOST) && defined(PORTAL_SERVICE_DAEMON)
void serviceLog(const char *format, ...);
void serviceLogReopen();
void serviceLogFlush(); // for the last lines before a step that may never return
void serviceLogInstallCrashHandlers();
#define SERVICE_LOG(...) serviceLog(__VA_ARGS__)
#else
#define SERVICE_LOG(...) ((void)0)
inline void serviceLogFlush() {}
#endif
