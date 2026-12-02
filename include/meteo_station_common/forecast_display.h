#pragma once

// Five-day forecast renderer for the 400x300 e-paper layout shared by the
// display projects. It has no dependency on a global `display` or a project
// config.h: the caller passes the GxEPD2/Adafruit_GFX display and an icon lookup.
//
// `Prediction` must expose `fiveDays[5]`, each with `day`, `maxTemp`, `minTemp`,
// `rainProbability` (C strings; empty = not available) and `iconCode` (int).
// `iconFor(int iconCode)` returns the 40x40 bitmap to draw
// (see weather_icons.h: forecastCodeToIcon).

#include <Arduino.h>
#include <Adafruit_GFX.h>
#include <Fonts/FreeSans9pt7b.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSans12pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>

namespace meteo_station_common {

inline constexpr int FORECAST_DAYS = 5;
inline constexpr int FORECAST_COLUMN_WIDTH = 80;

// Fonts used by the forecast; a project can pass its own (defaults: FreeSans).
struct ForecastFonts {
    const GFXfont *day = &FreeSansBold9pt7b;        // day name
    const GFXfont *value = &FreeSansBold12pt7b;     // temperatures and rain %
    const GFXfont *valueSmall = &FreeSansBold9pt7b; // used when `value` does not fit
    const GFXfont *rain = nullptr;                  // rain %; nullptr = same as `value`

