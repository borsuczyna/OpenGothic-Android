package org.opengothic.app;

import in.dragonbra.javasteam.depotdownloader.DepotDownloader;
import in.dragonbra.javasteam.depotdownloader.IDownloadListener;
import in.dragonbra.javasteam.depotdownloader.data.AppItem;
import in.dragonbra.javasteam.depotdownloader.data.DownloadItem;
import in.dragonbra.javasteam.enums.EResult;
import in.dragonbra.javasteam.protobufs.steamclient.SteammessagesAuthSteamclient.CAuthentication_AllowedConfirmation;
import in.dragonbra.javasteam.protobufs.steamclient.SteammessagesAuthSteamclient.EAuthSessionGuardType;
import in.dragonbra.javasteam.steam.authentication.AuthPollResult;
import in.dragonbra.javasteam.steam.authentication.AuthSession;
import in.dragonbra.javasteam.steam.authentication.AuthSessionDetails;
import in.dragonbra.javasteam.steam.authentication.AuthenticationException;
import in.dragonbra.javasteam.steam.authentication.CredentialsAuthSession;
import in.dragonbra.javasteam.steam.handlers.steamapps.License;
import in.dragonbra.javasteam.steam.handlers.steamapps.PICSProductInfo;
import in.dragonbra.javasteam.steam.handlers.steamapps.PICSRequest;
import in.dragonbra.javasteam.steam.handlers.steamapps.SteamApps;
import in.dragonbra.javasteam.steam.handlers.steamapps.callback.LicenseListCallback;
import in.dragonbra.javasteam.steam.handlers.steamapps.callback.PICSProductInfoCallback;
import in.dragonbra.javasteam.steam.handlers.steamuser.LogOnDetails;
import in.dragonbra.javasteam.steam.handlers.steamuser.SteamUser;
import in.dragonbra.javasteam.steam.handlers.steamuser.callback.LoggedOffCallback;
import in.dragonbra.javasteam.steam.handlers.steamuser.callback.LoggedOnCallback;
import in.dragonbra.javasteam.steam.steamclient.AsyncJobFailedException;
import in.dragonbra.javasteam.steam.steamclient.SteamClient;
import in.dragonbra.javasteam.steam.steamclient.callbackmgr.CallbackManager;
import in.dragonbra.javasteam.steam.steamclient.callbacks.ConnectedCallback;
import in.dragonbra.javasteam.steam.steamclient.callbacks.DisconnectedCallback;
import in.dragonbra.javasteam.steam.steamclient.configuration.SteamConfiguration;
import in.dragonbra.javasteam.types.KeyValue;

import android.util.Log;

import org.bouncycastle.jce.provider.BouncyCastleProvider;

import java.io.Closeable;
import java.io.IOException;
import java.security.SecureRandom;
import java.security.Security;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.Callable;
import java.util.concurrent.CancellationException;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.TimeoutException;

/**
 * One connection to Steam: the login (the password and Steam Guard, or the session that was kept), the games of the account
 * and the download of a game. It is the client of the game itself, as the program of Steam is, not the web site:
 * only a session of this kind is allowed to download the content. Every method blocks, so they belong to a thread of their own.
 * The library is JavaSteam (MIT), it needs Android 8 (java.time).
 */
final class SteamSession implements Closeable {
    private static final String TAG = "OpenGothic/Steam";

    static {
        // JavaSteam asks for the provider "BC" by name (SHA-1, AES of the content). Android has a "BC" of its own with the
        // algorithms taken out and a provider of a name that is taken is not added, so the old one has to go first.
        // The provider goes to the END of the list: JavaSteam finds it by the name. At the first place it would take the
        // keystores and the certificates of the whole application, and the TLS of everything else (Spine, the update) failed
        // with "NoSuchAlgorithmException: Error constructing implementation (algorithm: Default ..." until the application was closed.
        // The TLS of the application (the default SSLContext and the default factory of HttpsURLConnection) is made once and kept for
        // the whole process. It has to be made while the providers are still the ones of the system and while there is memory:
        // a failure here is kept too ("NoSuchAlgorithmException: Error constructing implementation (algorithm: Default ...") and
        // every download from Spine fails until the application is closed.
        Tls.ensure();
        Security.removeProvider("BC");
        Security.addProvider(new BouncyCastleProvider());
    }

