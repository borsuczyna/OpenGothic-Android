package org.opengothic.app;

import java.io.IOException;
import java.net.HttpURLConnection;
import java.net.URL;
import java.security.GeneralSecurityException;
import java.security.KeyStore;
import java.security.MessageDigest;
import java.security.cert.CertificateException;
import java.security.cert.X509Certificate;
import java.util.Locale;

import javax.net.ssl.HostnameVerifier;
import javax.net.ssl.HttpsURLConnection;
import javax.net.ssl.SSLContext;
import javax.net.ssl.SSLPeerUnverifiedException;
import javax.net.ssl.SSLSession;
import javax.net.ssl.SSLSocketFactory;
import javax.net.ssl.TrustManager;
import javax.net.ssl.TrustManagerFactory;
import javax.net.ssl.X509TrustManager;

/**
 * The main file server of Spine. requestProjectFiles gives two: "Fileserver" (https://144.91.74.249/mods/) and
 * "FallbackFileserver" (https://clockwork-origins.de/Gothic/downloads/mods/). The app takes the fallback, the one with a name and
 * a certificate that the system trusts, but some files are on the main server only (Xeres' Return: Data/modvdf/Xeres_*.mod.z,
 * Odyssee: Data/Odyssee_Achievements.mod.z; 404 on the fallback, 200 on the main one, 30.11.2026).
 *
 * The main server has a certificate that it signed itself, made for its IP and expired in 2022: the system refuses it. Here exactly
 * that certificate is accepted (its SHA-256), or one that the system trusts; nothing else. What comes from it is checked
 * by the SHA-512 of the list of the files, which comes from the API of Spine over a trusted connection: a file without a hash in
 * the list is not taken from this server at all ({@link #usable}).
 */
final class SpineMirror {
    /** SHA-256 of the certificate of https://144.91.74.249 (CN=144.91.74.249, O=Clockwork Origins, May 2021 - May 2022). */
    static final String PINNED_SHA256 = "597530edd2229c1c781b592502756d9101524ad14dc72e841c33358e957adab0";

    private static String primary = "";
    private static String fallback = "";
    private static SSLSocketFactory factory;

    private SpineMirror() {
    }

    /** The two servers of the last list of files (SpineApi.files). */
    static synchronized void servers(String main, String fallbackServer) {
        primary = slash(main);
        fallback = slash(fallbackServer);
    }

    private static String slash(String s) {
        if (s == null || s.isEmpty() || !s.startsWith("https://"))
            return "";
        return s.endsWith("/") ? s : s + "/";
    }

    /** The same file on the main server, or null (the address is not one of the fallback, or the servers are the same). */
    static synchronized String onPrimary(String url) {
        if (primary.isEmpty() || fallback.isEmpty() || primary.equals(fallback) || !url.startsWith(fallback))
            return null;
        return primary + url.substring(fallback.length());
    }

    /** Only a file with a hash in the list is taken from the main server. */
    static boolean usable(SpineApi.Entry entry) {
        return entry != null && entry.hash != null && !entry.hash.isEmpty();
    }

    /** A connection to an address of the main server, with the pinned certificate. */
    static HttpURLConnection open(String url) throws IOException {
        final String host;
        synchronized (SpineMirror.class) {
            if (primary.isEmpty() || !url.startsWith(primary))
                throw new IOException("Not the file server of Spine: " + url);
            host = new URL(primary).getHost();
        }
        HttpsURLConnection c = (HttpsURLConnection) new URL(url).openConnection();
        c.setSSLSocketFactory(factory());
        final HostnameVerifier system = HttpsURLConnection.getDefaultHostnameVerifier();
        c.setHostnameVerifier(new HostnameVerifier() {
            @Override
            public boolean verify(String name, SSLSession session) {
                // the certificate was checked by the trust manager: the pinned one is for this host only
                if (name.equalsIgnoreCase(host) && pinned(session))
                    return true;
                return system.verify(name, session);
            }
        });
        return c;
    }

    private static boolean pinned(SSLSession session) {
        try {
            java.security.cert.Certificate[] chain = session.getPeerCertificates();
            return chain.length > 0 && chain[0] instanceof X509Certificate && isPinned((X509Certificate) chain[0]);
        } catch (SSLPeerUnverifiedException e) {
            return false;
        }
    }

    static boolean isPinned(X509Certificate cert) {
        try {
            byte[] d = MessageDigest.getInstance("SHA-256").digest(cert.getEncoded());
            StringBuilder b = new StringBuilder(d.length * 2);
            for (byte x : d)
                b.append(String.format(Locale.ROOT, "%02x", x & 0xff));
            return b.toString().equals(PINNED_SHA256);
        } catch (GeneralSecurityException e) {
            return false;
        }
    }

    private static synchronized SSLSocketFactory factory() throws IOException {
        if (factory != null)
            return factory;
        try {
            TrustManagerFactory tmf = TrustManagerFactory.getInstance(TrustManagerFactory.getDefaultAlgorithm());
            tmf.init((KeyStore) null);
            X509TrustManager found = null;
            for (TrustManager t : tmf.getTrustManagers())
                if (t instanceof X509TrustManager)
                    found = (X509TrustManager) t;
            final X509TrustManager system = found;
            X509TrustManager pinnedOrSystem = new X509TrustManager() {
                @Override
                public void checkClientTrusted(X509Certificate[] chain, String authType) throws CertificateException {
                    throw new CertificateException("No client certificates");
                }

                @Override
                public void checkServerTrusted(X509Certificate[] chain, String authType) throws CertificateException {
                    if (chain != null && chain.length > 0 && isPinned(chain[0]))
                        return;   // the certificate of the main server of Spine, also expired
                    if (system == null)
                        throw new CertificateException("Not the certificate of the file server of Spine");
                    system.checkServerTrusted(chain, authType);
                }

                @Override
                public X509Certificate[] getAcceptedIssuers() {
                    return system != null ? system.getAcceptedIssuers() : new X509Certificate[0];
                }
            };
            SSLContext ctx = SSLContext.getInstance("TLS");
            ctx.init(null, new TrustManager[] {pinnedOrSystem}, null);
            factory = ctx.getSocketFactory();
            return factory;
        } catch (GeneralSecurityException e) {
            throw new IOException("TLS: " + e, e);
        }
    }
}
