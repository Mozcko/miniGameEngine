package org.mge;

import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.os.Bundle;
import android.system.ErrnoException;
import android.system.Os;
import android.util.Log;

import org.libsdl.app.SDLActivity;

/** The screen of the game. SDL does the work: this says which library to load. */
public class GameActivity extends SDLActivity {
    private static boolean sStarted;

    @Override
    protected String[] getLibraries() {
        try {
            ApplicationInfo app = getPackageManager().getApplicationInfo(getPackageName(), PackageManager.GET_META_DATA);
            return new String[] {"SDL3", app.metaData.getString("mge.library")};
        } catch (PackageManager.NameNotFoundException e) {
            throw new IllegalStateException(e); // It is this very app
        }
    }

    /**
     * Environment variables of the engine, only in debug builds:
     * adb shell am start -n com.example.game/org.mge.GameActivity --es MGE_PROFILE 0
     */
    @Override
    protected void onCreate(Bundle savedInstanceState) {
        if (sStarted) {
            // Android made the screen again, for a change that isn't in the manifest (the theme of the system). SDL runs a game once in
            // each process, so it starts in a new one.
            Intent again = Intent.makeRestartActivityTask(getComponentName());
            if (getIntent().getExtras() != null) again.putExtras(getIntent().getExtras());
            startActivity(again);
            Runtime.getRuntime().exit(0);
        }
        sStarted = true;
        boolean debuggable = (getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0;
        Bundle extras = debuggable ? getIntent().getExtras() : null;
        if (extras != null) {
            for (String name : extras.keySet()) {
                String value = extras.getString(name);
                if (value == null) continue;
                try {
                    Os.setenv(name, value, true);
                } catch (ErrnoException e) {
                    Log.w("mge", "Could not set " + name, e);
                }
            }
        }
        super.onCreate(savedInstanceState);
    }

    /** The next start is a new process: nothing of this game stays in the variables of its libraries. */
    @Override
    protected void onDestroy() {
        boolean finishing = isFinishing();
        super.onDestroy();
        if (finishing) System.exit(0);
    }
}
