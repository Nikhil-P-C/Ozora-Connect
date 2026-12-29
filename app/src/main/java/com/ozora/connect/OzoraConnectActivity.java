package com.ozora.connect;

import android.Manifest;
import android.content.BroadcastReceiver;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageManager;
import android.location.LocationManager;
import android.net.Uri;
import android.media.AudioAttributes;
import android.media.AudioDeviceInfo;
import android.media.AudioManager;
import android.media.Ringtone;
import android.media.RingtoneManager;
import android.net.MacAddress;
import android.net.wifi.WpsInfo;
import android.net.wifi.p2p.WifiP2pConfig;
import android.net.wifi.p2p.WifiP2pDevice;
import android.net.wifi.p2p.WifiP2pManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.PowerManager;
import android.os.VibrationEffect;
import android.os.Vibrator;

import org.libsdl.app.SDLActivity;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.InetAddress;
import java.util.ArrayList;

/**
 * The only bridge to Android. Wi-Fi Direct, permissions, ringtone and audio routing exist only as Java APIs, so this
 * class forwards them. It makes no decisions: the UI, the call logic, networking and audio are all C++ (libmain.so).
 */
public class OzoraConnectActivity extends SDLActivity {
    private static final int REQ_PERMISSIONS = 7;
    private static final int REQ_PICK_IMAGE = 8;
    // must match oz::Call in net/Session.h
    private static final int CALL_INCOMING = 3, CALL_ACTIVE = 4;

    private static native void nativePeers(String[] ids, String[] names, int[] status);
    private static native void nativeLink(boolean connected, boolean owner, String ownerIp);
    private static native void nativeStatus(boolean ready, boolean scanning, String error);
    private static native void nativeSelf(String name);
    private static native void nativeImagePicked(byte[] data);

    private final Handler ui = new Handler(Looper.getMainLooper());
    private WifiP2pManager p2p;
    private WifiP2pManager.Channel channel;
    private BroadcastReceiver receiver;
    private boolean p2pEnabled = true, scanning, connected, speaker;
    private int callState;
    private Ringtone ringtone;
    private PowerManager.WakeLock proximity;

    private final Runnable inviteTimeout = () -> {
        if (connected || p2p == null) return;
        p2p.cancelConnect(channel, null);
        report("NO REPLY FROM THE OTHER PHONE");
    };

    @Override
    protected String[] getLibraries() {
        return new String[]{"SDL3", "main"};
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (mBrokenLibraries) return;
        p2p = (WifiP2pManager) getSystemService(Context.WIFI_P2P_SERVICE);
        if (p2p != null) channel = p2p.initialize(this, getMainLooper(), null);
        if (channel == null) p2p = null;

        receiver = new BroadcastReceiver() {
            @Override
            public void onReceive(Context c, Intent i) {
                String action = i.getAction();
                if (WifiP2pManager.WIFI_P2P_STATE_CHANGED_ACTION.equals(action)) {
                    p2pEnabled = i.getIntExtra(WifiP2pManager.EXTRA_WIFI_STATE, -1) == WifiP2pManager.WIFI_P2P_STATE_ENABLED;
                    report("");
                } else if (WifiP2pManager.WIFI_P2P_DISCOVERY_CHANGED_ACTION.equals(action)) {
                    scanning = i.getIntExtra(WifiP2pManager.EXTRA_DISCOVERY_STATE, -1) == WifiP2pManager.WIFI_P2P_DISCOVERY_STARTED;
                    report("");
                } else if (WifiP2pManager.WIFI_P2P_PEERS_CHANGED_ACTION.equals(action)) {
                    readPeers();
                } else if (WifiP2pManager.WIFI_P2P_CONNECTION_CHANGED_ACTION.equals(action)) {
                    readConnection();
                } else if (WifiP2pManager.WIFI_P2P_THIS_DEVICE_CHANGED_ACTION.equals(action)) {
                    @SuppressWarnings("deprecation")
                    WifiP2pDevice self = i.getParcelableExtra(WifiP2pManager.EXTRA_WIFI_P2P_DEVICE);
                    if (self != null && self.deviceName != null) nativeSelf(self.deviceName);
                }
            }
        };
        IntentFilter f = new IntentFilter();
        f.addAction(WifiP2pManager.WIFI_P2P_STATE_CHANGED_ACTION);
        f.addAction(WifiP2pManager.WIFI_P2P_DISCOVERY_CHANGED_ACTION);
        f.addAction(WifiP2pManager.WIFI_P2P_PEERS_CHANGED_ACTION);
        f.addAction(WifiP2pManager.WIFI_P2P_CONNECTION_CHANGED_ACTION);
        f.addAction(WifiP2pManager.WIFI_P2P_THIS_DEVICE_CHANGED_ACTION);
        if (Build.VERSION.SDK_INT >= 33) registerReceiver(receiver, f, Context.RECEIVER_EXPORTED);
        else registerReceiver(receiver, f);
        askPermissions();
        handleIncomingIntent(getIntent());
    }

