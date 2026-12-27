package com.appcloner.dockpadding.runtime;

import android.content.Context;
import android.content.pm.PackageInfo;
import android.content.pm.Signature;
import android.content.pm.SigningInfo;
import android.os.Build;
import android.os.Parcel;
import android.util.Log;
import java.io.InputStream;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationHandler;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Proxy;
import java.security.MessageDigest;
import java.security.cert.Certificate;
import java.security.cert.CertificateFactory;
import java.util.ArrayList;
import java.util.Collection;
import java.util.List;

/**
 * Runtime compatibility layer for APKs re-signed with this tool's key.
 *
 * <p>Android 9 (API 28) replaced the deprecated {@code GET_SIGNATURES} /
 * {@code PackageInfo.signatures} query with {@code GET_SIGNING_CERTIFICATES} /
 * {@code PackageInfo.signingInfo}. This handler answers both public query paths
 * (and {@code PackageManager.hasSigningCertificate}) with the source APK's
 * signing certificate, which the native pipeline copies into a private asset.
 * Only public SDK types and APIs are used to build the returned values: the
 * {@link SigningInfo} instance is decoded through its public
 * {@code Parcelable.Creator} from the framework's own parcel format.
 */
@SuppressWarnings("deprecation")
public final class SignatureCompatibilityRuntime implements InvocationHandler {
    private static final String TAG = "DockPadding";
    private static final String CERT_ASSET = "dockpadding/original_cert.rsa";
    private static final int SCHEME_V2 = 2;
    private static final int CERT_INPUT_RAW_X509 = 0;
    private static final int CERT_INPUT_SHA256 = 1;
    private static final Object LOCK = new Object();

    private static volatile boolean installed;
    private static volatile boolean served;
    private static volatile Signature[] sourceSignatures;
    private static volatile SigningInfo sourceSigningInfo;
    private static volatile List<byte[]> sourceCertificates;
    private static volatile String packageName;

    private final Object originalPackageManager;

    private SignatureCompatibilityRuntime(Object originalPackageManager) {
        this.originalPackageManager = originalPackageManager;
    }

    /** Installs the proxy once. Safe to call from Application.attachBaseContext/onCreate. */
    public static void install(Context context) {
        if (context == null || installed) { return; }
        synchronized (LOCK) {
            if (installed) { return; }
            try {
                Context appContext = context.getApplicationContext();
                if (appContext == null) { appContext = context; }
                if (!loadCertificates(appContext)) { return; }
                packageName = appContext.getPackageName();
                Object manager = appContext.getPackageManager();
                if (manager == null) { return; }
                Field field = findField(manager.getClass(), "mPM");
                if (field == null) { return; }
                field.setAccessible(true);
                Object original = field.get(manager);
                if (original == null) { return; }
                if (!Proxy.isProxyClass(original.getClass())) {
                    Class<?> ipm = Class.forName("android.content.pm.IPackageManager");
                    Object proxy = Proxy.newProxyInstance(ipm.getClassLoader(),
                            new Class<?>[]{ipm}, new SignatureCompatibilityRuntime(original));
                    field.set(manager, proxy);
                    setStaticField("android.app.ActivityThread", "sPackageManager", proxy);
                }
                installed = true;
                Log.d(TAG, "signature compatibility installed signingInfo="
                        + (sourceSigningInfo != null));
            } catch (Throwable t) {
                Log.w(TAG, "signature compatibility install failed", t);
            }
        }
    }

    private static Field findField(Class<?> type, String name) {
        for (Class<?> current = type; current != null; current = current.getSuperclass()) {
            try {
                return current.getDeclaredField(name);
            } catch (NoSuchFieldException ignored) {
                // Walk up to the superclass.
            }
        }
        return null;
    }

    private static void setStaticField(String className, String name, Object value) {
        try {
            Class<?> type = Class.forName(className);
            Field field = type.getDeclaredField(name);
            field.setAccessible(true);
            field.set(null, value);
        } catch (Throwable t) {
            Log.w(TAG, "sPackageManager update failed", t);
        }
    }

