package com.appcloner.parity;

import android.app.*;
import android.content.Intent;
import android.location.*;
import android.os.*;
import android.util.Log;

public final class LocationProbe extends Service implements LocationListener {
    private LocationManager location;
    @Override public IBinder onBind(Intent intent) { return null; }
    @Override public int onStartCommand(Intent intent, int flags, int id) {
        NotificationManager manager = getSystemService(NotificationManager.class);
        manager.createNotificationChannel(new NotificationChannel("gps", "GPS probe", NotificationManager.IMPORTANCE_LOW));
        try {
            startForeground(1, new Notification.Builder(this, "gps").setSmallIcon(android.R.drawable.ic_menu_mylocation)
                .setContentTitle("Parity Lab GPS").build());
            location = getSystemService(LocationManager.class);
            location.requestLocationUpdates(LocationManager.GPS_PROVIDER, 0, 0, this);
            Log.i("ParityLab", "service:started");
        } catch (RuntimeException denied) { Log.i("ParityLab", "service:unavailable"); stopSelf(); }
        return START_NOT_STICKY;
    }
    @Override public void onLocationChanged(Location value) {
        if (Math.abs(value.getLatitude() - 31.0) < 0.001 && Math.abs(value.getLongitude() - 121.0) < 0.001)
            Log.i("ParityLab", "gps:sampleA");
        if (Math.abs(value.getLatitude() - 32.0) < 0.001 && Math.abs(value.getLongitude() - 120.0) < 0.001)
            Log.i("ParityLab", "gps:sampleB");
    }
    @Override public void onProviderEnabled(String name) {}
    @Override public void onProviderDisabled(String name) {}
    @Override public void onStatusChanged(String name, int status, Bundle extras) {}
    @Override public void onDestroy() {
        if (location != null) location.removeUpdates(this);
        super.onDestroy();
    }
}