    /** What the player has to be asked for. The answers are given from any thread. */
    interface Prompt {
        /** The code of Steam Guard from the app of Steam or from the e-mail. Complete it with null to give up. */
        void code(boolean email, String emailHint, boolean previousWasWrong, CompletableFuture<String> answer);

        /** Steam waits until the login is approved in the app of Steam: only to tell the player. again: a new request, the last one has ended. */
        void approve(boolean again);
    }

    interface Progress {
        void status(String text);

        /** The bytes that are done and the size of the whole game (0 when it is not known). */
        void bytes(long done, long total);
    }

    static final class Failure extends Exception {
        /** The session has ended or the password is not right: the player has to sign in again. */
        final boolean signIn;

        /** The connection was lost or silent: the same question may work with a new one. */
        final boolean lost;

        Failure(String message, boolean signIn) {
            this(message, signIn, false);
        }

        Failure(String message, boolean signIn, boolean lost) {
            super(message);
            this.signIn = signIn;
            this.lost = lost;
        }
    }

    static final class Login {
        String account;
        String refreshToken;
        String steamId;
    }

    /** The time that the player has for the app of Steam, and how many times a request that Steam has ended is made again in it. */
    private static final long LOGIN_TIME = 30 * 60 * 1000L;
    private static final int RENEWALS = 5;

    private final SteamClient client;
    private final CallbackManager manager;
    private final SteamUser user;
    private final SteamApps apps;
    private final List<Closeable> subscriptions = new ArrayList<>();

    private volatile boolean running = true;
    private volatile boolean closing;
    private Thread pump;

    private volatile CompletableFuture<Void> connected = new CompletableFuture<>();
    private volatile CompletableFuture<LoggedOnCallback> loggedOn = new CompletableFuture<>();
    private volatile CompletableFuture<List<License>> licenses = new CompletableFuture<>();
    private volatile CompletableFuture<Void> picsDone;
    private final Map<Integer, PICSProductInfo> packages = new java.util.concurrent.ConcurrentHashMap<>();
    private volatile DepotDownloader downloader;

    /**
     * How many times the download ran out of memory in this process: every time the next try takes fewer chunks at the same time.
     * The library keeps the chunks in the memory (up to 64 packed and 64 unpacked ones wait between its stages, its buffers can not be
     * changed), so the only thing to turn down is the number of the chunks that are loaded and unpacked at the same time.
     */
    static volatile int memoryStrikes = 0;

    private static final java.util.ArrayDeque<String> memorySamples = new java.util.ArrayDeque<>();

    private static void sampleMemory(long seconds, long done, long total) {
        Runtime rt = Runtime.getRuntime();
        long used = (rt.totalMemory() - rt.freeMemory()) / (1024 * 1024);
        long max  = rt.maxMemory() / (1024 * 1024);
        synchronized (memorySamples) {
            memorySamples.addLast(seconds + " s: heap " + used + " of " + max + " MB, downloaded " + (done / (1024 * 1024)) + " of " + (total / (1024 * 1024)) + " MB");
            while (memorySamples.size() > 60)
                memorySamples.removeFirst();
        }
    }