    private static boolean loadCertificates(Context context) {
        if (sourceSignatures != null) { return true; }
        try (InputStream input = context.getAssets().open(CERT_ASSET)) {
            CertificateFactory factory = CertificateFactory.getInstance("X.509");
            Collection<? extends Certificate> certificates = factory.generateCertificates(input);
            if (certificates == null || certificates.isEmpty()) { return false; }
            Signature[] signatures = new Signature[certificates.size()];
            List<byte[]> encoded = new ArrayList<>(certificates.size());
            int index = 0;
            for (Certificate certificate : certificates) {
                byte[] bytes = certificate.getEncoded();
                encoded.add(bytes);
                signatures[index++] = new Signature(bytes);
            }
            sourceSignatures = signatures;
            sourceCertificates = encoded;
            sourceSigningInfo = buildSigningInfo(signatures);
            return true;
        } catch (Throwable t) {
            Log.w(TAG, "source certificate load failed", t);
            return false;
        }
    }

    /**
     * Builds a {@link SigningInfo} from public Android 9+ APIs only. The public
     * {@code SigningInfo.CREATOR} decodes the same parcel layout that the
     * framework writes for {@code PackageParser.SigningDetails} /
     * {@code SigningDetails}: unknown flag, signatures, scheme version,
     * public keys (null), past certificates (null), past flags (API 28-33).
     */
    private static SigningInfo buildSigningInfo(Signature[] signatures) {
        if (Build.VERSION.SDK_INT < 28 || signatures.length == 0) { return null; }
        Parcel parcel = Parcel.obtain();
        try {
            parcel.writeInt(0); // SigningDetails.isUnknown = false (writeBoolean(false))
            parcel.writeTypedArray(signatures, 0);
            parcel.writeInt(SCHEME_V2);
            parcel.writeInt(-1); // publicKeys = null
            parcel.writeInt(-1); // pastSigningCertificates = null
            parcel.writeInt(-1); // pastSigningCertificatesFlags = null (read by API 28-33)
            parcel.setDataPosition(0);
            return SigningInfo.CREATOR.createFromParcel(parcel);
        } catch (Throwable t) {
            Log.w(TAG, "SigningInfo construction failed", t);
            return null;
        } finally {
            parcel.recycle();
        }
    }

    private static boolean matchesCertificate(byte[] certificate, int type) {
        List<byte[]> originals = sourceCertificates;
        if (originals == null || certificate == null) { return false; }
        try {
            for (byte[] original : originals) {
                if (type == CERT_INPUT_RAW_X509 && MessageDigest.isEqual(original, certificate)) {
                    return true;
                }
                if (type == CERT_INPUT_SHA256) {
                    byte[] digest = MessageDigest.getInstance("SHA-256").digest(original);
                    if (MessageDigest.isEqual(digest, certificate)) { return true; }
                }
            }
        } catch (Throwable ignored) {
            // Fall through to the original package manager result.
        }
        return false;
    }

    @Override
    public Object invoke(Object proxy, Method method, Object[] args) throws Throwable {
        String name = method.getName();
        if (packageName != null && args != null) {
            if ("hasSigningCertificate".equals(name) && args.length >= 3
                    && packageName.equals(args[0]) && args[1] instanceof byte[]
                    && args[2] instanceof Integer
                    && matchesCertificate((byte[]) args[1], (Integer) args[2])) {
                return Boolean.TRUE;
            }
        }
        Object result;
        try {
            result = method.invoke(originalPackageManager, args);
        } catch (InvocationTargetException e) {
            throw e.getCause();
        }
        if (result instanceof PackageInfo) {
            PackageInfo info = (PackageInfo) result;
            if (packageName != null && packageName.equals(info.packageName)) {
                Signature[] original = sourceSignatures;
                if (original != null) {
                    if (info.signatures != null) {
                        info.signatures = original.clone();
                    }
                    if (Build.VERSION.SDK_INT >= 28 && info.signingInfo != null
                            && sourceSigningInfo != null) {
                        info.signingInfo = sourceSigningInfo;
                    }
                    if (!served) {
                        served = true;
                        Log.d(TAG, "signature query served source certificate");
                    }
                }
            }
        }
        return result;
    }
}