    // launchMode="singleTask": a "Share to Ozora Connect" while the app is already running arrives here instead of a
    // fresh onCreate; the Wi-Fi Direct link (if any) just keeps running, so we only need to pick up the shared image.
    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        handleIncomingIntent(intent);
    }

    private void handleIncomingIntent(Intent intent) {
        if (intent == null || !Intent.ACTION_SEND.equals(intent.getAction())) return;
        String type = intent.getType();
        if (type == null || !type.startsWith("image/")) return;
        Uri uri = Build.VERSION.SDK_INT >= 33
                ? intent.getParcelableExtra(Intent.EXTRA_STREAM, Uri.class)
                : intent.getParcelableExtra(Intent.EXTRA_STREAM);
        if (uri == null) return;
        // Native C++ may still be a few frames into starting up (first launch via a share); give it a moment to
        // finish wiring the session rather than silently dropping the picture.
        ui.postDelayed(() -> readUriAndSend(uri), 400);
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (!mBrokenLibraries) report("");
    }

    @Override
    protected void onDestroy() {
        ui.removeCallbacks(inviteTimeout);
        if (receiver != null) unregisterReceiver(receiver);
        stopRinging();
        releaseProximity();
        stopService(new Intent(this, CallService.class));
        super.onDestroy();
    }

    // ---- permissions ----------------------------------------------------------------------------------------------
    private boolean granted(String p) {
        return checkSelfPermission(p) == PackageManager.PERMISSION_GRANTED;
    }

    private static String discoveryPermission() {
        return Build.VERSION.SDK_INT >= 33 ? Manifest.permission.NEARBY_WIFI_DEVICES : Manifest.permission.ACCESS_FINE_LOCATION;
    }

    /** Called from C++. */
    public void askPermissions() {
        ui.post(() -> {
            ArrayList<String> need = new ArrayList<>();
            if (!granted(discoveryPermission())) need.add(discoveryPermission());
            // Android 12 asks for coarse and fine location together
            if (Build.VERSION.SDK_INT < 33 && !granted(discoveryPermission())) need.add(Manifest.permission.ACCESS_COARSE_LOCATION);
            if (!granted(Manifest.permission.RECORD_AUDIO)) need.add(Manifest.permission.RECORD_AUDIO);
            if (Build.VERSION.SDK_INT >= 33 && !granted(Manifest.permission.POST_NOTIFICATIONS)) need.add(Manifest.permission.POST_NOTIFICATIONS);
            if (!need.isEmpty()) requestPermissions(need.toArray(new String[0]), REQ_PERMISSIONS);
            else report("");
        });
    }

    @Override
    public void onRequestPermissionsResult(int code, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(code, permissions, results);
        if (code == REQ_PERMISSIONS) {
            report("");
            p2pScan();
        }
    }

    private boolean ready() {
        return p2p != null && p2pEnabled && granted(discoveryPermission()) && granted(Manifest.permission.RECORD_AUDIO);
    }

    private void report(String error) {
        String e = error;
        if (e.isEmpty()) {
            if (p2p == null) e = "THIS PHONE HAS NO WI-FI DIRECT";
            else if (!p2pEnabled) e = "TURN WI-FI ON";
            else if (!granted(discoveryPermission())) e = "ALLOW NEARBY DEVICES";
            else if (!granted(Manifest.permission.RECORD_AUDIO)) e = "ALLOW THE MICROPHONE";
            else if (Build.VERSION.SDK_INT < 33) {
                LocationManager lm = (LocationManager) getSystemService(Context.LOCATION_SERVICE);
                if (lm != null && !lm.isProviderEnabled(LocationManager.GPS_PROVIDER)
                        && !lm.isProviderEnabled(LocationManager.NETWORK_PROVIDER)) e = "TURN LOCATION ON TO SCAN";
            }
        }
        nativeStatus(ready(), scanning, e);
    }

    // ---- Wi-Fi Direct ---------------------------------------------------------------------------------------------
    /** Called from C++. */
    public void p2pScan() {
        ui.post(() -> {
            if (!ready() || connected) {
                report("");
                return;
            }
            try {
                p2p.discoverPeers(channel, new WifiP2pManager.ActionListener() {
                    @Override public void onSuccess() { report(""); }
                    @Override public void onFailure(int reason) {
                        // BUSY is normal while a previous scan is still running
                        if (reason != WifiP2pManager.BUSY) report("SCAN FAILED - TOGGLE WI-FI");
                    }
                });
            } catch (SecurityException e) {
                report("ALLOW NEARBY DEVICES");
            }
        });
    }

    /** Called from C++. */
    public void p2pConnect(String address, boolean preferRange) {
        ui.post(() -> {
            if (!ready()) {
                report("");
                return;
            }
            join(address, preferRange && Build.VERSION.SDK_INT >= 29);
        });
    }

    /** band24: ask for a 2.4 GHz group (farther reach). Phones may ignore it; if refused, retry without. */
    private void join(String address, boolean band24) {
        WifiP2pConfig config = null;
        if (band24 && Build.VERSION.SDK_INT >= 29) {
            try {
                config = new WifiP2pConfig.Builder()
                        .setDeviceAddress(MacAddress.fromString(address))
                        .setGroupOperatingBand(WifiP2pConfig.GROUP_OWNER_BAND_2GHZ)
                        .build();
            } catch (RuntimeException e) {
                band24 = false;
            }
        }
        if (config == null) {
            config = new WifiP2pConfig();
            config.deviceAddress = address;
        }
        config.wps.setup = WpsInfo.PBC;
        final boolean retry = band24;
        try {
            p2p.connect(channel, config, new WifiP2pManager.ActionListener() {
                @Override public void onSuccess() {
                    ui.removeCallbacks(inviteTimeout);
                    ui.postDelayed(inviteTimeout, 30000);
                }
                @Override public void onFailure(int reason) {
                    if (retry) join(address, false);
                    else report("LINK FAILED - RESCAN");
                }
            });
        } catch (SecurityException e) {
            report("ALLOW NEARBY DEVICES");
        }
    }

    /** Called from C++: leave the group or withdraw an invitation. */
    public void p2pDisconnect() {
        ui.post(() -> {
            ui.removeCallbacks(inviteTimeout);
            if (p2p == null) return;
            p2p.cancelConnect(channel, null);
            p2p.removeGroup(channel, null);
            report("");
        });
    }

    private void readPeers() {
        if (p2p == null || !granted(discoveryPermission())) return;
        try {
            p2p.requestPeers(channel, list -> {
                int n = list.getDeviceList().size(), i = 0;
                String[] ids = new String[n], names = new String[n];
                int[] status = new int[n];
                for (WifiP2pDevice d : list.getDeviceList()) {
                    ids[i] = d.deviceAddress;
                    names[i] = d.deviceName;
                    status[i++] = d.status;
                }
                nativePeers(ids, names, status);
            });
        } catch (SecurityException ignored) {
            report("ALLOW NEARBY DEVICES");
        }
    }

    private void readConnection() {
        if (p2p == null) return;
        p2p.requestConnectionInfo(channel, info -> {
            InetAddress owner = info.groupOwnerAddress;
            connected = info.groupFormed && owner != null;
            if (connected) ui.removeCallbacks(inviteTimeout);
            nativeLink(connected, connected && info.isGroupOwner, connected ? owner.getHostAddress() : "");
        });
    }

    // ---- image picking / sharing -----------------------------------------------------------------------------------
    /** Called from C++ (the IMG button in the Chat screen). SDLActivity is a plain Activity, so we use the classic
     *  startActivityForResult flow rather than the AndroidX Photo Picker result APIs. */
    public void pickImage() {
        ui.post(() -> {
            Intent i = new Intent(Intent.ACTION_GET_CONTENT);
            i.setType("image/*");
            try {
                startActivityForResult(Intent.createChooser(i, "Choose a picture"), REQ_PICK_IMAGE);
            } catch (android.content.ActivityNotFoundException ignored) {
                // no gallery/file app installed; nothing we can do
            }
        });
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == REQ_PICK_IMAGE && resultCode == RESULT_OK && data != null && data.getData() != null) {
            readUriAndSend(data.getData());
        }
    }

    /** Reads the whole picture off a background thread (ContentResolver I/O must not block the UI thread), then
     *  hands the raw file bytes to native code, which forwards them into the reliable chat/image transport. */
    private void readUriAndSend(Uri uri) {
        new Thread(() -> {
            byte[] bytes = null;
            ContentResolver cr = getContentResolver();
            try (InputStream in = cr.openInputStream(uri)) {
                if (in != null) {
                    ByteArrayOutputStream out = new ByteArrayOutputStream();
                    byte[] buf = new byte[64 * 1024];
                    int n;
                    while ((n = in.read(buf)) >= 0) out.write(buf, 0, n);
                    bytes = out.toByteArray();
                }
            } catch (IOException | SecurityException e) {
                android.util.Log.w("OzoraConnect", "image read: " + e);
            }
            if (bytes != null) {
                final byte[] b = bytes;
                ui.post(() -> nativeImagePicked(b));
            }
        }).start();
    }

    // ---- call side effects ----------------------------------------------------------------------------------------
    /** Called from C++ (session thread). */
    public void onCallState(int state, String peer) {
        ui.post(() -> {
            callState = state;
            AudioManager am = (AudioManager) getSystemService(Context.AUDIO_SERVICE);
            if (state == CALL_INCOMING) startRinging();
            else stopRinging();
            if (state == CALL_ACTIVE) {
                am.setMode(AudioManager.MODE_IN_COMMUNICATION);
                setVolumeControlStream(AudioManager.STREAM_VOICE_CALL);
                route();
            } else {
                am.setMode(AudioManager.MODE_NORMAL);
                releaseProximity();
            }
            CallService.show(this, state == CALL_INCOMING, state == CALL_ACTIVE, peer);
        });
    }

    /** Called from C++. */
    public void onLink(boolean up) {
        ui.post(() -> {
            Intent i = new Intent(this, CallService.class);
            try {
                if (up) startForegroundService(i);
                else stopService(i);
            } catch (RuntimeException e) {
                // Android refuses to start it while the app is hidden; the call then only runs while the app is open
                android.util.Log.w("OzoraConnect", "service: " + e);
            }
        });
    }

    /** Called from C++. */
    public void setSpeaker(boolean on) {
        ui.post(() -> {
            speaker = on;
            if (callState == CALL_ACTIVE) route();
        });
    }

    @SuppressWarnings("deprecation")
    private void route() {
        AudioManager am = (AudioManager) getSystemService(Context.AUDIO_SERVICE);
        if (Build.VERSION.SDK_INT >= 31) {
            // a connected headset wins over the earpiece
            AudioDeviceInfo pick = null;
            for (AudioDeviceInfo d : am.getAvailableCommunicationDevices()) {
                int t = d.getType();
                boolean headset = t == AudioDeviceInfo.TYPE_WIRED_HEADSET || t == AudioDeviceInfo.TYPE_WIRED_HEADPHONES
                        || t == AudioDeviceInfo.TYPE_USB_HEADSET || t == AudioDeviceInfo.TYPE_BLUETOOTH_SCO
                        || t == AudioDeviceInfo.TYPE_BLE_HEADSET;
                if (speaker && t == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER) pick = d;
                else if (!speaker && headset) pick = d;
                else if (!speaker && pick == null && t == AudioDeviceInfo.TYPE_BUILTIN_EARPIECE) pick = d;
            }
            if (pick != null) am.setCommunicationDevice(pick);
        } else {
            am.setSpeakerphoneOn(speaker);
        }
        // screen off against the ear, so a cheek cannot press END CALL
        if (!speaker) {
            PowerManager pm = (PowerManager) getSystemService(Context.POWER_SERVICE);
            if (proximity == null && pm.isWakeLockLevelSupported(PowerManager.PROXIMITY_SCREEN_OFF_WAKE_LOCK)) {
                proximity = pm.newWakeLock(PowerManager.PROXIMITY_SCREEN_OFF_WAKE_LOCK, "OzoraConnect:ear");
                proximity.acquire(4 * 60 * 60 * 1000L);
            }
        } else {
            releaseProximity();
        }
    }

    private void releaseProximity() {
        if (proximity != null && proximity.isHeld()) proximity.release();
        proximity = null;
    }

    @SuppressWarnings("deprecation")
    private void startRinging() {
        AudioManager am = (AudioManager) getSystemService(Context.AUDIO_SERVICE);
        Vibrator v = (Vibrator) getSystemService(Context.VIBRATOR_SERVICE);
        if (v != null && am.getRingerMode() != AudioManager.RINGER_MODE_SILENT) {
            v.vibrate(VibrationEffect.createWaveform(new long[]{0, 600, 900}, 0),
                    new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_NOTIFICATION_RINGTONE).build());
        }
        if (am.getRingerMode() != AudioManager.RINGER_MODE_NORMAL) return;
        ringtone = RingtoneManager.getRingtone(this, RingtoneManager.getDefaultUri(RingtoneManager.TYPE_RINGTONE));
        if (ringtone == null) return;
        if (Build.VERSION.SDK_INT >= 28) ringtone.setLooping(true);
        ringtone.play();
    }

    @SuppressWarnings("deprecation")
    private void stopRinging() {
        Vibrator v = (Vibrator) getSystemService(Context.VIBRATOR_SERVICE);
        if (v != null) v.cancel();
        if (ringtone != null) ringtone.stop();
        ringtone = null;
    }
}
