#!/usr/bin/env python3
"""Validate FloatingBall Android's decoded binary manifest and minimal permission inventory."""
from pathlib import Path
import sys
import xml.etree.ElementTree as ET

ANDROID = "{http://schemas.android.com/apk/res/android}"


def value(node, name, default=None):
    key = ANDROID + name.removeprefix("android:") if name.startswith("android:") else name
    return node.get(key, default) if node is not None else default


def verify(manifest, version, version_code=None):
    def require(cond, msg):
        if not cond:
            raise ValueError(msg)

    def attr(node, name, expected):
        require(node is not None and value(node, name) == str(expected),
                f"Expected {name}={expected}, got {value(node, name)}")

    attr(manifest, "package", "com.keithxc.floatingball")
    attr(manifest, "android:versionName", version)
    require(int(value(manifest, "android:versionCode", "0")) > 0, "Missing positive versionCode")
    if version_code is not None:
        attr(manifest, "android:versionCode", version_code)
    attr(manifest.find("uses-sdk"), "android:minSdkVersion", 31)
    attr(manifest.find("uses-sdk"), "android:targetSdkVersion", 35)
    app = manifest.find("application")
    attr(app, "android:allowBackup", "false")
    require(value(app, "android:debuggable", "false") == "false", "Unexpected debuggable APK")
    used = [value(n, "android:name") for n in manifest if n.tag.startswith("uses-permission")]
    expected_permissions = {
        "android.permission.VIBRATE",
        "android.permission.INTERNET",
        "android.permission.ACCESS_NETWORK_STATE",
        "android.permission.PACKAGE_USAGE_STATS",
        "android.permission.SYSTEM_ALERT_WINDOW",
        "android.permission.WRITE_SETTINGS",
        "android.permission.FOREGROUND_SERVICE",
        "android.permission.FOREGROUND_SERVICE_SPECIAL_USE",
        "android.permission.POST_NOTIFICATIONS",
        "android.permission.RECEIVE_BOOT_COMPLETED",
    }
    require(len(used) == len(expected_permissions) and set(used) == expected_permissions,
            f"Unexpected permissions: {used}")
    components = {(n.tag, value(n, "android:name").removeprefix("com.keithxc.floatingball")): n for n in app
                  if n.tag in {"activity", "activity-alias", "provider", "service", "receiver"}}
    expected = {
        ("activity", ".home.LauncherHomeActivity"): True,
        ("activity", ".ui.SettingsActivity"): True,
        ("service", ".orb.OrbOverlayService"): False,
        ("service", ".orb.FloatingBallAccessibilityService"): False,
        ("receiver", ".orb.BootReceiver"): True,
    }
    require(set(components) == set(expected), f"Unexpected components: {set(components)}")
    for key, exported in expected.items():
        attr(components[key], "android:exported", "true" if exported else "false")
    attr(components[("service", ".orb.FloatingBallAccessibilityService")],
         "android:permission", "android.permission.BIND_ACCESSIBILITY_SERVICE")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit(f"Usage: {sys.argv[0]} <manifest.xml>")
    root = Path(__file__).resolve().parent.parent
    source = ET.parse(root / "app/src/main/AndroidManifest.xml").getroot()
    verify(ET.parse(sys.argv[1]).getroot(), (root / "VERSION").read_text().strip(),
           value(source, "android:versionCode"))
    print("FloatingBall Android manifest security & minimal-permission checks passed.")
