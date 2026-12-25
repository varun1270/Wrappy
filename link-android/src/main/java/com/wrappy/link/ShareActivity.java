package com.wrappy.link;

import android.app.Activity;
import android.content.ClipData;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.widget.Toast;

import java.util.ArrayList;

/** "Send to Mac" in the share menu of the other apps. */
public final class ShareActivity extends Activity {
    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        Toast.makeText(this, share(getIntent()), Toast.LENGTH_SHORT).show();
        finish();
    }

    private String share(Intent intent) {
        if (LinkService.connectedMacs().isEmpty()) {
            LinkService.start(this);
            return "No Mac is connected";
        }
        ArrayList<Uri> uris = new ArrayList<>();
        if (Intent.ACTION_SEND_MULTIPLE.equals(intent.getAction())) {
            ArrayList<Uri> list = intent.getParcelableArrayListExtra(Intent.EXTRA_STREAM);
            if (list != null) {
                uris.addAll(list);
            }
        } else if (intent.getParcelableExtra(Intent.EXTRA_STREAM) != null) {
            uris.add(intent.getParcelableExtra(Intent.EXTRA_STREAM));
        }
        // another app must not make this one send its private files
        uris.removeIf(uri -> uri == null || !"content".equals(uri.getScheme()));
        if (uris.isEmpty()) {
            CharSequence text = intent.getCharSequenceExtra(Intent.EXTRA_TEXT);
            if (text == null) {
                return "This can not be sent";
            }
            String string = text.toString().trim();
            if (string.matches("https?://\\S+")) {
                LinkService.send(Json.of("type", "url", "url", string));
                return "Link sent to your Mac";
            }
            return ClipboardActivity.send(text);
        }
        return offer(this, uris);
    }

    static String offer(Activity activity, ArrayList<Uri> uris) {
        ClipData clip = ClipData.newRawUri("files", uris.get(0));
        for (int i = 1; i < uris.size(); ++i) {
            clip.addItem(new ClipData.Item(uris.get(i)));
        }
        Intent offer = new Intent(activity, LinkService.class).setAction(LinkService.ACTION_OFFER)
                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        offer.setClipData(clip);
        activity.startService(offer);
        return uris.size() == 1 ? "Sending to your Mac" : "Sending " + uris.size() + " files to your Mac";
    }
}
