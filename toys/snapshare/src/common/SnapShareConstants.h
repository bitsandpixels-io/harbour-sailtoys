#pragma once

#include <QString>

namespace SnapShare {

inline constexpr const char *DBUS_SERVICE = "org.bitsandpixels.snapshare";
inline constexpr const char *DBUS_PATH = "/org/bitsandpixels/snapshare";
inline constexpr const char *DBUS_INTERFACE = "org.bitsandpixels.snapshare";
inline constexpr const char *SYSTEMD_UNIT = "harbour-sailtoys-snapshare-daemon.service";

inline constexpr const char *MODE_OVERLAY = "overlay";
inline constexpr const char *MODE_NOTIFICATION = "notification";
inline constexpr const char *MODE_BOTH = "both";

} // namespace SnapShare