    /** The last samples of the memory of the download, for the file of the error. */
    static String memoryReport() {
        StringBuilder b = new StringBuilder("memory strikes " + memoryStrikes + ", the last samples:\n");
        synchronized (memorySamples) {
            for (String s : memorySamples)
                b.append("  ").append(s).append('\n');
        }
        return b.toString();
    }
    SteamSession() {
        client = new SteamClient(SteamConfiguration.create(builder -> { }));
        try {
            // a job of the library fails after ten seconds without an answer: a slow network (a phone far from the servers of
            // Steam) is not a failure. The calls here have the time limits of their own.
            client.getJobManager$javasteam().setTimeoutsEnabled(false);
        } catch (Throwable e) {
            Log.w(TAG, "the time limit of the jobs stays: " + e);
        }
        manager = new CallbackManager(client);
        user = client.getHandler(SteamUser.class);
        apps = client.getHandler(SteamApps.class);

        subscriptions.add(manager.subscribe(ConnectedCallback.class, c -> connected.complete(null)));
        subscriptions.add(manager.subscribe(DisconnectedCallback.class, this::onDisconnected));
        subscriptions.add(manager.subscribe(LoggedOnCallback.class, c -> loggedOn.complete(c)));
        subscriptions.add(manager.subscribe(LoggedOffCallback.class, c -> {
            // only a token that is no good means a new login; being replaced by another session of the account is not that
            EResult r = c.getResult();
            boolean again = r == EResult.AccessDenied || r == EResult.InvalidPassword || r == EResult.Expired
                    || r == EResult.InvalidLoginAuthCode || r == EResult.AccountDisabled;
            Log.w(TAG, "logged off: " + r);
            failAll(new Failure(again ? "The session has ended, sign in again." : "Steam has ended the session: " + r + ".", again));
        }));
        subscriptions.add(manager.subscribe(LicenseListCallback.class, c -> {
            if (c.getResult() == EResult.OK)
                licenses.complete(c.getLicenseList());
            else
                licenses.completeExceptionally(new Failure("Steam did not give the list of the licenses.", false));
        }));
        subscriptions.add(manager.subscribe(PICSProductInfoCallback.class, this::onProductInfo));

        pump = new Thread(() -> {
            while (running)
                manager.runWaitCallbacks(1000L);
        }, "steam-callbacks");
        pump.setDaemon(true);
        pump.start();
    }

    // ---- the login

    void connect() throws Failure {
        connected = new CompletableFuture<>();
        client.connect();
        await(connected, 30, "Steam does not answer, check the connection.");
    }

    /** The password goes to Steam encrypted, the library does it. Steam Guard is asked for through the prompt. */
    Login login(String account, String password, String deviceName, final Prompt prompt) throws Failure {
        AuthSessionDetails details = new AuthSessionDetails();
        details.username = account;
        details.password = password;
        details.deviceFriendlyName = deviceName;
        details.persistentSession = true;
        // no authenticator: the library asks through it and gives up at the first question that gets no answer, see approved()

        final long deadline = System.currentTimeMillis() + LOGIN_TIME;
        AuthPollResult result;
        try {
            for (int renewed = 0; ; ++renewed) {
                AuthSession auth = persist(() -> client.getAuthentication().beginAuthSessionViaCredentials(details), 90,
                        Math.min(deadline, System.currentTimeMillis() + 3 * 60 * 1000L));
                try {
                    result = approved(auth, prompt, renewed > 0, deadline);
                    break;
                } catch (AuthenticationException e) {
                    // Steam keeps a request for a few minutes only, its time cannot be changed: ask with a new one
                    EResult r = e.getResult();
                    if ((r != EResult.Expired && r != EResult.FileNotFound) || renewed >= RENEWALS)
                        throw e;
                    Log.i(TAG, "the request of the login has ended (" + r + "), a new one");
                }
            }
        } catch (AuthenticationException e) {
            throw explain(e);
        } catch (CancellationException e) {
            throw new Failure("The login was cancelled.", false);
        }

        Login login = new Login();
        login.account = result.getAccountName();
        login.refreshToken = result.getRefreshToken();
        // the connection may be lost right after the approval too
        for (int attempt = 0; ; ++attempt) {
            try {
                reconnect(System.currentTimeMillis() + 60 * 1000L);
                logOn(login.account, login.refreshToken);
                break;
            } catch (Failure e) {
                if (!e.lost || attempt >= 3 || !running)
                    throw e;
                Log.w(TAG, "the logon got no answer, trying again: " + e.getMessage());
                pause(1000);
            }
        }
        login.steamId = Long.toString(client.getSteamID().convertToUInt64());
        return login;
    }

