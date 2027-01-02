// SPDX-License-Identifier: Apache-2.0
package ai.depz.camera.unity;

import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.hardware.usb.UsbConstants;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbDeviceConnection;
import android.hardware.usb.UsbManager;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.Set;

/**
 * The USB side of DepzAndroidCameras.cs: which cameras are plugged in, the user's permission for
 * each, and their descriptors. Everything runs on Android's main thread, the listener's calls too.
 */
public final class DepzUsb extends BroadcastReceiver {
    /** What the C# side hears. */
    public interface Listener {
        /** A camera came or went: look again. */
        void changed();
        /** The user is being asked whether the app may use the camera at node. */
        void asking(String node);
        /** The user said no (not asked again until the camera is plugged in anew or the program asks), or
         *  Android did not open it. */
        void refused(String node);
        /** The camera's descriptor, open during this call only. */
        void opened(String node, int fd);
        /** The camera at node is gone. */
        void gone(String node);
    }

    private static final int VENDOR = 0x1bcf;

    private final Context app;
    private final UsbManager usb;
    private final Listener listener;
    private final String permission;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final Set<String> asked = new HashSet<>();     // the question is on the screen
    private final Set<String> refused = new HashSet<>();
    private final Set<String> handed = new HashSet<>();    // opened, or tried in vain: once per plugging in
    private boolean running = true;

    public DepzUsb(Context context, Listener listener) {
        app = context.getApplicationContext();
        usb = (UsbManager) app.getSystemService(Context.USB_SERVICE);
        this.listener = listener;
        permission = app.getPackageName() + ".DEPZ_USB_PERMISSION";
        IntentFilter filter = new IntentFilter(permission);
        filter.addAction(UsbManager.ACTION_USB_DEVICE_ATTACHED);
        filter.addAction(UsbManager.ACTION_USB_DEVICE_DETACHED);
        if (Build.VERSION.SDK_INT >= 33) app.registerReceiver(this, filter, Context.RECEIVER_NOT_EXPORTED);
        else app.registerReceiver(this, filter);
    }

    /** Whether a camera is plugged in, allowed or not. */
    public boolean attached() {
        for (UsbDevice d : usb.getDeviceList().values()) if (isCamera(d)) return true;
        return false;
    }

    /** Opens the cameras the app may use and asks for the others, one question at a time; the app
     *  has the CAMERA permission (without it Android refuses a camera and asks nobody). again: also
     *  the ones the user refused. */
    public void look(final boolean again) {
        main.post(() -> {
            if (again) refused.clear();
            look();
        });
    }

    public void stop() {
        main.post(() -> {
            if (!running) return;
            running = false;
            app.unregisterReceiver(this);
        });
    }

    @Override public void onReceive(Context context, Intent intent) {
        if (!running) return;
        UsbDevice d = device(intent);
        if (d == null || !isCamera(d)) return;
        String node = d.getDeviceName();
        if (permission.equals(intent.getAction())) {
            asked.remove(node);
            // the answer as the system keeps it, not as the message says it
            if (!usb.hasPermission(d) && usb.getDeviceList().containsKey(node)) {
                refused.add(node);
                listener.refused(node);
            }
            look();
        } else if (UsbManager.ACTION_USB_DEVICE_DETACHED.equals(intent.getAction())) {
            forget(node);
            listener.changed();
        } else {
            listener.changed();
        }
    }

    private void look() {
        if (!running) return;
        for (String node : new ArrayList<>(handed))      // gone while the app could not hear of it
            if (!usb.getDeviceList().containsKey(node)) forget(node);
        asked.retainAll(usb.getDeviceList().keySet());
        refused.retainAll(usb.getDeviceList().keySet());
        for (UsbDevice d : usb.getDeviceList().values()) {
            String node = d.getDeviceName();
            if (!isCamera(d) || handed.contains(node)) continue;
            if (usb.hasPermission(d)) open(d);
            else if (asked.isEmpty() && !refused.contains(node)) ask(d);
        }
    }

    private void ask(UsbDevice d) {
        asked.add(d.getDeviceName());
        listener.asking(d.getDeviceName());
        // mutable: the system adds the device and the answer; to this app alone
        usb.requestPermission(d, PendingIntent.getBroadcast(app, d.getDeviceId(),
            new Intent(permission).setPackage(app.getPackageName()), PendingIntent.FLAG_MUTABLE));
    }

    private void open(UsbDevice d) {
        String node = d.getDeviceName();
        refused.remove(node);
        asked.remove(node);
        UsbDeviceConnection c = usb.openDevice(d);
        if (c == null) {                                 // gone, or another app has it: the next look tries again
            listener.refused(node);
            return;
        }
        handed.add(node);
        try {
            listener.opened(node, c.getFileDescriptor());
        } finally {
            c.close();                                   // the SDK has its own duplicate
        }
    }

    private void forget(String node) {
        asked.remove(node);
        refused.remove(node);
        if (handed.remove(node)) listener.gone(node);
    }

    /** DEPZ's vendor id and a USB video interface. */
    private static boolean isCamera(UsbDevice d) {
        if (d.getVendorId() != VENDOR) return false;
        for (int i = 0; i < d.getInterfaceCount(); i++)
            if (d.getInterface(i).getInterfaceClass() == UsbConstants.USB_CLASS_VIDEO) return true;
        return false;
    }

    @SuppressWarnings("deprecation")
    private static UsbDevice device(Intent intent) {
        return Build.VERSION.SDK_INT >= 33 ? intent.getParcelableExtra(UsbManager.EXTRA_DEVICE, UsbDevice.class)
            : (UsbDevice) intent.getParcelableExtra(UsbManager.EXTRA_DEVICE);
    }
}
