package com.hxengine.editor;

import android.content.Context;
import android.graphics.PixelFormat;
import android.util.Log;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;

/**
 * Native Vulkan editor viewport. All editor chrome stays in Java; this view
 * owns the engine surface and the render thread.
 */
public class EditorSurface extends SurfaceView implements SurfaceHolder.Callback, Runnable {
    public interface Listener {
        void onEditorSurfaceReady();
        void onEditorSurfaceFailed(String message);
    }

    private static final String TAG = "HXEditorSurface";

    static {
        System.loadLibrary("hxeditor");
    }

    private final Context context;
    private final String projectPath;
    private Listener listener;
    private Thread renderThread;
    private volatile boolean running;
    private volatile int surfaceWidth = 1;
    private volatile int surfaceHeight = 1;

    public EditorSurface(Context context, String projectPath, Listener listener) {
        super(context);
        this.context = context;
        this.projectPath = projectPath;
        this.listener = listener;
        getHolder().addCallback(this);
        setFocusable(true);
        setFocusableInTouchMode(true);
        setKeepScreenOn(true);
        getHolder().setFormat(PixelFormat.RGBA_8888);
    }

    @Override
    public void surfaceCreated(SurfaceHolder holder) {
        start(holder.getSurface(), getWidth(), getHeight());
    }

    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        surfaceWidth = Math.max(1, width);
        surfaceHeight = Math.max(1, height);
        if (running) nativeResize(surfaceWidth, surfaceHeight);
    }

    @Override
    public void surfaceDestroyed(SurfaceHolder holder) {
        stop();
    }

    private void start(Surface surface, int width, int height) {
        if (running) return;
        surfaceWidth = Math.max(1, width);
        surfaceHeight = Math.max(1, height);
        if (!nativeCreate(surface, projectPath, surfaceWidth, surfaceHeight)) {
            String message = "Vulkan 编辑器初始化失败";
            Log.e(TAG, message);
            if (listener != null) listener.onEditorSurfaceFailed(message);
            return;
        }
        running = true;
        renderThread = new Thread(this, "HXEditorRender");
        renderThread.start();
        if (listener != null) listener.onEditorSurfaceReady();
    }

    private void stop() {
        running = false;
        Thread thread = renderThread;
        renderThread = null;
        if (thread != null) {
            try { thread.join(2000); } catch (InterruptedException ignored) { Thread.currentThread().interrupt(); }
        }
        nativeDestroy();
    }

    @Override
    public void run() {
        while (running) {
            nativeFrame();
            try { Thread.sleep(16); } catch (InterruptedException ignored) { Thread.currentThread().interrupt(); break; }
        }
    }

    public int pick(float x, float y) { return nativePick(x, y); }
    public void tap(float x, float y) { nativeTap(x, y); }
    public void beginDrag(float x, float y, int mode) { nativeBeginDrag(x, y, mode); }
    public void drag(float dx, float dy) { nativeDrag(dx, dy); }
    public void orbit(float dx, float dy) { nativeOrbit(dx, dy); }
    public void zoom(float delta) { nativeZoom(delta); }
    public int addCube() { return nativeAddCube(); }
    public int addTerrain(int resolution, float width, float depth, float heightScale) {
        return nativeAddTerrain(resolution, width, depth, heightScale);
    }
    public void save() { nativeSave(); }
    public void resetCamera() { nativeResetCamera(); }
    public String info() { return nativeInfo(); }
    public void setSelected(int index) { nativeSetSelected(index); }
    public void setPosition(int index, float x, float y, float z) { nativeSetPosition(index, x, y, z); }
    public void setScale(int index, float x, float y, float z) { nativeSetScale(index, x, y, z); }

    private native boolean nativeCreate(Surface surface, String projectPath, int width, int height);
    private native void nativeDestroy();
    private native void nativeResize(int width, int height);
    private native void nativeFrame();
    private native int nativePick(float x, float y);
    private native void nativeTap(float x, float y);
    private native void nativeBeginDrag(float x, float y, int mode);
    private native void nativeDrag(float dx, float dy);
    private native void nativeOrbit(float dx, float dy);
    private native void nativeZoom(float delta);
    private native int nativeAddCube();
    private native int nativeAddTerrain(int resolution, float width, float depth, float heightScale);
    private native void nativeSave();
    private native void nativeResetCamera();
    private native String nativeInfo();
    private native void nativeSetSelected(int index);
    private native void nativeSetPosition(int index, float x, float y, float z);
    private native void nativeSetScale(int index, float x, float y, float z);
}
