"""Optional: build a Wi-Fi login into the firmware, for flashing several sticks in a row.

Set STICKS_WIFI_SSID and STICKS_WIFI_PASS in the shell before `pio run`. A stick that has no Wi-Fi
saved uses them the first time it starts. Nothing is written to the repository; without the
variables the firmware is built with no login and a new stick opens its setup network as usual.
"""
import os

Import("env")  # noqa: F821  (provided by PlatformIO)

ssid = os.environ.get("STICKS_WIFI_SSID", "")
if ssid:
    env.Append(CPPDEFINES=[  # noqa: F821
        ("STICK_WIFI_SSID", env.StringifyMacro(ssid)),  # noqa: F821
        ("STICK_WIFI_PASS", env.StringifyMacro(os.environ.get("STICKS_WIFI_PASS", ""))),  # noqa: F821
    ])
    print("wifi_default: building in the login for", ssid)

# Optional: one exact name the firmware also takes as the set's own network (src/state.h), besides
# the names that start with "Sticks! ". Set STICKS_SET_NAME in the shell before `pio run`.
set_name = os.environ.get("STICKS_SET_NAME", "")
if set_name:
    env.Append(CPPDEFINES=[("STICK_SET_NAME", env.StringifyMacro(set_name))])  # noqa: F821
    print("wifi_default: the set's network may also be called", set_name)
