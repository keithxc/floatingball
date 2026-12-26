package com.keithxc.floatingball.orb;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.provider.Settings;
import com.keithxc.floatingball.core.LauncherConfig;

/** Restarts the persistent FloatingBall overlay orb automatically after boot or update. */
public final class BootReceiver extends BroadcastReceiver {
    @Override public void onReceive(Context context, Intent intent) {
        if (context == null || intent == null) return;
        String action = intent.getAction();
        if (!Intent.ACTION_BOOT_COMPLETED.equals(action)
            && !Intent.ACTION_MY_PACKAGE_REPLACED.equals(action)) {
            return;
        }
        if (LauncherConfig.isOrbEnabled(context) && Settings.canDrawOverlays(context)) {
            OrbOverlayService.startSafe(context);
        }
    }
}
