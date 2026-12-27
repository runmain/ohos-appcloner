package com.appcloner.dockpadding.runtime;

import android.app.Activity;
import android.app.Application;
import android.os.Bundle;
import android.util.Log;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import com.appcloner.dockpadding.core.DockPaddingMath;
import java.lang.ref.WeakReference;
import java.util.WeakHashMap;

/** API 28 public APIs only; one lifecycle callback and one layout listener per window. */
public final class DockPaddingRuntime implements Application.ActivityLifecycleCallbacks, View.OnLayoutChangeListener {
    private static final WeakHashMap<View, DockPaddingRuntime> BINDINGS = new WeakHashMap<>();
    private static final WeakHashMap<Application, Boolean> INSTALLED = new WeakHashMap<>();
    private static final DockPaddingRuntime LIFECYCLE = new DockPaddingRuntime();
    private static volatile int ratioTenths;

    private final WeakReference<ViewGroup> content;
    private final int left0;
    private final int top0;
    private final int right0;
    private final int bottom0;
    private int ratio = 100;
    private int lastHeight = -1;
    private int lastRatio = -1;

    private DockPaddingRuntime() {
        content = new WeakReference<>(null);
        left0 = top0 = right0 = bottom0 = 0;
    }

    private DockPaddingRuntime(ViewGroup root, int ratioTenths) {
        content = new WeakReference<>(root);
        left0 = root.getPaddingLeft();
        top0 = root.getPaddingTop();
        right0 = root.getPaddingRight();
        bottom0 = root.getPaddingBottom();
        ratio = ratioTenths;
    }

    public static void install(Application application, int ratioTenths) {
        if (application == null || ratioTenths < 0 || ratioTenths > 999) { return; }
        SignatureCompatibilityRuntime.install(application);
        DockPaddingRuntime.ratioTenths = ratioTenths;
        synchronized (INSTALLED) {
            if (INSTALLED.containsKey(application)) { return; }
            INSTALLED.put(application, Boolean.TRUE);
        }
        application.registerActivityLifecycleCallbacks(LIFECYCLE);
    }

    public static void attach(Activity activity, int ratioTenths) {
        if (activity == null || ratioTenths < 0 || ratioTenths > 999) { return; }
        SignatureCompatibilityRuntime.install(activity.getApplication());
        Window window = activity.getWindow();
        if (window == null) { return; }
        View decor = window.getDecorView();
        if (decor == null) { return; }
        View root = activity.findViewById(android.R.id.content);
        if (!(root instanceof ViewGroup)) { return; }
        DockPaddingRuntime binding;
        synchronized (BINDINGS) {
            binding = BINDINGS.get(decor);
            if (binding == null || binding.content.get() != root) {
                if (binding != null) { decor.removeOnLayoutChangeListener(binding); }
                binding = new DockPaddingRuntime((ViewGroup) root, ratioTenths);
                BINDINGS.put(decor, binding);
                decor.addOnLayoutChangeListener(binding);
            }
        }
        binding.ratio = ratioTenths;
        binding.apply(decor);
    }

    private void apply(View decor) {
        ViewGroup root = content.get();
        if (root == null) { decor.removeOnLayoutChangeListener(this); return; }
        int height = decor.getHeight();
        int bottom = bottom0 + DockPaddingMath.extra(height, ratio);
        if (root.getPaddingLeft() != left0 || root.getPaddingTop() != top0 ||
            root.getPaddingRight() != right0 || root.getPaddingBottom() != bottom) {
            root.setPadding(left0, top0, right0, bottom);
        }
        if (lastHeight != height || lastRatio != ratio) {
            Log.d("DockPadding", "height=" + height + " ratioTenths=" + ratio +
                  " baseBottom=" + bottom0 + " bottom=" + bottom);
            lastHeight = height;
            lastRatio = ratio;
        }
    }

    @Override public void onLayoutChange(View v, int left, int top, int right, int bottom,
                                         int oldLeft, int oldTop, int oldRight, int oldBottom) {
        apply(v);
    }

    @Override public void onActivityCreated(Activity activity, Bundle savedInstanceState) { }
    @Override public void onActivityStarted(Activity activity) { }

    @Override public void onActivityResumed(Activity activity) {
        attach(activity, ratioTenths);
    }

    @Override public void onActivityPaused(Activity activity) { }
    @Override public void onActivityStopped(Activity activity) { }
    @Override public void onActivitySaveInstanceState(Activity activity, Bundle outState) { }

    @Override public void onActivityDestroyed(Activity activity) {
        Window window = activity.getWindow();
        if (window == null) { return; }
        View decor = window.getDecorView();
        if (decor == null) { return; }
        DockPaddingRuntime binding;
        synchronized (BINDINGS) { binding = BINDINGS.remove(decor); }
        if (binding != null) { decor.removeOnLayoutChangeListener(binding); }
    }
}
