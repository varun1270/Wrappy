package com.wrappy.link;

import android.accessibilityservice.AccessibilityService;
import android.accessibilityservice.AccessibilityServiceInfo;
import android.accessibilityservice.GestureDescription;
import android.accessibilityservice.GestureDescription.StrokeDescription;
import android.accessibilityservice.InputMethod;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.graphics.Path;
import android.graphics.Point;
import android.graphics.PointF;
import android.hardware.display.DisplayManager;
import android.media.AudioManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.Display;
import android.view.KeyEvent;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityNodeInfo;

import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * Tap, swipe and type for the Mac which mirrors the phone.
 *
 * The content of the windows is not collected: only the focused field is used, to type
 * into it or to copy its selection when the Mac asks for it, and the switch of the hotspot.
 */
public final class ControlService extends AccessibilityService {
    private static volatile ControlService active;

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Map<Long, Pointer> pointers = new LinkedHashMap<>();
    private boolean dispatching;
    private float scrollX;
    private float scrollY;
    private PointF scrollAt;
    private Press press;

    /** A finger on the screen, whose moves are sent by successive gestures. */
    private static final class Pointer {
        final ArrayDeque<PointF> moves = new ArrayDeque<>();
        PointF at;
        StrokeDescription stroke; // the last one, null if it is not down yet
        boolean up;

        Pointer(PointF at) {
            this.at = at;
        }
    }

    /** A switch to press, on a page which is being opened. */
    private static final class Press {
        final ComponentName page;
        final boolean on;
        final Runnable already;
        boolean visible;
        AccessibilityNodeInfo pressed;

        Press(ComponentName page, boolean on, Runnable already) {
            this.page = page;
            this.on = on;
            this.already = already;
        }
    }

    static ControlService get() {
        return active;
    }

    @Override
    protected void onServiceConnected() {
        active = this;
        LinkService.changed();
    }

    @Override
    public void onAccessibilityEvent(AccessibilityEvent event) {
        // nothing is collected: only the opening of a page, while its switch has to be pressed
        if (press != null && event.getEventType() == AccessibilityEvent.TYPE_WINDOW_STATE_CHANGED
                && event.getPackageName() != null) {
            press.visible = press.page.getPackageName().contentEquals(event.getPackageName())
                    && press.page.getClassName().contentEquals(String.valueOf(event.getClassName()));
        }
    }

    @Override
    public void onInterrupt() {
    }

    @Override
    public boolean onUnbind(Intent intent) {
        active = null;
        LinkService.changed();
        return super.onUnbind(intent);
    }

    void run(Runnable action) {
        handler.post(action);
    }

    private PointF toScreen(float x, float y) {
        Display display = getSystemService(DisplayManager.class).getDisplay(Display.DEFAULT_DISPLAY);
        Point size = new Point();
        display.getRealSize(size);
        return new PointF(Math.min(size.x - 1, x * size.x), Math.min(size.y - 1, y * size.y));
    }

    // --- Touches

    void touch(int action, long id, float x, float y) {
        PointF point = toScreen(x, y);
        Pointer pointer = pointers.get(id);
        if (action == 0) {
            if (pointer != null) {
                return; // the previous touch is still being released
            }
            pointers.put(id, new Pointer(point));
        } else if (pointer == null || pointer.up) {
            return;
        } else if (action == 2) {
            pointer.moves.add(point);
        } else if (action == 1 || action == 3) {
            pointer.moves.add(point);
            pointer.up = true;
        } else {
            return;
        }
        // let a click be complete, so that it is a single gesture
        if (action == 0) {
            handler.postDelayed(this::dispatch, 25);
        } else {
            dispatch();
        }
    }

