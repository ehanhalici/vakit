package io.github.ehanhalici.vakit.benchmark;

import android.os.IBinder;
import android.os.ParcelFileDescriptor;
import java.io.ByteArrayOutputStream;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;

/** Kabuk komutu, dosya ve sistem servisi okuma. */
final class Shell {
    static String run(String command) throws Exception {
        Process process = new ProcessBuilder("sh", "-c", command).redirectErrorStream(true).start();
        process.getOutputStream().close();
        String text = all(process.getInputStream());
        process.waitFor();
        return text;
    }

    /** Dosya yoksa (süreç bitmiş, çekirdek kapanmış olabilir) boş metin. */
    static String read(String path) {
        try (InputStream file = new FileInputStream(path)) {
            return all(file);
        } catch (IOException error) {
            return "";
        }
    }

    /** `dumpsys` ile aynı metin, yeni bir süreç açmadan. */
    static String dump(String service, String... arguments) throws Exception {
        IBinder binder = (IBinder) Class.forName("android.os.ServiceManager").getMethod("getService", String.class).invoke(null, service);
        if (binder == null) return "";
        ParcelFileDescriptor[] pipe = ParcelFileDescriptor.createPipe();
        Thread writer = new Thread(() -> {
            try (ParcelFileDescriptor end = pipe[1]) {
                binder.dump(end.getFileDescriptor(), arguments);
            } catch (Exception ignored) {
            }
        });
        writer.start();
        try (InputStream input = new ParcelFileDescriptor.AutoCloseInputStream(pipe[0])) {
            return all(input);
        }
    }

    private static String all(InputStream input) throws IOException {
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        byte[] part = new byte[16384];
        for (int n; (n = input.read(part)) > 0; ) bytes.write(part, 0, n);
        return bytes.toString("UTF-8");
    }
}