    /**
     * Waits until the player has approved the login in the app of Steam or has typed the code. The player leaves for another
     * application then, and the system may freeze this one and close its connections: the request belongs to the account and not to
     * the connection, so a lost connection is only made again and the question asked again.
     */
    AuthPollResult approved(AuthSession auth, Prompt prompt, boolean again, long deadline) throws Failure, AuthenticationException {
        List<CAuthentication_AllowedConfirmation> allowed = auth.getAllowedConfirmations();
        EAuthSessionGuardType type = allowed.isEmpty() ? EAuthSessionGuardType.k_EAuthSessionGuardType_Unknown : allowed.get(0).getConfirmationType();
        switch (type) {
            case k_EAuthSessionGuardType_None:
                break;
            case k_EAuthSessionGuardType_DeviceConfirmation:
                prompt.approve(again);
                break;
            case k_EAuthSessionGuardType_DeviceCode:
            case k_EAuthSessionGuardType_EmailCode:
                sendCode((CredentialsAuthSession) auth, type, allowed.get(0).getAssociatedMessage(), prompt, deadline);
                break;
            default:
                throw new Failure("Steam asks for a confirmation that is not supported: " + type + ".", false);
        }

        long interval = Math.max(1000L, (long) (auth.getPollingInterval() * 1000));
        while (true) {
            AuthPollResult result = persist(auth::pollAuthSessionStatus, 20, deadline);
            if (result != null)
                return result;
            pause(interval);
        }
    }

    private void sendCode(CredentialsAuthSession auth, EAuthSessionGuardType type, String email, Prompt prompt, long deadline)
            throws Failure, AuthenticationException {
        boolean mail = type == EAuthSessionGuardType.k_EAuthSessionGuardType_EmailCode;
        for (boolean wrong = false; ; wrong = true) {
            CompletableFuture<String> answer = new CompletableFuture<>();
            prompt.code(mail, mail ? email : null, wrong, answer);
            String code = typed(answer, deadline);
            try {
                persist(() -> auth.sendSteamGuardCode(code, type), 20, deadline);
                return;
            } catch (AuthenticationException e) {
                if (e.getResult() != (mail ? EResult.InvalidLoginAuthCode : EResult.TwoFactorCodeMismatch))
                    throw e;
            }
        }
    }

    private String typed(CompletableFuture<String> answer, long deadline) throws Failure {
        while (true) {
            check(deadline);
            try {
                String code = answer.get(1, TimeUnit.SECONDS);
                if (code == null || code.isEmpty())
                    throw new Failure("The login was cancelled.", false);
                return code;
            } catch (TimeoutException ignored) {
                // the player is still looking for the code
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                throw new Failure("The login was interrupted.", false);
            } catch (ExecutionException e) {
                throw explain(e.getCause() != null ? e.getCause() : e);
            }
        }
    }

    /** Asks Steam until there is an answer: without a connection, or with one that is silent, it connects again. */
    private <T> T persist(Callable<CompletableFuture<T>> question, int seconds, long deadline) throws Failure, AuthenticationException {
        while (true) {
            reconnect(deadline);
            try {
                return question.call().get(seconds, TimeUnit.SECONDS);
            } catch (TimeoutException e) {
                // the connection may be dead without the phone knowing it yet
                Log.w(TAG, "no answer from Steam, connecting again");
                client.disconnect();
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                throw new Failure("The login was interrupted.", false);
            } catch (Exception e) {
                Throwable cause = e instanceof ExecutionException && e.getCause() != null ? e.getCause() : e;
                if (cause instanceof AuthenticationException) {
                    EResult r = ((AuthenticationException) cause).getResult();
                    if (r != EResult.TryAnotherCM && r != EResult.ServiceUnavailable && r != EResult.Timeout && r != EResult.Busy
                            && r != EResult.NoConnection)
                        throw (AuthenticationException) cause;
                    if (r == EResult.TryAnotherCM || r == EResult.NoConnection)
                        client.disconnect();
                } else if (!(cause instanceof AsyncJobFailedException) && !(cause instanceof CancellationException)
                        && !(cause instanceof IOException) && client.isConnected()) {
                    throw explain(cause);
                }
                Log.w(TAG, "the question to Steam failed, asking again: " + cause);
            }
            pause(2000);
        }
    }

