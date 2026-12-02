#pragma once

// Shared 400x300 e-paper weather layout (Ui_* fonts, top panel, battery panel,
// two value columns, five-day forecast). It has no global `display` and no
// project config: the caller passes the GxEPD2/Adafruit_GFX display and plain
// data, so every display project looks the same and differs only in data and
// Options. A project adapter is ~15 lines: build two SideData, set Options,
// call Renderer::draw() and Renderer::forecast() (see meteo_station_chotebor_home).
//
// Text is Windows-1250 (see fonts/NOTICE); strings with diacritics are written
// as "\xEC"-style escapes.

#include <Arduino.h>
#include <Adafruit_GFX.h>

#include "fonts/UiBold13px.h"
#include "fonts/UiBold14px.h"
#include "fonts/UiBold16px.h"
#include "fonts/UiBold18px.h"
#include "fonts/UiBold27px.h"
#include "fonts/UiBold30px.h"
#include "fonts/UiSemibold13px.h"
#include "fonts/UiSemibold16px.h"
#include "fonts/UiSemibold18px.h"

#include "epaper_images.h"
#include "forecast_display.h"

namespace meteo_station_common {
namespace ui {

inline constexpr uint16_t kBlack = 0x0000; // GxEPD_BLACK

// One value column. Empty strings are shown as "--".
struct SideData {
    String temp;               // degrees C, any decimal text
    String hum;                // % relative humidity
    String extra;              // pressure (hPa) or CO2 (ppm)
    float batteryVoltage = 0;  // <= 0: not available
    String ageText;            // e.g. "před 2 h"; empty = fresh data
};

struct Options {
    const char *leftLabel = "VENKU";
    const char *rightLabel = "DOMA";
    const uint8_t *leftExtraIcon = pressureIcon;
    const uint8_t *rightExtraIcon = co2Icon;
    const char *leftExtraUnit = "hPa";
    const char *rightExtraUnit = "ppm";

    // This board's own battery in the top-right corner; off for projects whose
    // display unit already shows its battery in a column.
    bool showOwnBattery = true;
    float ownBatteryPercent = 0;
    bool ownBatteryCharging = false;
};

inline String batteryPercentText(float voltage) {
    float p = (voltage - 3.0f) / (4.2f - 3.0f) * 100.0f;
    p = constrain(p, 0.0f, 100.0f);
    return String(p, 0);
}

// One-decimal number with a Czech decimal comma; "--" when the value is empty.
inline String formatDecimal(const String &raw) {
    if (!raw.length()) return String("--");
    const float v = raw.toFloat();
    if (isnan(v)) return String("--");
    String s = String(v, 1);
    if (s == "-0.0") s = "0.0"; // a tiny negative value must not print as -0,0
    s.replace('.', ',');
    return s;
}

// Relative humidity, one decimal with a comma, clamped to 0..100; 100 is shown as "100".
inline String formatHumidity(const String &raw) {
    if (!raw.length()) return String("--");
    float v = raw.toFloat();
    if (isnan(v)) return String("--");
    v = constrain(v, 0.0f, 100.0f);
    if (v >= 99.95f) return String("100"); // never "100,0"
    String s = String(v, 1);
    s.replace('.', ',');
    return s;
}

inline String formatWhole(const String &raw) {
    if (!raw.length()) return String("--");
    const float v = raw.toFloat();
    if (isnan(v)) return String("--");
    return String(lround(v));
}

// "23.5. 02:24" -> "23.5. 2:24"
inline String stripLeadingZeroHour(const String &dt) {
    int spaceIdx = dt.indexOf(' ');
    if (spaceIdx < 0 || spaceIdx + 1 >= (int)dt.length()) return dt;
    if (dt[spaceIdx + 1] == '0') {
        String result = dt;
        result.remove(spaceIdx + 1, 1);
        return result;
    }
    return dt;
}

inline constexpr int kForecastLineY = 177; // value columns end here

inline ForecastFonts forecastFonts() {
    return ForecastFonts{&Ui_Bold14px, &Ui_Semibold18px, &Ui_Semibold13px, &Ui_Semibold16px,
                         /*dayX*/ -1, /*tempBaseline*/ 230, /*iconY*/ 234,
                         /*rainBaseline*/ 294, /*slashGap*/ 3, /*rainBold*/ true,
                         /*lineY*/ kForecastLineY, /*dayBaseline*/ 202,
                         /*firstColumnShift*/ -4, /*dayBold*/ true, /*dayShift*/ -2, /*columnPitch*/ 78};
}

template <typename Display>
class Renderer {
public:
    explicit Renderer(Display &d) : display(d) {}

    void draw(const String &datetime, const SideData &left, const SideData &right, const Options &opt) {
        topPanel(datetime, opt);
        batteryEntry(opt.leftLabel, 3, left.batteryVoltage, 160);
        batteryEntry(opt.rightLabel, 207, right.batteryVoltage, 360);
        column(left, 0, 5, 155, opt.leftExtraIcon, opt.leftExtraUnit);
        display.drawLine(200, 35, 200, kForecastLineY, kBlack);
        display.drawLine(201, 35, 201, kForecastLineY, kBlack); // 2 px line
        column(right, 205, 210, 150, opt.rightExtraIcon, opt.rightExtraUnit);
    }

    template <typename Prediction, typename IconFor>
    void forecast(const Prediction &prediction, IconFor iconFor) {
        printForecast(display, prediction, iconFor, kBlack, forecastFonts());
    }

private:
    Display &display;

