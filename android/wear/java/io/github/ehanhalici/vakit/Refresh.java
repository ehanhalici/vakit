package io.github.ehanhalici.vakit;

import android.content.BroadcastReceiver;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import androidx.wear.tiles.TileService;
import androidx.wear.tiles.TileUpdateRequester;
import androidx.wear.watchface.complications.datasource.ComplicationDataSourceUpdateRequester;

/** Saatin değişmesi ve uygulamanın güncellenmesi. Yer ve ayar değişince ekran da çağırır. */
public final class Refresh extends BroadcastReceiver {
    @Override
    public void onReceive(Context context, Intent intent) {
        all(context.getApplicationContext());  // alıcının kendi bağlamı hizmete bağlanamaz
    }

    /** Ekli kutucukları ve kadrandaki alanları yeniden sordurur. */
    static void all(Context context) {
        TileUpdateRequester tiles = TileService.getUpdater(context);
        tiles.requestUpdate(Tiles.Countdown.class);
        tiles.requestUpdate(Tiles.Day.class);
        tiles.requestUpdate(Tiles.Agenda.class);
        tiles.requestUpdate(Tiles.Horizon.class);
        for (Class<?> kind : new Class<?>[] {Complications.Next.class, Complications.Left.class}) {
            ComplicationDataSourceUpdateRequester.create(context, new ComponentName(context, kind)).requestUpdateAll();
        }
    }
}
