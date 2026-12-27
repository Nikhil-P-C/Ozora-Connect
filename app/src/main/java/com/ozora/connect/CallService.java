package com.ozora.connect;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.IBinder;
import android.os.PowerManager;

/** Keeps the CPU, Wi-Fi and microphone available while two phones are linked, even with the screen off. */
public class CallService extends Service {
    private static final int ID_LINK = 1, ID_RING = 2;
    private static boolean running;
    private PowerManager.WakeLock wake;
    private WifiManager.WifiLock wifi;

    private static Notification build(Context c, String channel, String text) {
        NotificationManager nm = c.getSystemService(NotificationManager.class);
        nm.createNotificationChannel(new NotificationChannel("link", "Link status", NotificationManager.IMPORTANCE_LOW));
        nm.createNotificationChannel(new NotificationChannel("ring", "Incoming calls", NotificationManager.IMPORTANCE_HIGH));
        Intent open = new Intent(c, OzoraConnectActivity.class).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP);
        PendingIntent pi = PendingIntent.getActivity(c, 0, open, PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
        return new Notification.Builder(c, channel)
                .setSmallIcon(R.drawable.ic_stat_link)
                .setContentTitle("Ozora Connect")
                .setContentText(text)
                .setContentIntent(pi)
                .setOngoing(true)
                .build();
    }

    static void show(Context c, boolean incoming, boolean active, String peer) {
        NotificationManager nm = c.getSystemService(NotificationManager.class);
        if (incoming) nm.notify(ID_RING, build(c, "ring", "Incoming call from " + peer + " - tap to answer"));
        else nm.cancel(ID_RING);
        if (running) nm.notify(ID_LINK, build(c, "link", active ? "On a call with " + peer : "Linked - ready for calls"));
    }

    @Override
    public void onCreate() {
        super.onCreate();
        Notification n = build(this, "link", "Linked - ready for calls");
        try {
            if (Build.VERSION.SDK_INT >= 30) startForeground(ID_LINK, n,
                    ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE | ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE);
            else if (Build.VERSION.SDK_INT >= 29) startForeground(ID_LINK, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE);
            else startForeground(ID_LINK, n);
        } catch (RuntimeException e) {
            android.util.Log.w("OzoraConnect", "foreground: " + e);
            stopSelf();
            return;
        }
        running = true;
        wake = getSystemService(PowerManager.class).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "OzoraConnect:link");
        wake.acquire(4 * 60 * 60 * 1000L);
        WifiManager wm = getApplicationContext().getSystemService(WifiManager.class);
        if (wm != null) {
            int mode = Build.VERSION.SDK_INT >= 29 ? WifiManager.WIFI_MODE_FULL_LOW_LATENCY : WifiManager.WIFI_MODE_FULL_HIGH_PERF;
            wifi = wm.createWifiLock(mode, "OzoraConnect");
            wifi.acquire();
        }
    }

    @Override
    public void onDestroy() {
        running = false;
        if (wake != null && wake.isHeld()) wake.release();
        if (wifi != null && wifi.isHeld()) wifi.release();
        NotificationManager nm = getSystemService(NotificationManager.class);
        nm.cancel(ID_RING);
        super.onDestroy();
    }

    @Override
    public int onStartCommand(Intent i, int flags, int startId) { return START_NOT_STICKY; }

    @Override
    public IBinder onBind(Intent i) { return null; }
}
