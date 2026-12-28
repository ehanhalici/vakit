package io.github.ehanhalici.vakit;

import android.app.Activity;
import android.content.res.AssetManager;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.content.res.ColorStateList;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.view.Gravity;
import android.view.View;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.nio.charset.StandardCharsets;

/** Saatteki uygulama: günün vakitleri, yer seçimi ve hesap ayarları. Kutucuklar ve kadran alanları buradaki yeri kullanır. */
public final class MainActivity extends Activity {
    private static native String[] search(AssetManager assets, byte[] query, int limit);
    private static native void choose(String folder, int index);
    private static native int[] method(String folder);
    private static native void setMethod(String folder, int asr, int highLatitude);

    private static final int RESULTS = 30;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable refresh = this::showDay;
    private String folder;
    private boolean searching;
    private LinearLayout results;

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        folder = getFilesDir().getPath();
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (!searching) showDay();
    }

    @Override
    protected void onPause() {
        super.onPause();
        handler.removeCallbacks(refresh);
    }

    @Override
    @SuppressWarnings("deprecation")
    public void onBackPressed() {
        if (searching && State.read(this) != null) showDay();
        else super.onBackPressed();
    }

    // --- Günün vakitleri ve ayarlar ---

    private void showDay() {
        handler.removeCallbacks(refresh);
        State s = State.read(this);
        if (s == null) {
            showSearch();
            return;
        }
        searching = false;
        LinearLayout list = page();
        list.addView(button(s.place, getString(R.string.choose_place), R.color.accent, view -> showSearch()));
        list.addView(text(s.hijri, 14, R.color.dim, Gravity.CENTER));
        list.addView(gap(6));
        String[] names = getResources().getStringArray(R.array.vakitler);
        for (int i = 0; i < 6; i++) {
            boolean next = i == s.next, kerahat = s.inKerahat && i == s.current, past = !next && s.times[i] <= s.now;
            int color = kerahat ? R.color.kerahat : past ? R.color.dim : R.color.text;
            LinearLayout row = new LinearLayout(this);
            row.setPadding(size(12), size(3), size(12), size(3));
            row.addView(text(names[i], 17, next && !kerahat ? R.color.accent : color, Gravity.START), new LinearLayout.LayoutParams(0, -2, 1));
            row.addView(text(s.clocks[i], 18, color, Gravity.END));
            if (next) row.setBackground(rounded(getColor(R.color.marked), 14));
            list.addView(row);
        }
        list.addView(gap(12));
        int[] method = method(folder);
        list.addView(option(R.string.asr, R.array.asr_choices, method[0], choice -> setMethod(folder, choice, method[1])));
        list.addView(gap(6));
        list.addView(option(R.string.high_latitude, R.array.high_latitude_choices, method[1], choice -> setMethod(folder, method[0], choice)));
        list.addView(gap(10));
        list.addView(text(getString(R.string.help), 13, R.color.dim, Gravity.CENTER));
        handler.postDelayed(refresh, (long) Math.max(1000, s.refresh * 1000 - System.currentTimeMillis() + 200));
    }

    private interface Choice {
        void set(int choice);
    }

    /** Dokundukça sıradaki seçeneğe geçer. */
    private View option(int title, int choices, int current, Choice choice) {
        String[] names = getResources().getStringArray(choices);
        return button(getString(title), names[current], R.color.text, view -> {
            choice.set((current + 1) % names.length);
            Refresh.all(this);
            int position = scroll().getScrollY();
            showDay();
            scroll().post(() -> scroll().setScrollY(position));
        });
    }

    // --- Yer seçimi ---

    private void showSearch() {
        handler.removeCallbacks(refresh);
        searching = true;
        LinearLayout list = page();
        EditText query = new EditText(this);
        query.setHint(R.string.search_hint);
        query.setTextSize(15);
        query.setSingleLine();
        query.setGravity(Gravity.CENTER);
        query.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_POSTAL_ADDRESS);
        query.setImeOptions(EditorInfo.IME_ACTION_SEARCH);
        query.setBackground(rounded(getColor(R.color.night), 20));
        query.setTextColor(getColor(R.color.text));
        query.setHintTextColor(getColor(R.color.dim));
        query.setPadding(size(12), size(9), size(12), size(9));
        list.addView(query);
        list.addView(gap(6));
        results = new LinearLayout(this);
        results.setOrientation(LinearLayout.VERTICAL);
        list.addView(results);
        query.setOnEditorActionListener((view, action, event) -> {
            getSystemService(InputMethodManager.class).hideSoftInputFromWindow(view.getWindowToken(), 0);
            return true;
        });
        query.addTextChangedListener(new TextWatcher() {
            @Override
            public void beforeTextChanged(CharSequence text, int start, int count, int after) {}

            @Override
            public void onTextChanged(CharSequence text, int start, int before, int count) {}

            @Override
            public void afterTextChanged(Editable text) {
                showResults(text.toString().trim());
            }
        });
        showResults("");
    }

    /** Yazılmadan önce Türkiye'nin en kalabalık yerleri. */
    private void showResults(String query) {
        String[] found = search(getAssets(), (query.isEmpty() ? "türkiye" : query).getBytes(StandardCharsets.UTF_8), RESULTS);
        results.removeAllViews();
        for (int i = 0; i < found.length; i += 2) {
            int index = i / 2;
            results.addView(button(found[i], found[i + 1], R.color.text, view -> {
                choose(folder, index);
                Refresh.all(this);
                getSystemService(InputMethodManager.class).hideSoftInputFromWindow(view.getWindowToken(), 0);
                showDay();
            }));
            results.addView(gap(6));
        }
        if (found.length == 0) results.addView(text(getString(R.string.not_found), 15, R.color.dim, Gravity.CENTER));
    }

    // --- Parçalar ---

    /** Yuvarlak ekranda ilk ve son satır da ortaya gelebilsin diye üstte ve altta boşluk vardır. */
    private LinearLayout page() {
        ScrollView scroll = new ScrollView(this);
        scroll.setId(android.R.id.list);
        scroll.setFocusableInTouchMode(true);  // döner çerçeve ve taç kaydırsın
        LinearLayout list = new LinearLayout(this);
        list.setOrientation(LinearLayout.VERTICAL);
        int width = getResources().getDisplayMetrics().widthPixels, height = getResources().getDisplayMetrics().heightPixels;
        boolean round = getResources().getConfiguration().isScreenRound();
        list.setPadding(width * (round ? 11 : 4) / 100, height * (round ? 18 : 4) / 100, width * (round ? 11 : 4) / 100, height * (round ? 32 : 8) / 100);
        scroll.addView(list);
        setContentView(scroll);
        scroll.requestFocus();
        return list;
    }

    private ScrollView scroll() {
        return findViewById(android.R.id.list);
    }

    private int size(float dp) {
        return Math.round(dp * getResources().getDisplayMetrics().density);
    }

    private View gap(int dp) {
        View view = new View(this);
        view.setLayoutParams(new LinearLayout.LayoutParams(-1, size(dp)));
        return view;
    }

    private GradientDrawable rounded(int color, float radius) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(color);
        shape.setCornerRadius(size(radius));
        return shape;
    }

    private TextView text(String value, float size, int color, int gravity) {
        TextView view = new TextView(this);
        view.setText(value);
        view.setTextSize(size);
        view.setTextColor(getColor(color));
        view.setGravity(gravity);
        return view;
    }

    private View button(String title, String detail, int color, View.OnClickListener action) {
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(size(14), size(7), size(14), size(8));
        box.setMinimumHeight(size(48));
        box.setGravity(Gravity.CENTER);
        box.addView(text(title, 16, color, Gravity.CENTER));
        box.addView(text(detail, 12, R.color.dim, Gravity.CENTER));
        box.setBackground(new RippleDrawable(ColorStateList.valueOf(getColor(R.color.bar)), rounded(getColor(R.color.night), 22), null));
        box.setOnClickListener(action);
        return box;
    }
}
