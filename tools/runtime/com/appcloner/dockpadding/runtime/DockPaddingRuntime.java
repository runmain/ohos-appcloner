package com.appcloner.dockpadding.runtime;

import android.app.Activity;
import android.util.Log;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import com.appcloner.dockpadding.core.DockPaddingMath;
import java.lang.ref.WeakReference;
import java.util.WeakHashMap;

/** API 28 public APIs only; one listener object, no synthetic helper classes. */
public final class DockPaddingRuntime implements View.OnLayoutChangeListener {
    private static final WeakHashMap<View, DockPaddingRuntime> BINDINGS = new WeakHashMap<>();
    private final WeakReference<ViewGroup> content;
    private final int left0;
    private final int top0;
    private final int right0;
    private final int bottom0;
    private int ratioTenths;
    private int lastHeight = -1;
    private int lastRatio = -1;

    private DockPaddingRuntime(ViewGroup root, int ratio) {
        content = new WeakReference<>(root);
        left0 = root.getPaddingLeft();
        top0 = root.getPaddingTop();
        right0 = root.getPaddingRight();
        bottom0 = root.getPaddingBottom();
        ratioTenths = ratio;
    }

    public static void attach(Activity activity, int ratioTenths) {
        if (activity == null || ratioTenths < 0 || ratioTenths > 999) { return; }
        Window window = activity.getWindow();
        if (window == null) { return; }
        View decor = window.getDecorView();
        if (decor == null) { return; }
        View root = activity.findViewById(android.R.id.content);
        if (!(root instanceof ViewGroup)) { return; }
        DockPaddingRuntime binding = BINDINGS.get(decor);
        if (binding == null || binding.content.get() != root) {
            if (binding != null) { decor.removeOnLayoutChangeListener(binding); }
            binding = new DockPaddingRuntime((ViewGroup) root, ratioTenths);
            BINDINGS.put(decor, binding);
            decor.addOnLayoutChangeListener(binding);
        }
        binding.ratioTenths = ratioTenths;
        binding.apply(decor);
    }

    private void apply(View decor) {
        ViewGroup root = content.get();
        if (root == null) { decor.removeOnLayoutChangeListener(this); return; }
        int height = decor.getHeight();
        int bottom = bottom0 + DockPaddingMath.extra(height, ratioTenths);
        if (root.getPaddingLeft() != left0 || root.getPaddingTop() != top0 ||
            root.getPaddingRight() != right0 || root.getPaddingBottom() != bottom) {
            root.setPadding(left0, top0, right0, bottom);
        }
        if (lastHeight != height || lastRatio != ratioTenths) {
            Log.d("DockPadding", "height=" + height + " ratioTenths=" + ratioTenths +
                  " baseBottom=" + bottom0 + " bottom=" + bottom);
            lastHeight = height;
            lastRatio = ratioTenths;
        }
    }

    @Override public void onLayoutChange(View v, int left, int top, int right, int bottom,
                                         int oldLeft, int oldTop, int oldRight, int oldBottom) {
        apply(v);
    }
}
