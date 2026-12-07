package org.b2recomp.app;

import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import android.hardware.input.InputManager;
import android.view.InputDevice;
import android.view.ViewGroup;
import android.view.View;
import android.view.WindowManager;
import org.libsdl.app.SDLActivity;

import java.util.Locale;
import java.util.concurrent.CountDownLatch;

public class B2recompActivity extends SDLActivity {
    private static final int REQ_PICK_DRIVER = 9001;

    private final CountDownLatch mLaunchLatch = new CountDownLatch(1);
    private volatile PreLaunchMenuView.LaunchConfig mChosenConfig;
    private PreLaunchMenuView mSettingsView;
    private TouchControlsView mTouch;

    @Override
    protected String[] getLibraries() {
        return new String[] {
            "SDL3",
            "ssbu_glslang",
            "game",
            "main"
        };
    }

    private void applyImmersiveLandscape() {
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
        if (Build.VERSION.SDK_INT >= 28 && getWindow() != null) {
            WindowManager.LayoutParams lp = getWindow().getAttributes();
            lp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            getWindow().setAttributes(lp);
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        }
        if (getWindow() != null && getWindow().getDecorView() != null) {
            getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_FULLSCREEN
            );
        }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        applyImmersiveLandscape();
        if (Build.VERSION.SDK_INT >= 30 && !Environment.isExternalStorageManager()) {
            try {
                Intent intent = new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION);
                intent.setData(Uri.parse("package:" + getPackageName()));
                startActivity(intent);
            } catch (Exception e) {
                Intent intent = new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION);
                startActivity(intent);
            }
        }
        super.onCreate(savedInstanceState);
        applyImmersiveLandscape();
        addTouchControls();
        if (mTouch != null) {
            mTouch.setShown(false);
        }
        addPreLaunchMenu();
    }

    private void addPreLaunchMenu() {
        try {
            CustomDriverManager.getExternalDriversDir();
            mSettingsView = new PreLaunchMenuView(this, new PreLaunchMenuView.Listener() {
                @Override
                public void onBrowseDriverFileRequested() {
                    openDriverFilePicker();
                }

                @Override
                public void onLaunchGame(PreLaunchMenuView.LaunchConfig config) {
                    mChosenConfig = config;
                    if (mSettingsView != null) {
                        mSettingsView.setVisibility(View.GONE);
                    }
                    if (mTouch != null) {
                        mTouch.setStretchAspect(config.stretchAspect);
                        mTouch.setMenuEnabled(config.showTouchControls);
                        mTouch.setShown(config.showTouchControls && !physicalPadPresent());
                        mTouch.bringToFront();
                    }
                    applyImmersiveLandscape();
                    mLaunchLatch.countDown();
                }
            });
            addContentView(mSettingsView, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT
            ));
            mSettingsView.bringToFront();
        } catch (Exception e) {
            android.util.Log.e("B2recomp", "pre-launch menu", e);
            mLaunchLatch.countDown();
        }
    }

    private void openDriverFilePicker() {
        try {
            Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            intent.addCategory(Intent.CATEGORY_OPENABLE);
            intent.setType("*/*");
            startActivityForResult(intent, REQ_PICK_DRIVER);
        } catch (Exception e) {
            try {
                Intent fallback = new Intent(Intent.ACTION_GET_CONTENT);
                fallback.addCategory(Intent.CATEGORY_OPENABLE);
                fallback.setType("*/*");
                startActivityForResult(fallback, REQ_PICK_DRIVER);
            } catch (Exception ex) {
                android.util.Log.e("B2recomp", "file picker failed", ex);
            }
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        if (requestCode == REQ_PICK_DRIVER) {
            if (resultCode == RESULT_OK && data != null && data.getData() != null && mSettingsView != null) {
                Uri uri = data.getData();
                CustomDriverManager.DriverInfo info = CustomDriverManager.installFromUri(this, uri);
                mSettingsView.applyInstalledDriver(info);
            }
            applyImmersiveLandscape();
            return;
        }
        super.onActivityResult(requestCode, resultCode, data);
    }

    @Override
    protected void main() {
        try {
            mLaunchLatch.await();
        } catch (InterruptedException ignored) {
        }
        PreLaunchMenuView.LaunchConfig cfg = mChosenConfig;
        String nativeLibDir = getApplicationInfo() != null ? getApplicationInfo().nativeLibraryDir : "";
        SDLActivity.nativeSetenv("SSBU_VK_HOOK_DIR", nativeLibDir != null ? nativeLibDir : "");
        if (cfg != null) {
            if (cfg.useCustomDriver && cfg.customDriverSoPath != null && !cfg.customDriverSoPath.isEmpty()) {
                SDLActivity.nativeSetenv("SSBU_VK_DRIVER", cfg.customDriverSoPath);
                SDLActivity.nativeSetenv("SSBU_VK_DRIVER_DIR", cfg.customDriverDir != null ? cfg.customDriverDir : "");
                SDLActivity.nativeSetenv("SSBU_VK_DRIVER_NAME", cfg.customDriverName != null ? cfg.customDriverName : "Custom");
            } else {
                SDLActivity.nativeSetenv("SSBU_VK_DRIVER", "");
                SDLActivity.nativeSetenv("SSBU_VK_DRIVER_DIR", "");
                SDLActivity.nativeSetenv("SSBU_VK_DRIVER_NAME", "System Default");
            }
            SDLActivity.nativeSetenv("SSBU_VK_SCALE", String.format(Locale.US, "%.2f", cfg.resolutionScale));
            SDLActivity.nativeSetenv("SSBU_VK_PRESENT", cfg.presentMode != null ? cfg.presentMode : "fifo");
            SDLActivity.nativeSetenv("SSBU_VK_ASPECT", cfg.stretchAspect ? "stretch" : "keep");
            SDLActivity.nativeSetenv("SSBU_VK_NOHOLD", cfg.shaderSkip ? "1" : "0");
            SDLActivity.nativeSetenv("SSBU_HUD", cfg.showHud ? "1" : "0");
            if (cfg.targetFps > 60) {
                SDLActivity.nativeSetenv("RECOMPS_UNCAP", "1");
                SDLActivity.nativeSetenv("RECOMPS_UNCAP_FPS", String.valueOf(cfg.targetFps));
            }
        }
        super.main();
    }

    private static boolean physicalPadPresent() {
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (d == null || d.isVirtual()) continue;
            int s = d.getSources();
            if ((s & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                    || (s & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK) return true;
        }
        return false;
    }

    private void addTouchControls() {
        try {
            mTouch = new TouchControlsView(this);
            addContentView(mTouch, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            mTouch.bringToFront();
            if (physicalPadPresent()) mTouch.setShown(false);
            InputManager im = (InputManager) getSystemService(INPUT_SERVICE);
            if (im != null) im.registerInputDeviceListener(new InputManager.InputDeviceListener() {
                @Override public void onInputDeviceAdded(int id) { if (physicalPadPresent() && mTouch != null) mTouch.setShown(false); }
                @Override public void onInputDeviceRemoved(int id) {
                    boolean want = mChosenConfig == null || mChosenConfig.showTouchControls;
                    if (!physicalPadPresent() && mTouch != null && mChosenConfig != null) mTouch.setShown(want);
                }
                @Override public void onInputDeviceChanged(int id) { }
            }, null);
        } catch (Exception e) {
            android.util.Log.e("B2recomp", "touch controls", e);
        }
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            applyImmersiveLandscape();
        }
    }
}
