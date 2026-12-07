#pragma once

#include <QImage>
#include <QList>
#include <QRect>
#include <QStringList>

namespace capture {

struct GameWindow {
    quintptr handle = 0;
    QRect nativeClient;
    bool foreground = false;
    bool playing = false;
};

struct OcrWord {
    QString text;
    QRect bounds;
};

struct OcrLine {
    QString text;
    QRect bounds;
    QList<OcrWord> words;
};

struct OcrResult {
    QList<OcrLine> lines;
    QString error;
};

GameWindow findGameWindow(quintptr previous = 0);
QRectF defaultChatRegion();
QRect mapRegion(const QRect &nativeClient, const QRectF &normalizedRegion);
QImage grab(const QRect &nativeScreenRect);
QImage grabGameChat(const GameWindow &game, const QRect &nativeScreenRect);

// This function can wait for the system OCR engine. Call it on a worker thread.
OcrResult recognize(const QImage &image, const QString &languageTag = QStringLiteral("en-US"));
OcrResult recognizeChat(const QImage &image, int bodyStart, const QString &languageTag = QStringLiteral("auto"));
QStringList availableLanguages();

} // namespace capture
