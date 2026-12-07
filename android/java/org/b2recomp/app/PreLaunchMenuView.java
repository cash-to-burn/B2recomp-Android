package org.b2recomp.app;

import android.app.AlertDialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.text.TextUtils;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.io.FileOutputStream;
import java.nio.charset.StandardCharsets;
import java.util.List;
import java.util.Locale;

/**
 * Pre-Launch Settings Menu displayed on startup before the game boots.
 * Persists settings in SharedPreferences ("b2recomp_settings") and writes /sdcard/B2recomp/config/graphics.ini.
 */
public class PreLaunchMenuView extends FrameLayout {

    public interface Listener {
        void onBrowseDriverFileRequested();
        void onLaunchGame(LaunchConfig config);
    }

    public static class LaunchConfig {
        public boolean useCustomDriver;
        public String customDriverSoPath = "";
        public String customDriverDir = "";
        public String customDriverName = "System Default (libvulkan.so)";
        public String customDriverMeta = "Built-in Android Vulkan Loader";
        public float resolutionScale = 0.50f;
        public String presentMode = "fifo";       /* fifo | mailbox | immediate */
        public boolean stretchAspect = false;     /* false = 16:9 (keep), true = Stretch */
        public boolean shaderSkip = false;        /* SSBU_VK_NOHOLD=0 by default for shadow stability */
        public int targetFps = 60;                /* 30 | 60 | 120 */
        public boolean showHud = true;            /* SSBU_HUD=1 */
        public boolean showTouchControls = true;
    }

    public static final String PREFS_NAME = "b2recomp_settings";
    private final Listener mListener;
    private final SharedPreferences mPrefs;
    private final LaunchConfig mConfig = new LaunchConfig();

    private TextView mDriverBadge;
    private TextView mDriverTitle;
    private TextView mDriverMeta;
    private TextView mDriverPath;
    private TextView mStatusFooter;

    private Button[] mScaleButtons;
    private Button[] mPresentButtons;
    private Button[] mFpsButtons;
    private Button mAspectBtn;
    private Button mShaderSkipBtn;
    private Button mHudBtn;
    private Button mTouchBtn;

    private static final float[] SCALE_VALUES = { 0.50f, 0.75f, 1.00f, 1.50f };
    private static final String[] SCALE_LABELS = { "0.50x (360p)", "0.75x (540p)", "1.00x (720p)", "1.50x (1080p)" };

    private static final String[] PRESENT_VALUES = { "fifo", "mailbox", "immediate" };
    private static final String[] PRESENT_LABELS = { "FIFO (VSync)", "Mailbox (Fast)", "Immediate (Off)" };

    private static final int[] FPS_VALUES = { 30, 60, 120 };
    private static final String[] FPS_LABELS = { "30 FPS", "60 FPS", "120 FPS" };