    private void reconnect(long deadline) throws Failure {
        while (true) {
            check(deadline);
            if (client.isConnected())
                return;
            try {
                connect();
                Log.i(TAG, "connected again");
                return;
            } catch (Failure e) {
                Log.w(TAG, "no connection yet: " + e.getMessage());
            }
            pause(3000);
        }
    }

    private void check(long deadline) throws Failure {
        if (!running)
            throw new Failure("The login was cancelled.", false);
        if (System.currentTimeMillis() > deadline)
            throw new Failure("Steam did not answer in time. Check the connection and try again.", false);
    }

    private void pause(long ms) throws Failure {
        try {
            Thread.sleep(ms);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            throw new Failure("The login was interrupted.", false);
        }
    }

    /** The session that was kept: no password and no code. */
    Login resume(String account, String refreshToken) throws Failure {
        logOn(account, refreshToken);
        Login login = new Login();
        login.account = account;
        login.refreshToken = refreshToken;
        login.steamId = Long.toString(client.getSteamID().convertToUInt64());
        return login;
    }

    private void logOn(String account, String refreshToken) throws Failure {
        loggedOn = new CompletableFuture<>();
        licenses = new CompletableFuture<>();
        LogOnDetails details = new LogOnDetails();
        details.setUsername(account);
        details.setAccessToken(refreshToken);
        details.setShouldRememberPassword(true);
        // every session has a number of its own, so the screen and a download can be signed in at the same time
        details.setLoginID(new SecureRandom().nextInt(Integer.MAX_VALUE - 1) + 1);
        user.logOn(details);

        LoggedOnCallback r = await(loggedOn, 30, "Steam did not answer the login.");
        Log.i(TAG, "logon: " + r.getResult());
        if (r.getResult() != EResult.OK) {
            boolean again = r.getResult() == EResult.AccessDenied || r.getResult() == EResult.InvalidPassword
                    || r.getResult() == EResult.Expired || r.getResult() == EResult.InvalidLoginAuthCode;
            throw new Failure(again ? "The session has ended, sign in again." : "Steam refused the login: " + r.getResult() + ".", again);
        }
    }

    // ---- the games

    /** Which of the apps the account owns: the licenses are packages, a package lists its apps. */
    Set<Integer> owned(Set<Integer> wanted) throws Failure {
        List<License> list = await(licenses, 30, "Steam did not give the list of the licenses.");
        List<PICSRequest> requests = new ArrayList<>();
        for (License l : list)
            requests.add(new PICSRequest(l.getPackageID(), l.getAccessToken()));

        Set<Integer> ret = new HashSet<>();
        if (requests.isEmpty())
            return ret;

        // the answer comes in parts, every part is a callback
        packages.clear();
        picsDone = new CompletableFuture<>();
        apps.picsGetProductInfo(Collections.<PICSRequest>emptyList(), requests);
        await(picsDone, 60, "Steam did not give the games of the account.");

        for (PICSProductInfo info : packages.values()) {
            KeyValue ids = info.getKeyValues().get("appids");
            if (ids == null)
                continue;
            for (KeyValue id : ids.getChildren()) {
                Integer app = id.asInteger(0);
                if (wanted.contains(app))
                    ret.add(app);
            }
        }
        return ret;
    }

    private void onProductInfo(PICSProductInfoCallback c) {
        packages.putAll(c.getPackages());
        if (!c.isResponsePending() && picsDone != null)
            picsDone.complete(null);
    }

    // ---- the download

