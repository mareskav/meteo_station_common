#pragma once

#include <Arduino.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Update.h>

#include <ota_update/send_email.h>
#include <config.h>


// ---- State ----
inline String newFirmwareVersion;
inline int totalLength = 0;
inline int currentLength = 0;


// Pokud chceš někdy přejít na CA cert, udělej si v config.h třeba OTA_ROOT_CA
// a tady to přepni z setInsecure() na setCACert().
inline void setupTlsClient(WiFiClientSecure &client) {
    client.setInsecure(); // TODO: bezpečnější je client.setCACert(...)
}


// Vrací true, pokud je to takový fail, kdy má smysl zkusit fallback
inline bool shouldTryFallback(int httpCode) {
    // token expired / forbidden / not found / server errors / timeouts apod.
    return httpCode == 401 || httpCode == 403 || httpCode == 404 ||
           httpCode == 408 || httpCode == 429 ||
           (httpCode >= 500 && httpCode <= 599) ||
           httpCode < 0; // typicky connection / TLS / timeout
}


inline bool httpGetText(const char *url, bool useAuth, String &out, int &codeOut) {
    WiFiClientSecure client;
    setupTlsClient(client);

    HTTPClient http;

    if (!http.begin(client, url)) {
        codeOut = -1;
        return false;
    }

    if (useAuth) {
        http.addHeader(F("Authorization"), "Bearer " GITHUB_TOKEN);
    }

    const int code = http.GET();
    codeOut = code;

    if (code == HTTP_CODE_OK) {
        out = http.getString();
        http.end();
        return true;
    }

    http.end();
    return false;
}


inline bool httpStreamToUpdate(const char *url, bool useAuth, int &codeOut) {
    WiFiClientSecure client;
    setupTlsClient(client);

    HTTPClient http;

    if (!http.begin(client, url)) {
        codeOut = -1;
        return false;
    }

    if (useAuth) {
        http.addHeader(F("Authorization"), "Bearer " GITHUB_TOKEN);
    }

    const int httpCode = http.GET();
    codeOut = httpCode;

    if (httpCode != HTTP_CODE_OK) {
        http.end();
        return false;
    }

    totalLength = http.getSize();
    if (totalLength <= 0) {
        http.end();
        return false;
    }

    if (!Update.begin(totalLength)) {
        http.end();
        return false;
    }

    WiFiClient *stream = http.getStreamPtr();
    const size_t written = Update.writeStream(*stream);

    http.end();

    if (written != (size_t)totalLength) {
        Update.abort();
        return false;
    }

    if (!Update.end()) {
        return false;
    }

    return true;
}

// ---- Public API ----

// 0 = není co updatovat / nepodařilo se zjistit verzi
// 1 = je k dispozici nová verze (uloženo do newFirmwareVersion)
inline int checkFirmwareVersion() {
    String payload;
    int code = 0;

    // PRIMARY: GitHub (auth)
    if (!httpGetText(FW_VERSION_URL_GITHUB, true, payload, code)) {
        sendLog("warn", "Primary version check failed (" + String(code) + "), trying R2...");

        // FALLBACK: Cloudflare R2 (no auth)
        int code2 = 0;
        if (!httpGetText(FW_VERSION_URL_CLOUDFLARE_R2, false, payload, code2)) {
            sendLog("error", "Version check failed on all sources (" + String(code) + "/" + String(code2) + ")");
            return 0;
        }
    }

    payload.trim();
    if (payload.startsWith("\"") && payload.endsWith("\"") && payload.length() > 1) {
        payload = payload.substring(1, payload.length() - 1);
    }

    if (payload == firmwareVersion) {
        sendLog("info", "Device already on latest firmware version: " + String(firmwareVersion));
        return 0;
    }

    newFirmwareVersion = payload;
    sendLog("info", "New firmware detected: " + String(newFirmwareVersion));
    return 1;
}


inline void downloadAndUpdateFirmware() {
    sendLog("info", "Start firmware update.");

    currentLength = 0;
    totalLength = 0;

    // PRIMARY: GitHub (auth)
    int code = 0;
    bool ok = httpStreamToUpdate(FW_BIN_URL_GITHUB, true, code);

    if (!ok && shouldTryFallback(code)) {
        sendLog("warn", "Primary firmware download failed (" + String(code) + "), trying R2...");

        // FALLBACK: R2 (no auth)
        int code2 = 0;
        ok = httpStreamToUpdate(FW_BIN_URL_CLOUDFLARE_R2, false, code2);

        if (!ok) {
            sendLog("error", "Firmware update failed on all sources (" + String(code) + "/" + String(code2) + ")");
            return;
        }
    } else if (!ok) {
        // fail, ale nechceme fallback (např. 400/413 apod.)
        sendLog("error", "Firmware update failed (" + String(code) + "), not trying fallback");
        return;
    }

    sendLog("info", "Update OK, restarting to version: " + newFirmwareVersion);
    sendEmail(newFirmwareVersion);
    ESP.restart();
}

// Pokud někde ještě používáš chunked update, nechávám to tu.
// (Ale v tomhle souboru už jedeme čistě Update.writeStream.)
inline void updateFirmware(uint8_t *data, size_t len) {
    Update.write(data, len);
    currentLength += (int)len;
    Serial.print('.');

    if (currentLength != totalLength) return;

    Update.end(true);
    sendEmail(newFirmwareVersion);
    sendLog("info", "Update Success, Total Size: " + String(currentLength) + ". Rebooting...");
    ESP.restart();
}
