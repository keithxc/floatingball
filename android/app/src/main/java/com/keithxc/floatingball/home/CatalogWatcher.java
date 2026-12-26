package com.keithxc.floatingball.home;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.LauncherApps;
import android.os.Build;
import android.os.Handler;
import android.os.UserHandle;

/**
 * Watches installed-app additions, removals, updates, suspensions, and locale changes so the
 * launcher catalog never goes stale while Home stays resident in memory.
 */
final class CatalogWatcher {
    private static final long RELOAD_DEBOUNCE_MS = 220L;

    private final Context context;
    private final Handler handler;
    private final Runnable onChanged;
    private final Runnable debouncedReload;
    private LauncherApps launcherApps;
    private boolean receiverRegistered = false;

    private final LauncherApps.Callback launcherCallback = new LauncherApps.Callback() {
        @Override public void onPackageRemoved(String pkg, UserHandle user) { schedule(); }
        @Override public void onPackageAdded(String pkg, UserHandle user) { schedule(); }
        @Override public void onPackageChanged(String pkg, UserHandle user) { schedule(); }
        @Override public void onPackagesAvailable(String[] pkgs, UserHandle user, boolean replacing) { schedule(); }
        @Override public void onPackagesUnavailable(String[] pkgs, UserHandle user, boolean replacing) { schedule(); }
        @Override public void onPackagesSuspended(String[] pkgs, UserHandle user) { schedule(); }
        @Override public void onPackagesUnsuspended(String[] pkgs, UserHandle user) { schedule(); }
    };

    private final BroadcastReceiver packageReceiver = new BroadcastReceiver() {
        @Override public void onReceive(Context ctx, Intent intent) {
            schedule();
        }
    };

    CatalogWatcher(Context context, Handler handler, Runnable onChanged) {
        this.context = context;
        this.handler = handler;
        this.onChanged = onChanged;
        this.debouncedReload = this.onChanged::run;
    }

    LauncherApps launcherApps() {
        return launcherApps;
    }

    void register() {
        launcherApps = context.getSystemService(LauncherApps.class);
        if (launcherApps != null) {
            try { launcherApps.registerCallback(launcherCallback, handler); }
            catch (Throwable ignored) {}
        }
        IntentFilter pkgFilter = new IntentFilter();
        pkgFilter.addAction(Intent.ACTION_PACKAGE_ADDED);
        pkgFilter.addAction(Intent.ACTION_PACKAGE_REMOVED);
        pkgFilter.addAction(Intent.ACTION_PACKAGE_CHANGED);
        pkgFilter.addAction(Intent.ACTION_PACKAGE_REPLACED);
        pkgFilter.addDataScheme("package");
        IntentFilter localeFilter = new IntentFilter(Intent.ACTION_LOCALE_CHANGED);
        if (Build.VERSION.SDK_INT >= 33) {
            context.registerReceiver(packageReceiver, pkgFilter, Context.RECEIVER_EXPORTED);
            context.registerReceiver(packageReceiver, localeFilter, Context.RECEIVER_EXPORTED);
        } else {
            context.registerReceiver(packageReceiver, pkgFilter);
            context.registerReceiver(packageReceiver, localeFilter);
        }
        receiverRegistered = true;
    }

    void unregister() {
        handler.removeCallbacks(debouncedReload);
        if (launcherApps != null) {
            try { launcherApps.unregisterCallback(launcherCallback); }
            catch (Throwable ignored) {}
        }
        if (receiverRegistered) {
            receiverRegistered = false;
            try { context.unregisterReceiver(packageReceiver); }
            catch (Throwable ignored) {}
        }
    }

    private void schedule() {
        handler.removeCallbacks(debouncedReload);
        handler.postDelayed(debouncedReload, RELOAD_DEBOUNCE_MS);
    }
}
