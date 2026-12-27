package io.github.ehanhalici.vakit.benchmark;

import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Pilin anlık durumu. Akım yalnız kablo çekiliyken telefonun tüketimidir. */
final class Battery {
    boolean plugged;
    double current, voltage, temperature, level;  // mA, V, °C, %

    static Battery read() throws Exception {
        String text = Shell.dump("batteryproperties");
        if (text.isEmpty()) text = Shell.dump("battery");
        Battery b = new Battery();
        b.plugged = Pattern.compile("(ac|usb|wireless|powered): (1|true)", Pattern.CASE_INSENSITIVE).matcher(text).find();
        b.current = Math.abs(number(text, "current now: (-?[0-9]+)")) / 1000;
        b.voltage = number(text, "[^_]voltage: ([0-9]+)") / 1000;
        b.temperature = number(text, "temp(?:erature)?: ([0-9]+)") / 10;
        b.level = number(text, "level: ([0-9]+)");
        return b;
    }

    private static double number(String text, String pattern) {
        Matcher m = Pattern.compile(pattern).matcher(text);
        return m.find() ? Double.parseDouble(m.group(1)) : 0;
    }
}
