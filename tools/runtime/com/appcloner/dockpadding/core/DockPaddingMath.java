package com.appcloner.dockpadding.core;

public final class DockPaddingMath {
    private DockPaddingMath() { }
    public static int extra(int height, int ratioTenths) {
        if (ratioTenths < 0 || ratioTenths > 999) {
            throw new IllegalArgumentException("ratioTenths must be 0..999");
        }
        if (height <= 0 || ratioTenths == 0) { return 0; }
        return (int) (((long) height * ratioTenths + 500L) / 1000L);
    }
}