    private void dispatch() {
        if (dispatching || pointers.isEmpty()) {
            return;
        }
        boolean changed = false;
        for (Pointer pointer : pointers.values()) {
            changed |= pointer.stroke == null || pointer.up || !pointer.moves.isEmpty();
        }
        if (!changed) {
            return; // the fingers stay down until the next gesture
        }

        GestureDescription.Builder builder = new GestureDescription.Builder();
        List<Long> released = new ArrayList<>();
        try {
            for (Map.Entry<Long, Pointer> entry : pointers.entrySet()) {
                Pointer pointer = entry.getValue();
                Path path = new Path();
                path.moveTo(pointer.at.x, pointer.at.y);
                boolean first = pointer.stroke == null;
                int count = pointer.moves.size();
                while (!pointer.moves.isEmpty()) {
                    PointF next = pointer.moves.poll();
                    if (next.x != pointer.at.x || next.y != pointer.at.y) {
                        path.lineTo(next.x, next.y);
                        pointer.at = next;
                    }
                }
                long duration = first && pointer.up ? 45 : Math.max(8, Math.min(40, count * 8L));
                pointer.stroke = first ? new StrokeDescription(path, 0, duration, !pointer.up)
                                       : pointer.stroke.continueStroke(path, 0, duration, !pointer.up);
                builder.addStroke(pointer.stroke);
                if (pointer.up) {
                    released.add(entry.getKey());
                }
            }
        } catch (IllegalArgumentException | IllegalStateException e) {
            pointers.clear();
            return;
        }
        dispatching = dispatchGesture(builder.build(), new GestureResultCallback() {
            @Override
            public void onCompleted(GestureDescription gesture) {
                dispatching = false;
                for (Long id : released) {
                    pointers.remove(id);
                }
                dispatch();
            }

            @Override
            public void onCancelled(GestureDescription gesture) {
                // the user touches the phone, which has the priority
                dispatching = false;
                pointers.clear();
            }
        }, handler);
        if (!dispatching) {
            pointers.clear();
        }
    }

    void releaseAll() {
        for (Pointer pointer : pointers.values()) {
            pointer.up = true;
        }
        dispatch();
    }

    void scroll(float x, float y, float horizontal, float vertical) {
        scrollX += horizontal;
        scrollY += vertical;
        boolean waiting = scrollAt != null;
        scrollAt = toScreen(x, y);
        if (!waiting) {
            handler.postDelayed(this::dispatchScroll, 30); // group the events
        }
    }

    private void dispatchScroll() {
        if (scrollAt == null) {
            return;
        }
        if (dispatching || !pointers.isEmpty()) {
            handler.postDelayed(this::dispatchScroll, 20);
            return;
        }
        Point size = new Point();
        getSystemService(DisplayManager.class).getDisplay(Display.DEFAULT_DISPLAY).getRealSize(size);
        float step = Math.min(size.x, size.y) / 6f;
        float limitX = size.x * 0.4f;
        float limitY = size.y * 0.4f;
        float dx = Math.max(-limitX, Math.min(limitX, scrollX * step));
        float dy = Math.max(-limitY, Math.min(limitY, scrollY * step));
        // away from the edges, where the system has its own gestures
        float startX = Math.max(size.x * 0.08f, Math.min(size.x * 0.92f, scrollAt.x));
        float startY = Math.max(size.y * 0.08f, Math.min(size.y * 0.92f, scrollAt.y));
        float endX = Math.max(1, Math.min(size.x - 2, startX + dx));
        float endY = Math.max(1, Math.min(size.y - 2, startY + dy));
        scrollX = 0;
        scrollY = 0;
        scrollAt = null;
        if (Math.abs(endX - startX) + Math.abs(endY - startY) < 2) {
            return;
        }
        Path path = new Path();
        path.moveTo(startX, startY);
        path.lineTo(endX, endY);
        GestureDescription gesture = new GestureDescription.Builder()
                .addStroke(new StrokeDescription(path, 0, 90)).build();
        dispatching = dispatchGesture(gesture, new GestureResultCallback() {
            @Override
            public void onCompleted(GestureDescription description) {
                dispatching = false;
                dispatch();
            }

            @Override
            public void onCancelled(GestureDescription description) {
                dispatching = false;
            }
        }, handler);
    }

    // --- Switch of a page

    /** Press the first switch of this page of the settings, once it is visible. Call already if it is not needed. */
    void pressSwitch(ComponentName page, boolean on, Runnable already) {
        press = new Press(page, on, already);
        listenWindows(true);
        findSwitch(press);
    }

