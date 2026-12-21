package com.ilnur14evro.horizon;

import android.app.NativeActivity;
import android.os.Build;
import android.os.Bundle;
import android.view.DisplayCutout;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;

public final class HorizonActivity extends NativeActivity {
    private long nativeHandle;
    private static native void submitMetrics(long handle, float scale, float textScale, int left, int top, int right, int bottom);
    private static native void submitBack(long handle);

    private void setNativeHandle(long handle) {
        nativeHandle = handle;
    }

    @Override
    public void onCreate(Bundle state) {
        super.onCreate(state);
        View decor = getWindow().getDecorView();
        decor.setOnApplyWindowInsetsListener((view, insets) -> {
            updateUiMetrics(insets);
            return view.onApplyWindowInsets(insets);
        });
        decor.requestApplyInsets();
    }

    @SuppressWarnings("deprecation")
    private void updateUiMetrics(WindowInsets insets) {
        if (nativeHandle == 0) return;
        DisplayCutout cutout = insets == null ? null : insets.getDisplayCutout();
        int left = cutout == null ? 0 : cutout.getSafeInsetLeft();
        int top = cutout == null ? 0 : cutout.getSafeInsetTop();
        int right = cutout == null ? 0 : cutout.getSafeInsetRight();
        int bottom = cutout == null ? 0 : cutout.getSafeInsetBottom();
        if (insets != null && Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            android.graphics.Insets gestures = insets.getInsets(WindowInsets.Type.mandatorySystemGestures()
                    | WindowInsets.Type.systemBars());
            left = Math.max(left, gestures.left);
            top = Math.max(top, gestures.top);
            right = Math.max(right, gestures.right);
            bottom = Math.max(bottom, gestures.bottom);
        } else if (insets != null) {
            left = Math.max(left, insets.getSystemWindowInsetLeft());
            top = Math.max(top, insets.getSystemWindowInsetTop());
            right = Math.max(right, insets.getSystemWindowInsetRight());
            bottom = Math.max(bottom, insets.getSystemWindowInsetBottom());
        }
        submitMetrics(nativeHandle, getResources().getDisplayMetrics().density, getResources().getConfiguration().fontScale, left, top, right, bottom);
    }

    @Override
    protected void onDestroy() {
        nativeHandle = 0;
        super.onDestroy();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            enterFullscreen();
            updateUiMetrics(getWindow().getDecorView().getRootWindowInsets());
        }
    }

    @SuppressWarnings("deprecation")
    private void enterFullscreen() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            WindowInsetsController controller = getWindow().getInsetsController();
            if (controller != null) {
                controller.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                controller.hide(WindowInsets.Type.systemBars());
            }
        } else {
            getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
        }
    }

    @Override
    @SuppressWarnings("deprecation")
    public void onBackPressed() {
        if (nativeHandle != 0) submitBack(nativeHandle);
        else finish();
    }
}