    // Layout. The defaults reproduce the original FreeSans layout.
    int dayX = 10;            // day name offset from the column's left edge; -1 = centered
    int tempBaseline = 235;   // max/min temperature baseline
    int iconY = 240;          // top of the 40x40 weather icon
    int rainBaseline = 297;   // rain % baseline
    int slashGap = -1;        // px around the slash; -1 = plain " / " with spaces
    bool rainBold = false;    // print rain % twice, 1 px apart, for a wider stroke
    int lineY = 180;          // top of the 2 px line above the forecast
    int dayBaseline = 205;    // day name baseline
    int firstColumnShift = 0; // px shift of the first day column (negative = left)
    bool dayBold = false;     // print day name twice, 1 px apart, for a wider stroke
    int dayShift = 0;         // px shift of every day name (negative = left)
    int columnPitch = FORECAST_COLUMN_WIDTH; // distance between day columns; smaller pulls the right-hand days left
};

// Whole-degree temperature text; "--" when unavailable. Rounding to an integer first
// avoids "-0" (String(-0.3, 0) prints "-0") for values between -0.5 and 0.
inline String formatForecastTemp(const char *value) {
    if (value[0] == '\0') return String("--");
    return String(lround(atof(value)));
}

// "max/min" centered in its forecast column, using a smaller font if it does not fit.
// With `fonts.slashGap` >= 0 the slash is drawn with that many px on each side
// instead of spaces, which is narrower than a " / " in a font with wide spaces.
template <typename Display>
void printForecastTemperature(Display &display, const String &maxText, const String &minText,
                              int columnLeft, const ForecastFonts &fonts = ForecastFonts{}) {
    const int y = fonts.tempBaseline;
    int16_t bx, by;
    uint16_t bw, bh;
    if (fonts.slashGap < 0) {
        const String text = maxText + " / " + minText;
        display.setFont(fonts.value);
        display.getTextBounds(text, 0, 0, &bx, &by, &bw, &bh);
        if (bw > 76) {
            display.setFont(fonts.valueSmall);
            display.getTextBounds(text, 0, 0, &bx, &by, &bw, &bh);
        }
        display.setCursor(columnLeft + (FORECAST_COLUMN_WIDTH - bw) / 2 - bx, y);
        display.print(text);
        return;
    }

    uint16_t wMax, wSlash, wMin;
    int16_t xMax, xSlash, xMin;
    int total;
    const GFXfont *candidates[2] = {fonts.value, fonts.valueSmall};
    for (const GFXfont *font : candidates) {
        display.setFont(font);
        display.getTextBounds(maxText, 0, 0, &xMax, &by, &wMax, &bh);
        display.getTextBounds("/", 0, 0, &xSlash, &by, &wSlash, &bh);
        display.getTextBounds(minText, 0, 0, &xMin, &by, &wMin, &bh);
        total = wMax + fonts.slashGap + wSlash + fonts.slashGap + wMin;
        if (total <= 76) break;
    }
    int x = columnLeft + (FORECAST_COLUMN_WIDTH - total) / 2;
    display.setCursor(x - xMax, y);
    display.print(maxText);
    x += wMax + fonts.slashGap;
    display.setCursor(x - xSlash, y);
    display.print("/");
    x += wSlash + fonts.slashGap;
    display.setCursor(x - xMin, y);
    display.print(minText);
}

template <typename Display>
void printRainEstimate(Display &display, const char *value, int columnLeft, uint16_t color,
                       bool snow = false, const ForecastFonts &fonts = ForecastFonts{}) {
    const bool available = value[0] != '\0';
    const String text = available ? String(atof(value), 0) + "%" : String("--");
    int16_t bx, by;
    uint16_t bw, bh;
    const int iconWidth = (available && snow) ? 8 : 0;
    const int gap = (available && snow) ? 4 : 0;
    display.setFont(fonts.rain ? fonts.rain : fonts.value);
    display.getTextBounds(text, 0, 0, &bx, &by, &bw, &bh);
    if (bw + iconWidth + gap > 76) {
        display.setFont(fonts.valueSmall);
        display.getTextBounds(text, 0, 0, &bx, &by, &bw, &bh);
    }
    const int left = columnLeft + (FORECAST_COLUMN_WIDTH - iconWidth - gap - bw) / 2;
    if (available && snow) {
        // Snowflake when snow (or rain with snow) is forecast for the day.
        const int cx = left + 4, cy = fonts.rainBaseline - 8; // centred on the digits
        display.drawLine(cx - 5, cy, cx + 5, cy, color);
        display.drawLine(cx, cy - 5, cx, cy + 5, color);
        display.drawLine(cx - 4, cy - 4, cx + 4, cy + 4, color);
        display.drawLine(cx - 4, cy + 4, cx + 4, cy - 4, color);
    }
    for (int dx = 0; dx <= (fonts.rainBold ? 1 : 0); dx++) {
        display.setCursor(left + iconWidth + gap - bx + dx, fonts.rainBaseline);
        display.print(text);
    }
}

template <typename Display, typename Prediction, typename IconFor>
void printForecast(Display &display, const Prediction &weatherPrediction,
                   IconFor iconFor, uint16_t color,
                   const ForecastFonts &fonts = ForecastFonts{}) {
    display.drawLine(0, fonts.lineY, 400, fonts.lineY, color);
    display.drawLine(0, fonts.lineY + 1, 400, fonts.lineY + 1, color); // bigger 2 px line

    for (int i = 0; i < FORECAST_DAYS; i++) {
        const int columnLeft = fonts.columnPitch * i + (i == 0 ? fonts.firstColumnShift : 0);
        const int x_cursor = columnLeft + 10;
        const int y_cursor = fonts.dayBaseline;

        const auto &day = weatherPrediction.fiveDays[i];
        const bool dayAvailable = day.day[0] != '\0';
        const String maxTemp = formatForecastTemp(day.maxTemp);
        const String minTemp = formatForecastTemp(day.minTemp);

        // Day
        const char *dayText = dayAvailable ? day.day : "--";
        display.setFont(fonts.day);
        int dayLeft = columnLeft + fonts.dayX + fonts.dayShift;
        if (fonts.dayX < 0) {
            int16_t dbx, dby;
            uint16_t dbw, dbh;
            display.getTextBounds(dayText, 0, 0, &dbx, &dby, &dbw, &dbh);
            dayLeft = columnLeft + (FORECAST_COLUMN_WIDTH - (int)dbw) / 2 - dbx + fonts.dayShift;
        }
        for (int dx = 0; dx <= (fonts.dayBold ? 1 : 0); dx++) {
            display.setCursor(dayLeft + dx, y_cursor);
            display.print(dayText);
        }

        // Max / min temp
        printForecastTemperature(display, maxTemp, minTemp, columnLeft, fonts);

        // Icon
        display.drawBitmap(x_cursor + 7, fonts.iconY, iconFor(dayAvailable ? day.iconCode : 0), 40, 40, color);

        // Meteosource icons 16-24 and 34-36 are snow, rain-and-snow or freezing rain.
        const int code = dayAvailable ? day.iconCode : 0;
        const bool snow = (code >= 16 && code <= 24) || (code >= 34 && code <= 36);
        printRainEstimate(display, dayAvailable ? day.rainProbability : "", columnLeft, color, snow, fonts);
    }
}

} // namespace meteo_station_common