    public PreLaunchMenuView(Context context, Listener listener) {
        super(context);
        mListener = listener;
        mPrefs = context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE);
        loadSavedSettings();
        buildUi(context);
        refreshUi();
    }

    private int dp(float v) {
        return Math.round(TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v, getResources().getDisplayMetrics()));
    }

    private GradientDrawable roundRect(int fillColor, int strokeColor, int strokeWidthDp, float radiusDp) {
        GradientDrawable gd = new GradientDrawable();
        gd.setColor(fillColor);
        gd.setCornerRadius(dp(radiusDp));
        if (strokeWidthDp > 0) gd.setStroke(dp(strokeWidthDp), strokeColor);
        return gd;
    }

    private void loadSavedSettings() {
        mConfig.useCustomDriver = mPrefs.getBoolean("use_custom_driver", false);
        mConfig.customDriverSoPath = mPrefs.getString("custom_driver_so_path", "");
        mConfig.customDriverDir = mPrefs.getString("custom_driver_dir", "");
        mConfig.customDriverName = mPrefs.getString("custom_driver_name", "System Default (libvulkan.so)");
        mConfig.customDriverMeta = mPrefs.getString("custom_driver_meta", "Built-in Android Vulkan Loader");
        mConfig.resolutionScale = mPrefs.getFloat("resolution_scale", 0.50f);
        mConfig.presentMode = mPrefs.getString("present_mode", "fifo");
        mConfig.stretchAspect = mPrefs.getBoolean("stretch_aspect", false);
        mConfig.shaderSkip = mPrefs.getBoolean("shader_skip_v2", false);
        mConfig.targetFps = mPrefs.getInt("target_fps", 60);
        mConfig.showHud = mPrefs.getBoolean("show_hud", true);
        mConfig.showTouchControls = mPrefs.getBoolean("show_touch_controls", true);

        if (mConfig.useCustomDriver) {
            File soFile = new File(mConfig.customDriverSoPath);
            if (!soFile.exists() || !soFile.isFile()) {
                mConfig.useCustomDriver = false;
                mConfig.customDriverSoPath = "";
                mConfig.customDriverDir = "";
                mConfig.customDriverName = "System Default (libvulkan.so)";
                mConfig.customDriverMeta = "Previous custom driver file not found; reverted to system";
                saveSettings();
            } else {
                soFile.setReadable(true, false);
                soFile.setExecutable(true, false);
            }
        }
    }

    public void saveSettings() {
        mPrefs.edit()
            .putBoolean("use_custom_driver", mConfig.useCustomDriver)
            .putString("custom_driver_so_path", mConfig.customDriverSoPath)
            .putString("custom_driver_dir", mConfig.customDriverDir)
            .putString("custom_driver_name", mConfig.customDriverName)
            .putString("custom_driver_meta", mConfig.customDriverMeta)
            .putFloat("resolution_scale", mConfig.resolutionScale)
            .putString("present_mode", mConfig.presentMode)
            .putBoolean("stretch_aspect", mConfig.stretchAspect)
            .putBoolean("shader_skip_v2", mConfig.shaderSkip)
            .putInt("target_fps", mConfig.targetFps)
            .putBoolean("show_hud", mConfig.showHud)
            .putBoolean("show_touch_controls", mConfig.showTouchControls)
            .apply();
    }

    private void buildUi(Context ctx) {
        setBackgroundColor(Color.parseColor("#0D0F17"));
        setClickable(true);
        setFocusable(true);

        LinearLayout root = new LinearLayout(ctx);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(dp(16), dp(8), dp(16), dp(8));
        addView(root, new LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

        /* 1. Top Header Bar */
        LinearLayout header = new LinearLayout(ctx);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.setBackground(roundRect(Color.parseColor("#161A28"), Color.parseColor("#2A314A"), 1, 10));
        header.setPadding(dp(14), dp(6), dp(14), dp(6));

        LinearLayout titleCol = new LinearLayout(ctx);
        titleCol.setOrientation(LinearLayout.VERTICAL);
        TextView title = new TextView(ctx);
        title.setText("BAYONETTA 2 RECOMP");
        title.setTextColor(Color.parseColor("#F5F7FF"));
        title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        titleCol.addView(title);

        TextView subtitle = new TextView(ctx);
        subtitle.setText("Pre-Launch Settings & Custom Vulkan Driver Loader");
        subtitle.setTextColor(Color.parseColor("#94A0C4"));
        subtitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        titleCol.addView(subtitle);

        header.addView(titleCol, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        TextView deviceTag = new TextView(ctx);
        deviceTag.setText(Build.MODEL + " • ARM64 Vulkan");
        deviceTag.setTextColor(Color.parseColor("#D4AF37"));
        deviceTag.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        deviceTag.setTypeface(Typeface.DEFAULT_BOLD);
        deviceTag.setPadding(dp(8), dp(4), dp(8), dp(4));
        deviceTag.setBackground(roundRect(Color.parseColor("#242018"), Color.parseColor("#6E5820"), 1, 6));
        header.addView(deviceTag);

        root.addView(header, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        /* 2. Center Scrollable Two-Column Area */
        ScrollView scroll = new ScrollView(ctx);
        scroll.setFillViewport(true);
        LinearLayout.LayoutParams scrollLp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f);
        scrollLp.topMargin = dp(6);
        scrollLp.bottomMargin = dp(6);
        root.addView(scroll, scrollLp);

        LinearLayout columns = new LinearLayout(ctx);
        columns.setOrientation(LinearLayout.HORIZONTAL);
        scroll.addView(columns, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        /* Left Column: Custom GPU Driver Loader */
        LinearLayout leftCard = new LinearLayout(ctx);
        leftCard.setOrientation(LinearLayout.VERTICAL);
        leftCard.setBackground(roundRect(Color.parseColor("#141824"), Color.parseColor("#262D45"), 1, 10));
        leftCard.setPadding(dp(12), dp(8), dp(12), dp(8));
        LinearLayout.LayoutParams leftLp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 0.95f);
        leftLp.rightMargin = dp(6);
        columns.addView(leftCard, leftLp);

        LinearLayout drvHeader = new LinearLayout(ctx);
        drvHeader.setOrientation(LinearLayout.HORIZONTAL);
        drvHeader.setGravity(Gravity.CENTER_VERTICAL);
        TextView drvSecTitle = new TextView(ctx);
        drvSecTitle.setText("VULKAN GPU DRIVER");
        drvSecTitle.setTextColor(Color.parseColor("#E2E8FF"));
        drvSecTitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        drvSecTitle.setTypeface(Typeface.DEFAULT_BOLD);
        drvHeader.addView(drvSecTitle, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        mDriverBadge = new TextView(ctx);
        mDriverBadge.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10);
        mDriverBadge.setTypeface(Typeface.DEFAULT_BOLD);
        mDriverBadge.setPadding(dp(7), dp(2), dp(7), dp(2));
        drvHeader.addView(mDriverBadge);
        leftCard.addView(drvHeader);

        /* Active driver info box */
        LinearLayout drvInfoBox = new LinearLayout(ctx);
        drvInfoBox.setOrientation(LinearLayout.VERTICAL);
        drvInfoBox.setBackground(roundRect(Color.parseColor("#0E111B"), Color.parseColor("#22283E"), 1, 8));
        drvInfoBox.setPadding(dp(10), dp(6), dp(10), dp(6));
        LinearLayout.LayoutParams boxLp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        boxLp.topMargin = dp(6);
        boxLp.bottomMargin = dp(6);
        leftCard.addView(drvInfoBox, boxLp);

        mDriverTitle = new TextView(ctx);
        mDriverTitle.setTextColor(Color.WHITE);
        mDriverTitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12.5f);
        mDriverTitle.setTypeface(Typeface.DEFAULT_BOLD);
        drvInfoBox.addView(mDriverTitle);

        mDriverMeta = new TextView(ctx);
        mDriverMeta.setTextColor(Color.parseColor("#9DA8C8"));
        mDriverMeta.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        drvInfoBox.addView(mDriverMeta);

        mDriverPath = new TextView(ctx);
        mDriverPath.setTextColor(Color.parseColor("#6B779B"));
        mDriverPath.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10);
        mDriverPath.setSingleLine(true);
        mDriverPath.setEllipsize(TextUtils.TruncateAt.MIDDLE);
        drvInfoBox.addView(mDriverPath);

        Button btnBrowse = makeActionButton(ctx, "Select Driver (.zip / .so)", "#2A4580", "#4A72C4");
        btnBrowse.setOnClickListener(v -> {
            if (mListener != null) mListener.onBrowseDriverFileRequested();
        });
        leftCard.addView(btnBrowse, makeBtnMargin(ctx, 5));

        Button btnScanLocal = makeActionButton(ctx, "Quick-Pick (/sdcard/B2recomp/drivers)", "#1E2942", "#35466E");
        btnScanLocal.setOnClickListener(v -> showLocalDriverPickerDialog(ctx));
        leftCard.addView(btnScanLocal, makeBtnMargin(ctx, 5));

        Button btnResetDrv = makeActionButton(ctx, "Reset to System Default Driver", "#241D29", "#4A3656");
        btnResetDrv.setOnClickListener(v -> {
            CustomDriverManager.clearInternalDriverDir(ctx);
            mConfig.useCustomDriver = false;
            mConfig.customDriverSoPath = "";
            mConfig.customDriverDir = "";
            mConfig.customDriverName = "System Default (libvulkan.so)";
            mConfig.customDriverMeta = "Built-in Android Vulkan Loader";
            saveSettings();
            refreshUi();
            Toast.makeText(ctx, "Reverted to System Vulkan driver", Toast.LENGTH_SHORT).show();
        });
        leftCard.addView(btnResetDrv, makeBtnMargin(ctx, 0));

        TextView drvNote = new TextView(ctx);
        drvNote.setText("Supports Turnip/Mesa .zip & arm64 .so drivers with automatic fallback to system libvulkan.so.");
        drvNote.setTextColor(Color.parseColor("#737F9E"));
        drvNote.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10);
        LinearLayout.LayoutParams noteLp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        noteLp.topMargin = dp(5);
        leftCard.addView(drvNote, noteLp);

        /* Right Column: Graphics & Runtime Options */
        LinearLayout rightCard = new LinearLayout(ctx);
        rightCard.setOrientation(LinearLayout.VERTICAL);
        rightCard.setBackground(roundRect(Color.parseColor("#141824"), Color.parseColor("#262D45"), 1, 10));
        rightCard.setPadding(dp(12), dp(8), dp(12), dp(8));
        LinearLayout.LayoutParams rightLp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1.05f);
        rightLp.leftMargin = dp(6);
        columns.addView(rightCard, rightLp);

        TextView gfxSecTitle = new TextView(ctx);
        gfxSecTitle.setText("GRAPHICS & PERFORMANCE");
        gfxSecTitle.setTextColor(Color.parseColor("#E2E8FF"));
        gfxSecTitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        gfxSecTitle.setTypeface(Typeface.DEFAULT_BOLD);
        rightCard.addView(gfxSecTitle);

        /* Resolution Scale */
        addOptionLabel(rightCard, "Internal Resolution Scale (Base 1280x720)");
        LinearLayout scaleRow = new LinearLayout(ctx);
        scaleRow.setOrientation(LinearLayout.HORIZONTAL);
        mScaleButtons = new Button[SCALE_VALUES.length];
        for (int i = 0; i < SCALE_VALUES.length; i++) {
            final float val = SCALE_VALUES[i];
            Button b = makeSegmentButton(ctx, SCALE_LABELS[i]);
            b.setOnClickListener(v -> {
                mConfig.resolutionScale = val;
                saveSettings();
                refreshUi();
            });
            mScaleButtons[i] = b;
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, dp(28), 1f);
            if (i > 0) lp.leftMargin = dp(4);
            scaleRow.addView(b, lp);
        }
        rightCard.addView(scaleRow);

        /* VSync / Present Mode */
        addOptionLabel(rightCard, "Vulkan Present / VSync Mode");
        LinearLayout presentRow = new LinearLayout(ctx);
        presentRow.setOrientation(LinearLayout.HORIZONTAL);
        mPresentButtons = new Button[PRESENT_VALUES.length];
        for (int i = 0; i < PRESENT_VALUES.length; i++) {
            final String mode = PRESENT_VALUES[i];
            Button b = makeSegmentButton(ctx, PRESENT_LABELS[i]);
            b.setOnClickListener(v -> {
                mConfig.presentMode = mode;
                saveSettings();
                refreshUi();
            });
            mPresentButtons[i] = b;
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, dp(28), 1f);
            if (i > 0) lp.leftMargin = dp(4);
            presentRow.addView(b, lp);
        }
        rightCard.addView(presentRow);

        /* Frame Rate Limit */
        addOptionLabel(rightCard, "Frame Rate Target");
        LinearLayout fpsRow = new LinearLayout(ctx);
        fpsRow.setOrientation(LinearLayout.HORIZONTAL);
        mFpsButtons = new Button[FPS_VALUES.length];
        for (int i = 0; i < FPS_VALUES.length; i++) {
            final int fps = FPS_VALUES[i];
            Button b = makeSegmentButton(ctx, FPS_LABELS[i]);
            b.setOnClickListener(v -> {
                mConfig.targetFps = fps;
                saveSettings();
                refreshUi();
            });
            mFpsButtons[i] = b;
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, dp(28), 1f);
            if (i > 0) lp.leftMargin = dp(4);
            fpsRow.addView(b, lp);
        }
        rightCard.addView(fpsRow);

        /* Toggles Rows: Aspect Ratio + Touch Controls + Debug HUD + Async Shader Skip */
        addOptionLabel(rightCard, "Display & Runtime Features");
        LinearLayout togglesRow1 = new LinearLayout(ctx);
        togglesRow1.setOrientation(LinearLayout.HORIZONTAL);

        mAspectBtn = makeSegmentButton(ctx, "");
        mAspectBtn.setOnClickListener(v -> {
            mConfig.stretchAspect = !mConfig.stretchAspect;
            saveSettings();
            refreshUi();
        });
        togglesRow1.addView(mAspectBtn, new LinearLayout.LayoutParams(0, dp(28), 1f));

        mTouchBtn = makeSegmentButton(ctx, "");
        mTouchBtn.setOnClickListener(v -> {
            mConfig.showTouchControls = !mConfig.showTouchControls;
            saveSettings();
            refreshUi();
        });
        LinearLayout.LayoutParams touchLp = new LinearLayout.LayoutParams(0, dp(28), 1f);
        touchLp.leftMargin = dp(4);
        togglesRow1.addView(mTouchBtn, touchLp);

        rightCard.addView(togglesRow1);

        LinearLayout togglesRow2 = new LinearLayout(ctx);
        togglesRow2.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams row2Lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        row2Lp.topMargin = dp(4);

        mHudBtn = makeSegmentButton(ctx, "");
        mHudBtn.setOnClickListener(v -> {
            mConfig.showHud = !mConfig.showHud;
            saveSettings();
            refreshUi();
        });
        togglesRow2.addView(mHudBtn, new LinearLayout.LayoutParams(0, dp(28), 1f));

        mShaderSkipBtn = makeSegmentButton(ctx, "");
        mShaderSkipBtn.setOnClickListener(v -> {
            mConfig.shaderSkip = !mConfig.shaderSkip;
            saveSettings();
            refreshUi();
        });
        LinearLayout.LayoutParams shLp = new LinearLayout.LayoutParams(0, dp(28), 1f);
        shLp.leftMargin = dp(4);
        togglesRow2.addView(mShaderSkipBtn, shLp);

        rightCard.addView(togglesRow2, row2Lp);

        /* 3. Bottom Bar with Launch Game button */
        LinearLayout bottomBar = new LinearLayout(ctx);
        bottomBar.setOrientation(LinearLayout.HORIZONTAL);
        bottomBar.setGravity(Gravity.CENTER_VERTICAL);
        bottomBar.setBackground(roundRect(Color.parseColor("#161A28"), Color.parseColor("#2A314A"), 1, 10));
        bottomBar.setPadding(dp(12), dp(6), dp(12), dp(6));

        mStatusFooter = new TextView(ctx);
        mStatusFooter.setTextColor(Color.parseColor("#94A0C4"));
        mStatusFooter.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        bottomBar.addView(mStatusFooter, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        Button btnDefaults = makeActionButton(ctx, "Defaults", "#23283B", "#3B4363");
        btnDefaults.setPadding(dp(12), dp(4), dp(12), dp(4));
        btnDefaults.setOnClickListener(v -> {
            mConfig.resolutionScale = 0.50f;
            mConfig.presentMode = "fifo";
            mConfig.stretchAspect = false;
            mConfig.shaderSkip = false;
            mConfig.targetFps = 60;
            mConfig.showHud = true;
            mConfig.showTouchControls = true;
            saveSettings();
            refreshUi();
            Toast.makeText(ctx, "Graphics settings reset to defaults", Toast.LENGTH_SHORT).show();
        });
        LinearLayout.LayoutParams defLp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, dp(36));
        defLp.rightMargin = dp(8);
        bottomBar.addView(btnDefaults, defLp);

        Button btnLaunch = new Button(ctx);
        btnLaunch.setAllCaps(false);
        btnLaunch.setMinHeight(0);
        btnLaunch.setMinimumHeight(0);
        btnLaunch.setText("LAUNCH GAME  ▶");
        btnLaunch.setTextColor(Color.WHITE);
        btnLaunch.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        btnLaunch.setTypeface(Typeface.DEFAULT_BOLD);
        btnLaunch.setPadding(dp(22), dp(4), dp(22), dp(4));
        btnLaunch.setBackground(roundRect(Color.parseColor("#B8293D"), Color.parseColor("#F06277"), 1, 8));
        btnLaunch.setOnClickListener(v -> {
            saveSettings();
            writeGraphicsIni();
            if (mListener != null) mListener.onLaunchGame(mConfig);
        });
        bottomBar.addView(btnLaunch, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, dp(36)));

        root.addView(bottomBar, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
    }

    private void addOptionLabel(LinearLayout parent, String text) {
        TextView tv = new TextView(getContext());
        tv.setText(text);
        tv.setTextColor(Color.parseColor("#9DA8C8"));
        tv.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10.5f);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.topMargin = dp(5);
        lp.bottomMargin = dp(2);
        parent.addView(tv, lp);
    }

    private Button makeActionButton(Context ctx, String label, String bgHex, String borderHex) {
        Button b = new Button(ctx);
        b.setAllCaps(false);
        b.setMinHeight(0);
        b.setMinimumHeight(0);
        b.setMinWidth(0);
        b.setMinimumWidth(0);
        b.setPadding(dp(8), dp(2), dp(8), dp(2));
        b.setText(label);
        b.setTextColor(Color.parseColor("#F0F4FF"));
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.5f);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setBackground(roundRect(Color.parseColor(bgHex), Color.parseColor(borderHex), 1, 7));
        return b;
    }

    private LinearLayout.LayoutParams makeBtnMargin(Context ctx, int bottomDp) {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(30));
        lp.bottomMargin = dp(bottomDp);
        return lp;
    }

    private Button makeSegmentButton(Context ctx, String label) {
        Button b = new Button(ctx);
        b.setAllCaps(false);
        b.setMinHeight(0);
        b.setMinimumHeight(0);
        b.setMinWidth(0);
        b.setMinimumWidth(0);
        b.setText(label);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10.5f);
        b.setPadding(dp(4), dp(2), dp(4), dp(2));
        return b;
    }

    private void styleSegmentButton(Button b, boolean active) {
        if (active) {
            b.setTextColor(Color.WHITE);
            b.setTypeface(Typeface.DEFAULT_BOLD);
            b.setBackground(roundRect(Color.parseColor("#2E549E"), Color.parseColor("#6694F6"), 1, 6));
        } else {
            b.setTextColor(Color.parseColor("#909BB8"));
            b.setTypeface(Typeface.DEFAULT);
            b.setBackground(roundRect(Color.parseColor("#0E111B"), Color.parseColor("#252C42"), 1, 6));
        }
    }

    public void refreshUi() {
        if (mConfig.useCustomDriver && !mConfig.customDriverSoPath.isEmpty()) {
            mDriverBadge.setText("CUSTOM DRIVER");
            mDriverBadge.setTextColor(Color.parseColor("#6BFF9C"));
            mDriverBadge.setBackground(roundRect(Color.parseColor("#132E1E"), Color.parseColor("#2B7A4B"), 1, 5));
            mDriverTitle.setText(mConfig.customDriverName);
            mDriverMeta.setText(mConfig.customDriverMeta);
            mDriverPath.setText(mConfig.customDriverSoPath);
        } else {
            mDriverBadge.setText("SYSTEM DEFAULT");
            mDriverBadge.setTextColor(Color.parseColor("#8AB4F8"));
            mDriverBadge.setBackground(roundRect(Color.parseColor("#17233B"), Color.parseColor("#314E80"), 1, 5));
            mDriverTitle.setText("System Default (libvulkan.so)");
            mDriverMeta.setText(mConfig.customDriverMeta);
            mDriverPath.setText("/system/lib64/libvulkan.so");
        }

        for (int i = 0; i < SCALE_VALUES.length; i++) {
            styleSegmentButton(mScaleButtons[i], Math.abs(mConfig.resolutionScale - SCALE_VALUES[i]) < 0.05f);
        }
        for (int i = 0; i < PRESENT_VALUES.length; i++) {
            styleSegmentButton(mPresentButtons[i], PRESENT_VALUES[i].equalsIgnoreCase(mConfig.presentMode));
        }
        for (int i = 0; i < FPS_VALUES.length; i++) {
            styleSegmentButton(mFpsButtons[i], mConfig.targetFps == FPS_VALUES[i]);
        }

        mAspectBtn.setText("Aspect: " + (mConfig.stretchAspect ? "Stretch" : "16:9"));
        styleSegmentButton(mAspectBtn, mConfig.stretchAspect);

        mShaderSkipBtn.setText("Async Shaders: " + (mConfig.shaderSkip ? "ON" : "OFF"));
        styleSegmentButton(mShaderSkipBtn, mConfig.shaderSkip);

        mHudBtn.setText("Debug HUD: " + (mConfig.showHud ? "ON" : "OFF"));
        styleSegmentButton(mHudBtn, mConfig.showHud);

        mTouchBtn.setText("Touch Pad: " + (mConfig.showTouchControls ? "ON" : "OFF"));
        styleSegmentButton(mTouchBtn, mConfig.showTouchControls);

        String drvShort = mConfig.useCustomDriver ? ("Custom (" + new File(mConfig.customDriverSoPath).getName() + ")") : "System Default";
        mStatusFooter.setText(String.format(Locale.US,
                "Driver: %s  •  Scale: %.2fx  •  Aspect: %s  •  %d FPS",
                drvShort, mConfig.resolutionScale, mConfig.stretchAspect ? "Stretch" : "16:9", mConfig.targetFps));
    }

    public void applyInstalledDriver(CustomDriverManager.DriverInfo info) {
        if (info == null || !info.ok) {
            String err = (info != null && info.error != null) ? info.error : "Unknown driver load error";
            Toast.makeText(getContext(), "Driver Error: " + err, Toast.LENGTH_LONG).show();
            return;
        }
        mConfig.useCustomDriver = true;
        mConfig.customDriverSoPath = info.resolvedSoPath;
        mConfig.customDriverDir = info.driverDir;
        mConfig.customDriverName = info.displayName + (info.version != null && !info.version.isEmpty() ? " (" + info.version + ")" : "");
        mConfig.customDriverMeta = (info.description != null ? info.description : "") + " • Library: " + info.libraryName;
        saveSettings();
        refreshUi();
        Toast.makeText(getContext(), "Loaded custom driver: " + info.libraryName, Toast.LENGTH_SHORT).show();
    }

    private void showLocalDriverPickerDialog(Context ctx) {
        final List<File> files = CustomDriverManager.scanAvailableDriverFiles();
        String[] items = new String[files.size() + 1];
        for (int i = 0; i < files.size(); i++) {
            File f = files.get(i);
            items[i] = f.getName() + String.format(Locale.US, " (%.2f MB) - %s", f.length() / (1024.0 * 1024.0), f.getParent());
        }
        items[files.size()] = "Enter custom file path manually...";

        AlertDialog.Builder b = new AlertDialog.Builder(ctx);
        b.setTitle("Select Custom Vulkan Driver (.zip / .so)");
        b.setItems(items, (dialog, which) -> {
            if (which < files.size()) {
                CustomDriverManager.DriverInfo info = CustomDriverManager.installFromFile(ctx, files.get(which));
                applyInstalledDriver(info);
            } else {
                showManualPathDialog(ctx);
            }
        });
        b.setNegativeButton("Cancel", null);
        b.show();
    }

    private void showManualPathDialog(Context ctx) {
        final EditText input = new EditText(ctx);
        input.setSingleLine(true);
        input.setHint("/sdcard/B2recomp/drivers/turnip.zip");
        input.setText("/sdcard/B2recomp/drivers/");
        AlertDialog.Builder b = new AlertDialog.Builder(ctx);
        b.setTitle("Enter Custom Driver Path (.zip or .so)");
        b.setView(input);
        b.setPositiveButton("Load", (d, w) -> {
            String path = input.getText().toString().trim();
            if (!path.isEmpty()) {
                CustomDriverManager.DriverInfo info = CustomDriverManager.installFromFile(ctx, new File(path));
                applyInstalledDriver(info);
            }
        });
        b.setNegativeButton("Cancel", null);
        b.show();
    }

    public void writeGraphicsIni() {
        try {
            File dir = new File("/sdcard/B2recomp/config");
            if (!dir.exists()) dir.mkdirs();
            File f = new File(dir, "graphics.ini");
            String vsyncVal = "on";
            if ("immediate".equalsIgnoreCase(mConfig.presentMode)) vsyncVal = "off";
            else if ("mailbox".equalsIgnoreCase(mConfig.presentMode)) vsyncVal = "mailbox";

            StringBuilder sb = new StringBuilder();
            sb.append("; Written by B2recomp Android Pre-Launch Settings\r\n");
            sb.append("renderer = vulkan\r\n");
            sb.append("window = fullscreen\r\n");
            sb.append("width = 1280\r\n");
            sb.append("height = 720\r\n");
            sb.append("vsync = ").append(vsyncVal).append("\r\n");
            sb.append("latency = normal\r\n");
            sb.append("runahead = off\r\n");
            sb.append("gpu = auto\r\n");
            sb.append("console_mode = docked\r\n");
            sb.append(String.format(Locale.US, "resolution_scale = %.2f\r\n", mConfig.resolutionScale));
            sb.append("anisotropic_filtering = game\r\n");
            sb.append("shader_wait = ").append(mConfig.shaderSkip ? "skip" : "hold").append("\r\n");
            sb.append("shader_prepare = off\r\n");
            sb.append("profile = custom\r\n");
            sb.append("aspect = ").append(mConfig.stretchAspect ? "stretch" : "keep").append("\r\n");
            sb.append("frame_time_overlay = ").append(mConfig.showHud ? "on" : "off").append("\r\n");
            sb.append("frame_rate = ").append(mConfig.targetFps < 60 ? 60 : mConfig.targetFps).append("\r\n");
            try (FileOutputStream fos = new FileOutputStream(f)) {
                fos.write(sb.toString().getBytes(StandardCharsets.UTF_8));
            }
        } catch (Exception ignored) {
        }
    }
}