    // Nearest-neighbor downscale of a 1bpp PROGMEM bitmap.
    void drawBitmapScaled(const uint8_t *bitmap, int srcW, int srcH, int x, int y, int dstW, int dstH) {
        const int byteWidth = (srcW + 7) / 8;
        for (int ty = 0; ty < dstH; ty++) {
            const int sy = ty * srcH / dstH;
            for (int tx = 0; tx < dstW; tx++) {
                const int sx = tx * srcW / dstW;
                const uint8_t byte = pgm_read_byte(&bitmap[sy * byteWidth + sx / 8]);
                if (byte & (0x80 >> (sx % 8))) display.drawPixel(x + tx, y + ty, kBlack);
            }
        }
    }

    void topPanel(const String &datetime, const Options &opt) {
        const GFXfont *font = &Ui_Bold18px;
        display.setFont(font);
        int16_t zx, zy;
        uint16_t zw, zh;
        display.getTextBounds("0", 0, 0, &zx, &zy, &zw, &zh);
        const int16_t baseline = (35 - (int16_t)zh) / 2 - zy;

        drawBitmapScaled(updateIcon, 30, 30, 1, 2, 28, 28);
        display.setFont(font);
        display.setCursor(30, baseline);
        display.print(stripLeadingZeroHour(datetime));

        if (opt.showOwnBattery) {
            const String pct = String(opt.ownBatteryPercent, 0) + " %";
            const String status = opt.ownBatteryCharging ? String("~") + pct : pct;
            int16_t bx, by;
            uint16_t bw, bh;
            display.setFont(font);
            display.getTextBounds(status, 0, 0, &bx, &by, &bw, &bh);
            const int16_t textLeft = display.width() - bw - 4;
            display.setCursor(textLeft - bx, baseline);
            display.print(status);
            if (opt.ownBatteryCharging) {
                const int16_t x = textLeft - 14; // 10 px bolt + 4 px gap
                const int16_t y = baseline + zy + ((int16_t)zh - 16) / 2;
                display.fillTriangle(x + 7, y, x, y + 9, x + 6, y + 9, kBlack);
                display.fillTriangle(x + 3, y + 16, x + 10, y + 6, x + 4, y + 6, kBlack);
            }
        }

        display.drawLine(0, 35, 400, 35, kBlack);
        display.drawLine(0, 36, 400, 36, kBlack); // 2 px line
    }

    // Label on the left, percentage right-aligned just before the battery icon.
    void batteryEntry(const char *label, int16_t labelX, float voltage, int16_t iconX) {
        const int16_t baseline = 60;
        display.setFont(&Ui_Bold16px);
        display.setCursor(labelX, baseline);
        display.print(label);

        const String text = voltage > 0 ? batteryPercentText(voltage) + "%" : String("--");
        int16_t bx, by;
        uint16_t bw, bh;
        display.getTextBounds(text, 0, 0, &bx, &by, &bw, &bh);
        display.setCursor(iconX - 3 - (int16_t)bw - bx, baseline);
        display.print(text);
        display.drawBitmap(iconX, 30, batteryIcon, 40, 40, kBlack);
    }

    // Temperature in the largest bold font that fits maxWidth, then a degree ring and "C".
    void temperature(const String &value, int16_t x, int16_t baseline, int16_t maxWidth) {
        struct Style { const GFXfont *font; uint8_t r; };
        static const Style styles[] = {{&Ui_Bold30px, 3}, {&Ui_Bold27px, 2}, {&Ui_Bold18px, 2}};
        const int count = sizeof(styles) / sizeof(styles[0]);
        for (int i = 0; i < count; i++) {
            const Style &st = styles[i];
            display.setFont(st.font);
            int16_t bx, by, cx0, cy0, zx, zy;
            uint16_t bw, bh, cw, ch, zw, zh;
            display.getTextBounds(value, 0, 0, &bx, &by, &bw, &bh);
            display.getTextBounds("C", 0, 0, &cx0, &cy0, &cw, &ch);
            display.getTextBounds("0", 0, 0, &zx, &zy, &zw, &zh);
            const int16_t outer = st.r + 2;
            const int16_t ringCx = bx + bw + 6 + outer;
            const int16_t total = ringCx + outer + 3 + cx0 + cw;
            if (total > maxWidth && i < count - 1) continue;

            display.setCursor(x, baseline);
            display.print(value);
            const int16_t cy = baseline + zy + outer; // ring top aligned with the digits
            for (uint8_t d = 0; d < 3; d++) display.drawCircle(x + ringCx, cy, st.r + d, kBlack);
            display.setCursor(x + ringCx + outer + 3, baseline);
            display.print("C");
            return;
        }
    }

    void column(const SideData &d, int16_t left, int16_t ageX, int16_t tempMaxWidth,
                const uint8_t *extraIcon, const char *extraUnit) {
        if (d.ageText.length()) {
            display.setFont(&Ui_Bold13px);
            display.setCursor(ageX, 70);
            display.print(d.ageText);
        }

        display.drawBitmap(left, 70, tempIcon, 30, 30, kBlack);
        temperature(formatDecimal(d.temp), left + 40, 100, tempMaxWidth);

        display.drawBitmap(left, 108, humidityIcon, 30, 30, kBlack);
        display.setFont(&Ui_Bold18px);
        display.setCursor(left + 40, 131);
        display.print(formatHumidity(d.hum));
        display.print(" %");

        display.drawBitmap(left, 142, extraIcon, 30, 30, kBlack);
        display.setFont(&Ui_Bold18px);
        display.setCursor(left + 40, 165);
        if (d.extra.length()) {
            display.print(formatWhole(d.extra));
            display.print(" ");
            display.print(extraUnit);
        } else {
            display.print("--");
        }
    }
};

} // namespace ui
} // namespace meteo_station_common