    /**
     * The files of the Windows version of the game go to the folder, in the language that was chosen (the name that Steam
     * gives it, "polish"). An interrupted download goes on from what is there. depots: the packages of the version (branch) and of
     * the addons that the player has chosen (SteamApp.select), empty: all that the library finds for the language.
     */
    void download(int appId, java.io.File dir, boolean verify, String language, String branch, List<Integer> depots,
                  final Progress progress) throws Failure {
        List<License> list = await(licenses, 30, "Steam did not give the list of the licenses.");
        final CompletableFuture<Void> done = new CompletableFuture<>();
        final Failure[] failed = {null};

        // the library tells the part of a depot, never the part of the game: the game is the sum of its depots
        final Map<Integer, Long> sizes = new java.util.HashMap<>();
        try {
            SteamApp app = app(appId, false);
            for (SteamApp.Depot depot : app.depots) {
                Long size = depot.sizes.get(branch);
                boolean wanted = depots.isEmpty() ? depot.dlc == 0 && (depot.language.isEmpty() || depot.language.equals(language))
                        : depots.contains(depot.id);
                if (wanted && size != null && size > 0)
                    sizes.put(depot.id, size);
            }
        } catch (Failure e) {
            Log.w(TAG, "sizes of the depots: " + e.getMessage());   // the whole is learned on the way
        }
        Log.i(TAG, "depots of " + appId + " (" + branch + "): " + sizes);
        final Map<Integer, Float> parts = new java.util.HashMap<>();
        final Object lock = new Object();
        final Runnable report = () -> {
            long total = 0, got = 0;
            synchronized (lock) {
                for (Map.Entry<Integer, Long> e : sizes.entrySet()) {
                    total += e.getValue();
                    Float p = parts.get(e.getKey());
                    got += p != null ? (long) (p * e.getValue()) : 0;
                }
            }
            progress.bytes(got, total);
        };

        IDownloadListener listener = new IDownloadListener() {
            @Override
            public void onItemAdded(DownloadItem item) {
            }

            @Override
            public void onDownloadStarted(DownloadItem item) {
                progress.status("Downloading...");
            }

            @Override
            public void onDownloadCompleted(DownloadItem item) {
                done.complete(null);
            }

            @Override
            public void onDownloadFailed(DownloadItem item, Throwable error) {
                failed[0] = new Failure("The download failed: " + String.valueOf(error.getMessage()), false);
                done.complete(null);
            }

            @Override
            public void onStatusUpdate(String message) {
                progress.status(message);
            }

            @Override
            public void onFileCompleted(int depotId, String fileName, float depotPercentComplete) {
                part(depotId, depotPercentComplete, 0);
            }

            @Override
            public void onChunkCompleted(int depotId, float depotPercentComplete, long compressedBytes, long uncompressedBytes) {
                part(depotId, depotPercentComplete, uncompressedBytes);
            }

            @Override
            public void onDepotCompleted(int depotId, long compressedBytes, long uncompressedBytes) {
                part(depotId, 1.f, uncompressedBytes);
            }

            private void part(int depotId, float percent, long bytesOfDepot) {
                synchronized (lock) {
                    parts.put(depotId, Math.min(1.f, percent));
                    // a depot that the sizes of the app did not list: its size is what it has done so far over its part
                    if (!sizes.containsKey(depotId) && percent > 0.01f && bytesOfDepot > 0)
                        sizes.put(depotId, (long) (bytesOfDepot / percent));
                }
                report.run();
            }
        };

        // the arguments: debug, LAN cache, chunks loaded, chunks unpacked and files written at the same time, the Windows build.
        // A chunk is a request to a server of Steam and about two megabytes in the memory (the packed one and the unpacked one):
        // a few of them at the same time are slow, too many fill the memory of the application. The number follows the memory.
        // The chunks in flight are only a part of the memory of the pipeline (see memoryStrikes): 8 at most (4 for a heap of 256 MB),
        // half of it after a failure for the lack of memory, and so on. Unpacking 2 chunks at the same time and writing 1 file at a time
        // is enough for the speed of the network.
        int megabytes = (int) (Runtime.getRuntime().maxMemory() / (1024 * 1024));
        int strikes = Math.min(memoryStrikes, 3);
        int chunks = Math.max(2, Math.max(3, Math.min(8, megabytes / 64)) >> strikes);
        int cores = Runtime.getRuntime().availableProcessors();
        int unpack = strikes >= 2 ? 1 : Math.max(1, Math.min(2, cores));
        Log.i(TAG, "memory " + megabytes + " MB, " + chunks + " chunks loaded and " + unpack + " unpacked at the same time (memory strikes " + strikes + ")");
        DepotDownloader d = new DepotDownloader(client, list, false, false, chunks, unpack, 1, true, null);
        downloader = d;
        try {
            d.addListener(listener);
            // the game, the files of Windows and every architecture, in the language that the player has chosen:
            // what has no language (the world, the textures) comes with it
            d.add(new AppItem(appId, false, dir.getAbsolutePath(), branch, null,
                    false, "windows", true, null, false, language, false,
                    depots, Collections.<Long>emptyList(), verify, false));
            d.finishAdding();
            final long started = System.currentTimeMillis();
            while (!done.isDone() && running) {
                try {
                    done.get(1, TimeUnit.SECONDS);
                } catch (TimeoutException ignored) {
                    // the download goes on
                    long total = 0, got = 0;
                    synchronized (lock) {
                        for (Map.Entry<Integer, Long> e : sizes.entrySet()) {
                            total += e.getValue();
                            Float p = parts.get(e.getKey());
                            got += p != null ? (long) (p * e.getValue()) : 0;
                        }
                    }
                    sampleMemory((System.currentTimeMillis() - started) / 1000, got, total);
                } catch (ExecutionException | InterruptedException e) {
                    break;
                }
            }
            if (!running && !done.isDone())
                throw new Failure("The download was stopped.", false);
            if (failed[0] != null)
                throw failed[0];
        } finally {
            downloader = null;
            try {
                d.close();
            } catch (Exception ignored) {
            }
        }
    }

