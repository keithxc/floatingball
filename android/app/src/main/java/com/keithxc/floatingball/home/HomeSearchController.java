package com.keithxc.floatingball.home;

import android.content.Context;
import android.text.Editable;
import android.text.TextWatcher;
import android.view.KeyEvent;
import android.view.View;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.EditText;

/**
 * Wires the interactive launcher search field, soft-keyboard visibility, and Enter/IME action.
 */
final class HomeSearchController {
    interface Callbacks {
        void onFocusChanged(boolean focused);
        void onQueryEdited(String query);
        void onSubmit();
    }

    private final Context context;
    private final EditText editText;
    private final View fallbackFocusTarget;
    private boolean updatingText = false;
    private boolean focused = false;

    HomeSearchController(Context context, EditText editText, View fallbackFocusTarget, Callbacks callbacks) {
        this.context = context;
        this.editText = editText;
        this.fallbackFocusTarget = fallbackFocusTarget;
        editText.setOnFocusChangeListener((v, hasFocus) -> {
            focused = hasFocus;
            callbacks.onFocusChanged(hasFocus);
        });
        editText.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int start, int count, int after) {}
            @Override public void onTextChanged(CharSequence s, int start, int before, int count) {}
            @Override public void afterTextChanged(Editable s) {
                if (!updatingText) callbacks.onQueryEdited(s != null ? s.toString() : "");
            }
        });
        editText.setOnEditorActionListener((v, actionId, event) -> {
            boolean isEnter = event != null && event.getAction() == KeyEvent.ACTION_DOWN
                && event.getKeyCode() == KeyEvent.KEYCODE_ENTER;
            if (actionId == EditorInfo.IME_ACTION_SEARCH || actionId == EditorInfo.IME_ACTION_GO
                    || actionId == EditorInfo.IME_ACTION_DONE || isEnter) {
                callbacks.onSubmit();
                return true;
            }
            return false;
        });
    }

    boolean isFocused() {
        return focused;
    }

    void setTextProgrammatically(String value) {
        String current = editText.getText() != null ? editText.getText().toString() : "";
        if (current.equals(value)) return;
        updatingText = true;
        try {
            editText.setText(value);
            editText.setSelection(value.length());
        } finally {
            updatingText = false;
        }
    }

    void focusAndShowIme() {
        editText.requestFocus();
        InputMethodManager imm = (InputMethodManager) context.getSystemService(Context.INPUT_METHOD_SERVICE);
        if (imm != null) imm.showSoftInput(editText, InputMethodManager.SHOW_IMPLICIT);
    }

    void hideIme() {
        editText.clearFocus();
        if (fallbackFocusTarget != null) fallbackFocusTarget.requestFocus();
        InputMethodManager imm = (InputMethodManager) context.getSystemService(Context.INPUT_METHOD_SERVICE);
        if (imm != null) imm.hideSoftInputFromWindow(editText.getWindowToken(), 0);
    }
}