    private void findSwitch(Press current) {
        if (press != current || current.pressed != null) {
            return;
        }
        AccessibilityNodeInfo root = current.visible ? getRootInActiveWindow() : null;
        if (root != null && current.page.getPackageName().contentEquals(root.getPackageName())) {
            AccessibilityNodeInfo found = firstSwitch(root);
            if (found != null) {
                if (found.isChecked() == current.on) {
                    current.already.run();
                } else if (press(found)) {
                    current.pressed = found;
                }
                return;
            }
        }
        handler.postDelayed(() -> findSwitch(current), 50);
    }

    /** It did not do what was expected: put it back. */
    void undoPress() {
        Press last = press;
        if (last != null && last.visible && last.pressed != null && last.pressed.refresh()
                && last.pressed.isChecked() == last.on) {
            press(last.pressed);
        }
        endPress();
    }

    /** Go back to what the user was doing. */
    void leavePage() {
        if (press != null && press.visible) {
            performGlobalAction(GLOBAL_ACTION_BACK);
        }
        endPress();
    }

    private void endPress() {
        if (press != null) {
            press = null;
            listenWindows(false);
        }
    }

    private void listenWindows(boolean on) {
        AccessibilityServiceInfo info = getServiceInfo();
        if (info != null) {
            info.eventTypes = on ? info.eventTypes | AccessibilityEvent.TYPE_WINDOW_STATE_CHANGED
                                 : info.eventTypes & ~AccessibilityEvent.TYPE_WINDOW_STATE_CHANGED;
            setServiceInfo(info);
        }
    }

    private static AccessibilityNodeInfo firstSwitch(AccessibilityNodeInfo node) {
        if (node == null || node.isCheckable() && node.isEnabled()) {
            return node;
        }
        for (int i = 0; i < node.getChildCount(); ++i) {
            AccessibilityNodeInfo found = firstSwitch(node.getChild(i));
            if (found != null) {
                return found;
            }
        }
        return null;
    }

    // the switch itself, or its row
    private static boolean press(AccessibilityNodeInfo node) {
        AccessibilityNodeInfo target = node;
        while (target != null && !target.isClickable()) {
            target = target.getParent();
        }
        return target != null && target.performAction(AccessibilityNodeInfo.ACTION_CLICK);
    }

    // --- Keys and texts

    void key(int keycode, int meta) {
        if ((meta & KeyEvent.META_CTRL_ON) != 0) {
            int action = keycode == KeyEvent.KEYCODE_A ? android.R.id.selectAll
                       : keycode == KeyEvent.KEYCODE_C ? android.R.id.copy
                       : keycode == KeyEvent.KEYCODE_X ? android.R.id.cut
                       : keycode == KeyEvent.KEYCODE_V ? android.R.id.paste
                       : keycode == KeyEvent.KEYCODE_Z ? android.R.id.undo : 0;
            if (action != 0) {
                edit(action);
                return;
            }
        }
        switch (keycode) {
            case KeyEvent.KEYCODE_BACK:
            case KeyEvent.KEYCODE_ESCAPE:
                performGlobalAction(GLOBAL_ACTION_BACK);
                break;
            case KeyEvent.KEYCODE_HOME:
                performGlobalAction(GLOBAL_ACTION_HOME);
                break;
            case KeyEvent.KEYCODE_APP_SWITCH:
                performGlobalAction(GLOBAL_ACTION_RECENTS);
                break;
            case KeyEvent.KEYCODE_POWER:
                performGlobalAction(GLOBAL_ACTION_LOCK_SCREEN);
                break;
            case KeyEvent.KEYCODE_VOLUME_UP:
            case KeyEvent.KEYCODE_VOLUME_DOWN:
                ((AudioManager) getSystemService(Context.AUDIO_SERVICE)).adjustSuggestedStreamVolume(
                        keycode == KeyEvent.KEYCODE_VOLUME_UP ? AudioManager.ADJUST_RAISE
                                                              : AudioManager.ADJUST_LOWER,
                        AudioManager.USE_DEFAULT_STREAM_TYPE, AudioManager.FLAG_SHOW_UI);
                break;
            default:
                sendKey(keycode, meta);
                break;
        }
    }