    /** The information of an app of Steam that anyone can read: its versions, its packages and its addons. */
    SteamApp app(int appId, boolean ownership) throws Failure {
        SteamApp ret = new SteamApp();
        KeyValue info = productInfo(Collections.singletonList(appId)).get(appId);
        if (info == null)
            throw new Failure("Steam did not give the information of the game.", false);
        fill(ret, info);

        Set<Integer> dlcs = new java.util.TreeSet<>();
        for (SteamApp.Depot d : ret.depots) {
            if (d.dlc != 0)
                dlcs.add(d.dlc);
        }
        if (dlcs.isEmpty())
            return ret;
        String game = text(info.get("common").get("name"));
        Map<Integer, KeyValue> infos = productInfo(new ArrayList<>(dlcs));
        Set<Integer> have = ownership ? owned(dlcs) : Collections.<Integer>emptySet();
        for (int id : dlcs) {
            SteamApp.Dlc d = new SteamApp.Dlc();
            d.appId = id;
            KeyValue k = infos.get(id);
            String name = k != null ? text(k.get("common").get("name")) : "";
            d.name = name.isEmpty() ? "DLC " + id : SteamApp.shortName(name, game);
            d.owned = have.contains(id);
            ret.dlcs.add(d);
        }
        return ret;
    }

    private Map<Integer, KeyValue> productInfo(List<Integer> ids) throws Failure {
        Map<Integer, KeyValue> ret = new java.util.HashMap<>();
        try {
            Map<Integer, Long> tokens = apps.picsGetAccessTokens(ids, Collections.<Integer>emptyList()).toFuture()
                    .get(30, TimeUnit.SECONDS).getAppTokens();
            List<PICSRequest> requests = new ArrayList<>();
            for (int id : ids) {
                Long token = tokens.get(id);
                requests.add(new PICSRequest(id, token != null ? token : 0L));
            }
            for (PICSProductInfoCallback c : apps.picsGetProductInfo(requests, Collections.<PICSRequest>emptyList()).toFuture()
                    .get(30, TimeUnit.SECONDS).getResults()) {
                for (Map.Entry<Integer, PICSProductInfo> e : c.getApps().entrySet())
                    ret.put(e.getKey(), e.getValue().getKeyValues());
            }
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            throw new Failure("Interrupted.", false);
        } catch (Exception e) {
            throw explain(e instanceof ExecutionException && e.getCause() != null ? e.getCause() : e);
        }
        return ret;
    }

    private static String text(KeyValue k) {
        return k != null && k.getValue() != null ? k.getValue() : "";
    }

