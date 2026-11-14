#pragma once

#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ESP_Mail_Client.h>
#include <ArduinoJson.h>

#include <config.h>
#include <meteo_station_common/email_helpers.h>


static bool fetchLastCommitMessage(String& outCommitMsg) {
    sendLog("info", "Start fetch Github last commit");
    outCommitMsg = "";

    WiFiClientSecure client;
    client.setInsecure(); // lepší: setCACert(...)

    HTTPClient http;
    if (!http.begin(client, FW_COMMIT_URL)) {
        sendLog("error", "HTTP begin failed");
        return false;
    }

    http.addHeader(F("Authorization"), String(F("Bearer ")) + String(GITHUB_TOKEN));

    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        sendLog("error", "GitHub commit GET failed: " + String(code));
        http.end();
        outCommitMsg = "GET last commit failed (" + String(code) + ")";
        return false;
    }

    JsonDocument filter;
    filter["commit"]["message"] = true;

    JsonDocument doc;
    const DeserializationError err = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
    http.end();

    if (err) {
        sendLog("error", String("JSON parse failed: ") + err.c_str());
        outCommitMsg = "JSON parse failed";
        return false;
    }

    const char* msg = doc["commit"]["message"];
    if (!msg) {
        outCommitMsg = "Commit message missing";
        return false;
    }

    outCommitMsg = msg;

    return true;
}


inline bool sendEmail(const String& newFirmwareVersion) {
    sendLog("info", "Start sending email");
    SMTPSession smtp;
    MailClient.networkReconnect(true);

#ifdef DEBUG
    smtp.debug(1);
#else
    smtp.debug(0);
#endif

    Session_Config cfg;
    cfg.server.host_name = SMTP_HOST;
    cfg.server.port = SMTP_PORT;
    cfg.login.email = SENDER_EMAIL;
    cfg.login.password = SENDER_PASSWORD;

    cfg.time.ntp_server = F("pool.ntp.org,time.nist.gov");

    SMTP_Message msg;
    msg.sender.name = F(DEVICE_NAME);
    msg.sender.email = SENDER_EMAIL;

    msg.subject = String(DEVICE_NAME) + F(" aktualizována");
    msg.addRecipient(RECIPIENT_NAME, RECIPIENT_EMAIL);

    #if ENABLE_SECOND_RECIPIENT
        msg.addRecipient(RECIPIENT_NAME_2, RECIPIENT_EMAIL_2);
    #endif

    String commitMsg;
    if (!fetchLastCommitMessage(commitMsg)) {
        commitMsg = "Nepodařilo se načíst poslední commit.";
    }
    sendLog("info", "Commit: " + String(commitMsg));

    // UTF-8 + QP (diakritika safe)
    msg.html.charSet = F("utf-8");
    msg.html.transfer_encoding = Content_Transfer_Encoding::enc_qp;

    String bullets = meteo::commitToHtmlBullets(commitMsg);
    if (bullets.length() == 0) {
        bullets = F("<li>(bez popisu změn)</li>");
    }

    String html =
      F("<div style=\"font-family:Arial,Helvetica,sans-serif;"
        "color:#2f4468;font-size:14px;line-height:1.4;\">"
        "<h2 style=\"margin-bottom:10px;\">Nová aktualizace</h2>"
        "<p><b>Zařízení:</b> ");
    html += DEVICE_NAME;
    html += F("</p>"
        "<p><b>Verze:</b> ");
    html += meteo::htmlEscape(newFirmwareVersion);
    html += F("</p>"
              "<h3 style=\"margin-top:20px;\">Novinky</h3>"
              "<ul style=\"padding-left:18px;margin-top:8px;\">");
    html += bullets;
    html += F("</ul>"
              "</div>");

    msg.html.content = html.c_str();

    if (!smtp.connect(&cfg)) {
        sendLog("error", String("SMTP connect failed: ") + smtp.errorReason());
        return false;
    }

    if (!MailClient.sendMail(&smtp, &msg)) {
        sendLog("error", String("Send mail failed: ") + smtp.errorReason());
        smtp.closeSession();
        return false;
    }

    smtp.closeSession();
    sendLog("info", "Email sent");
    return true;
}
