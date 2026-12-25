package com.wrappy.link;

import org.json.JSONException;
import org.json.JSONObject;

final class Json {
    private Json() {
    }

    /** Create an object from its keys, each followed by its value. */
    static JSONObject of(Object... entries) {
        JSONObject json = new JSONObject();
        try {
            for (int i = 0; i < entries.length; i += 2) {
                json.put((String) entries[i], entries[i + 1]);
            }
        } catch (JSONException e) {
            throw new IllegalArgumentException(e);
        }
        return json;
    }
}