    /** The Windows packages of the app in every version. */
    static void fill(SteamApp ret, KeyValue info) {
        for (KeyValue depot : info.get("depots").getChildren()) {
            if ("branches".equals(depot.getName())) {
                for (KeyValue b : depot.getChildren()) {
                    // a version with a password is only for the ones who know it
                    if ("1".equals(text(b.get("pwdrequired"))))
                        continue;
                    SteamApp.Branch branch = new SteamApp.Branch();
                    branch.name = b.getName();
                    branch.description = text(b.get("description"));
                    branch.time = b.get("timeupdated").asLong(0);
                    ret.branches.add(branch);
                }
                continue;
            }
            SteamApp.Depot d = new SteamApp.Depot();
            try {
                d.id = Integer.parseInt(depot.getName());
            } catch (NumberFormatException e) {
                continue;
            }
            KeyValue config = depot.get("config");
            String os = text(config.get("oslist"));
            // the libraries of Windows that the games share, the files of the Steam Deck and the cut versions are not for us
            if ((!os.isEmpty() && !os.contains("windows")) || "1".equals(text(depot.get("sharedinstall")))
                    || "1".equals(text(config.get("steamdeck"))) || "1".equals(text(config.get("lowviolence"))))
                continue;
            d.language = text(config.get("language"));
            d.dlc = depot.get("dlcappid").asInteger(0);
            for (KeyValue m : depot.get("manifests").getChildren()) {
                // a manifest without a size is an older form of the same: -1, there is something but it is not known how much
                String size = text(m.get("size"));
                d.sizes.put(m.getName(), size.isEmpty() ? -1L : m.get("size").asLong(0));
            }
            if (!d.sizes.isEmpty())
                ret.depots.add(d);
        }
    }

    /** Stops what is going on, the files stay for the next try. */
    void cancel() {
        running = false;
        DepotDownloader d = downloader;
        if (d != null) {
            try {
                d.close();
            } catch (Exception ignored) {
            }
        }
        failAll(new Failure("Stopped.", false));
    }

    boolean isCancelled() {
        return !running;
    }

    @Override
    public void close() {
        closing = true;
        running = false;
        try {
            if (client.isConnected())
                user.logOff();
        } catch (Exception ignored) {
        }
        try {
            client.disconnect();
        } catch (Exception ignored) {
        }
        for (Closeable c : subscriptions) {
            try {
                c.close();
            } catch (IOException ignored) {
            }
        }
        subscriptions.clear();
    }

    // ---- details

    private void onDisconnected(DisconnectedCallback c) {
        if (!closing && !c.isUserInitiated())
            failAll(new Failure("The connection to Steam was lost.", false, true));
    }

    private void failAll(Failure f) {
        connected.completeExceptionally(f);
        loggedOn.completeExceptionally(f);
        licenses.completeExceptionally(f);
        CompletableFuture<Void> p = picsDone;
        if (p != null)
            p.completeExceptionally(f);
    }

    private <T> T await(CompletableFuture<T> future, int seconds, String timeout) throws Failure {
        try {
            return future.get(seconds, TimeUnit.SECONDS);
        } catch (TimeoutException e) {
            throw new Failure(timeout, false, true);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            throw new Failure("Interrupted.", false);
        } catch (ExecutionException e) {
            throw explain(e.getCause() != null ? e.getCause() : e);
        } catch (CancellationException e) {
            throw new Failure("Stopped.", false);
        }
    }

    private static Failure explain(Throwable e) {
        if (e instanceof Failure)
            return (Failure) e;
        if (e instanceof AuthenticationException) {
            EResult r = ((AuthenticationException) e).getResult();
            if (r == EResult.InvalidPassword)
                return new Failure("Wrong account name or password.", false);
            if (r == EResult.RateLimitExceeded || r == EResult.AccountLoginDeniedThrottle)
                return new Failure("Too many tries, wait a while before the next one.", false);
            if (r == EResult.TwoFactorCodeMismatch || r == EResult.InvalidLoginAuthCode)
                return new Failure("The Steam Guard code is wrong.", false);
            return new Failure("Steam refused the login" + (r != null ? ": " + r : "") + ".", false);
        }
        Log.w(TAG, "failure", e);
        if (e instanceof AsyncJobFailedException)
            return new Failure("Steam did not answer in time or the connection was lost. Check the connection and try again.", false);
        String m = e.getMessage();
        return new Failure(m != null && !m.isEmpty() ? m : e.getClass().getSimpleName(), false);
    }
}
