package com.recompiledsteel.app;

import android.content.Context;
import android.content.res.AssetManager;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/**
 * The mods that come with the app (the example arena): copied from the app's
 * assets into its private storage once per installed version. The game reads
 * them there; a folder of the same name in RealSteel/mods is used instead.
 */
final class BundledMods {
    private static final String TAG = "RealSteel";
    private static final String ASSETS = "mods";

    private BundledMods() {}

    /** The folder holding them, or null when there are none. */
    static File prepare(Context context) {
        File folder = new File(context.getFilesDir(), "bundled_mods");
        File stamp = new File(folder, ".version");
        try {
            String version = BuildConfigVersion.NAME + " "
                    + context.getPackageManager().getPackageInfo(context.getPackageName(), 0).lastUpdateTime;
            if (stamp.isFile() && version.equals(
                    new String(Files.readAllBytes(stamp.toPath()), StandardCharsets.UTF_8))) {
                return folder;
            }
            delete(folder);
            copy(context.getAssets(), ASSETS, folder);
            Files.write(stamp.toPath(), version.getBytes(StandardCharsets.UTF_8));
            return folder;
        } catch (Exception e) {
            Log.w(TAG, "the bundled mods could not be unpacked: " + e);
            return null;
        }
    }

    private static void copy(AssetManager assets, String from, File to) throws IOException {
        String[] names = assets.list(from);
        if (names != null && names.length > 0) {
            if (!to.isDirectory() && !to.mkdirs()) throw new IOException("cannot make " + to.getName());
            for (String name : names) copy(assets, from + "/" + name, new File(to, name));
            return;
        }
        try (InputStream in = assets.open(from); OutputStream out = new FileOutputStream(to)) {
            byte[] buffer = new byte[65536];
            for (int n; (n = in.read(buffer)) > 0; ) out.write(buffer, 0, n);
        }
    }

    private static void delete(File f) {
        File[] inside = f.listFiles();
        if (inside != null) for (File c : inside) delete(c);
        f.delete();
    }
}