    private void sendKey(int keycode, int meta) {
        if (Build.VERSION.SDK_INT >= 33) {
            InputMethod.AccessibilityInputConnection input = input();
            if (input != null) {
                long now = android.os.SystemClock.uptimeMillis();
                for (int action = KeyEvent.ACTION_DOWN; action <= KeyEvent.ACTION_UP; ++action) {
                    input.sendKeyEvent(new KeyEvent(now, now, action, keycode, 0, meta));
                }
                return;
            }
        }
        if (keycode == KeyEvent.KEYCODE_DEL) {
            replaceSelection("", true);
        } else if (keycode == KeyEvent.KEYCODE_ENTER) {
            AccessibilityNodeInfo node = findFocus(AccessibilityNodeInfo.FOCUS_INPUT);
            if (node != null && node.isMultiLine()) {
                replaceSelection("\n", false);
            } else if (node != null && Build.VERSION.SDK_INT >= 30) {
                node.performAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_IME_ENTER.getId());
            }
        }
    }

    @android.annotation.TargetApi(33)
    private InputMethod.AccessibilityInputConnection input() {
        InputMethod method = getInputMethod();
        return method == null || !method.getCurrentInputStarted() ? null : method.getCurrentInputConnection();
    }

    void type(String text) {
        if (Build.VERSION.SDK_INT >= 33) {
            InputMethod.AccessibilityInputConnection input = input();
            if (input != null) {
                input.commitText(text, 1, null);
                return;
            }
        }
        replaceSelection(text, false);
    }

    private void edit(int action) {
        if (Build.VERSION.SDK_INT >= 33) {
            InputMethod.AccessibilityInputConnection input = input();
            if (input != null) {
                input.performContextMenuAction(action);
                return;
            }
        }
        AccessibilityNodeInfo node = findFocus(AccessibilityNodeInfo.FOCUS_INPUT);
        if (node == null) {
            return;
        }
        if (action == android.R.id.copy) {
            node.performAction(AccessibilityNodeInfo.ACTION_COPY);
        } else if (action == android.R.id.cut) {
            node.performAction(AccessibilityNodeInfo.ACTION_CUT);
        } else if (action == android.R.id.paste) {
            node.performAction(AccessibilityNodeInfo.ACTION_PASTE);
        }
    }

    /** Copy the selection of the focused field, and return it (null if there is none). */
    String copy(boolean cut) {
        AccessibilityNodeInfo node = findFocus(AccessibilityNodeInfo.FOCUS_INPUT);
        String text = null;
        if (node != null && node.getText() != null && !node.isPassword()) {
            int start = Math.min(node.getTextSelectionStart(), node.getTextSelectionEnd());
            int end = Math.max(node.getTextSelectionStart(), node.getTextSelectionEnd());
            if (start >= 0 && end > start && end <= node.getText().length()) {
                text = node.getText().subSequence(start, end).toString();
            }
        }
        edit(cut ? android.R.id.cut : android.R.id.copy);
        return text;
    }

    // before Android 13, the only way is to replace the whole text of the field
    private void replaceSelection(String text, boolean erase) {
        AccessibilityNodeInfo node = findFocus(AccessibilityNodeInfo.FOCUS_INPUT);
        if (node == null || !node.isEditable()) {
            return;
        }
        if (node.isPassword()) {
            return; // its text is hidden, so it would be lost
        }
        CharSequence old = node.isShowingHintText() || node.getText() == null ? "" : node.getText();
        int start = Math.min(node.getTextSelectionStart(), node.getTextSelectionEnd());
        int end = Math.max(node.getTextSelectionStart(), node.getTextSelectionEnd());
        if (start < 0 || end > old.length()) {
            start = old.length();
            end = start;
        }
        if (erase && start == end && start > 0) {
            start = Character.offsetByCodePoints(old, start, -1);
        }
        Bundle arguments = new Bundle();
        arguments.putCharSequence(AccessibilityNodeInfo.ACTION_ARGUMENT_SET_TEXT_CHARSEQUENCE,
                old.subSequence(0, start) + text + old.subSequence(end, old.length()));
        node.performAction(AccessibilityNodeInfo.ACTION_SET_TEXT, arguments);
        Bundle selection = new Bundle();
        selection.putInt(AccessibilityNodeInfo.ACTION_ARGUMENT_SELECTION_START_INT, start + text.length());
        selection.putInt(AccessibilityNodeInfo.ACTION_ARGUMENT_SELECTION_END_INT, start + text.length());
        node.performAction(AccessibilityNodeInfo.ACTION_SET_SELECTION, selection);
    }
}
