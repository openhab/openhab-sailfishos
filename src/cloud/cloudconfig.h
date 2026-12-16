#ifndef CLOUDCONFIG_H
#define CLOUDCONFIG_H

/**
 * Timing and limits of the openHAB Cloud notification polling.
 *
 * Constants on purpose, not user settings. Shared by the app and, later, the
 * background service, so both poll the same way.
 */
namespace CloudConfig {

// Polling interval while notifications are on. Battery test builds: 30 and 60.
constexpr int kPollIntervalSec = 30;

// Polling interval while the battery is low (below kLowBatteryPercent and not
// charging) or power saving mode is on.
constexpr int kPollIntervalLowBatterySec = 300;
constexpr int kLowBatteryPercent = 20;

// Waits after failed polls (offline, server error); the last one repeats.
constexpr int kBackoffSec[] = { 60, 120, 300, 900 };
constexpr int kBackoffSteps = sizeof(kBackoffSec) / sizeof(kBackoffSec[0]);

// Entries fetched once the newest one is unknown (the cloud allows 1-100).
constexpr int kFetchLimit = 20;

// Entries kept in the local history.
constexpr int kHistoryLimit = 50;

// Per request; QNetworkRequest has no transfer timeout before Qt 5.15.
constexpr int kRequestTimeoutMs = 15000;

// State of the background service (harbour-openhab-daemon), written by it
// into the app's data directory, read by the settings page.
constexpr const char *kDaemonStatusFile = "push-daemon.json";

} // namespace CloudConfig

#endif // CLOUDCONFIG_H
