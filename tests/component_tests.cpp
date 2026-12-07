#include "capture.h"
#include "chat.h"
#include "overlay.h"
#include "translator.h"

#include <QApplication>
#include <QDebug>
#include <QEventLoop>
#include <QPainter>
#include <QTimer>
#include <algorithm>
#include <windows.h>

namespace {

bool check(bool condition, const char *description)
{
    if (!condition)
        qCritical() << description;
    return condition;
}

bool testOcr()
{
    QImage image(640, 105, QImage::Format_RGB32);
    image.fill(QColor(31, 25, 34));
    QPainter painter(&image);
    painter.setPen(Qt::white);
    painter.setFont(QFont(QStringLiteral("Segoe UI"), 18));
    painter.drawText(8, 36, QStringLiteral("21:42"));
    painter.drawText(101, 36, QStringLiteral("PlayerOne"));
    painter.drawText(245, 36, QStringLiteral("Ready for the next map?"));
    painter.drawText(245, 67, QStringLiteral("I can pick a song."));
    painter.end();

    const auto languages = capture::availableLanguages();
    qInfo() << "Installed OCR languages:" << languages;
    if (!check(languages.contains(QStringLiteral("en-US"), Qt::CaseInsensitive), "English OCR pack missing"))
        return false;
    const auto recognized = capture::recognize(image);
    if (!check(recognized.error.isEmpty(), qPrintable(recognized.error)))
        return false;
    const auto messages = parseChat(recognized.lines, 235);
    if (!check(messages.size() == 1, "OCR word positions should yield one wrapped message"))
        return false;
    return check(messages.first().author == QStringLiteral("PlayerOne"), "OCR should preserve the player name")
        & check(messages.first().body.contains(QStringLiteral("next map"), Qt::CaseInsensitive)
                && messages.first().body.contains(QStringLiteral("pick a song"), Qt::CaseInsensitive),
                "OCR should recognize both lines of the message");
}

bool testOverlay()
{
    QWidget game;
    game.resize(450, 220);
    game.show();
    QApplication::processEvents();
    const auto gameHandle = reinterpret_cast<HWND>(game.winId());
    SetForegroundWindow(gameHandle);
    const auto originalForeground = GetForegroundWindow();

    Overlay overlay;
    const auto handle = reinterpret_cast<HWND>(overlay.winId());
    const auto style = GetWindowLongPtrW(handle, GWL_EXSTYLE);
    bool ok = check((style & WS_EX_TRANSPARENT) && (style & WS_EX_NOACTIVATE), "Overlay input transparency styles")
        & check(overlay.display(QRect(100, 100, 390, 125), {QStringLiteral("PlayerOne: Тест")}, true),
                "Windows should exclude an overlapping overlay from capture");
    QApplication::processEvents();
    DWORD affinity = 0;
    ok &= check(GetWindowDisplayAffinity(handle, &affinity) && affinity == WDA_EXCLUDEFROMCAPTURE,
                "GetWindowDisplayAffinity should report capture exclusion");
    ok &= check(IsWindowVisible(handle), "Overlay window visibility");
    ok &= check(GetForegroundWindow() == originalForeground, "Displaying the overlay should preserve foreground");
    return ok;
}

bool testTranslation(bool live)
{
    Translator translator;
    QEventLoop loop;
    bool finished = false;
    bool ok = false;
    QObject::connect(&translator, &Translator::finished, &loop,
                     [&](quint64 id, const QString &value, const QString &source, const QString &error) {
        qInfo() << "Translation result:" << id << source << value << error;
        ok = check(id == 1 && error.isEmpty(), "Translation request should complete without error")
            & check(live ? source == QStringLiteral("en") && !value.isEmpty()
                         : source == QStringLiteral("ru") && value.isEmpty(),
                    live ? "Expected real English to Russian translation" : "Russian message should be skipped");
        finished = true;
        loop.quit();
    });
    translator.translate(1, live ? QStringLiteral("Are you ready for the next song?")
                                 : QStringLiteral("Привет всем, как у вас дела?"), QStringLiteral("ru"));
    QTimer::singleShot(30000, &loop, &QEventLoop::quit);
    loop.exec();
    return check(finished, "Translation timed out") & ok;
}

bool testFixture()
{
    const auto game = capture::findGameWindow();
    if (!check(game.handle && game.foreground && !game.playing, "The lobby fixture must be in foreground"))
        return false;
    const auto client = game.nativeClient;
    const auto area = QRect(client.x() + client.width() / 5, client.y() + client.height() / 2,
                            client.width() * 4 / 5 - 30, client.height() / 2 - 65);
    const auto snapshot = capture::grabGameChat(game, area);
    if (!check(!snapshot.isNull(), "Expected a real desktop screenshot of the fixture chat"))
        return false;
    const auto recognized = capture::recognizeChat(snapshot, 145, QStringLiteral("auto"));
    if (!check(recognized.error.isEmpty(), qPrintable(recognized.error)))
        return false;
    const auto messages = parseChat(recognized.lines, 145);
    for (const auto &message : messages)
        qInfo() << message.author << message.body;
    return check(std::any_of(messages.begin(), messages.end(), [](const auto &message) {
        return message.author == QStringLiteral("Map Host")
            && message.body.contains(QStringLiteral("Welcome to the room"), Qt::CaseInsensitive);
    }), "Fixture's visible player and message should be recognized");
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    if (app.arguments().contains(QStringLiteral("--live-translation")))
        return testTranslation(true) ? 0 : 1;
    if (app.arguments().contains(QStringLiteral("--fixture")))
        return testFixture() ? 0 : 1;
    bool ok = check(capture::mapRegion(QRect(-500, 60, 400, 300), QRectF(0.25, 0.5, 0.5, 0.25))
                        == QRect(-400, 210, 200, 75),
                    "Relative capture bounds must map to native desktop coordinates");
    ok &= check(messageKey({QStringLiteral("PLAYER"), QStringLiteral("Hi   there")})
                    == messageKey({QStringLiteral("Player"), QStringLiteral("Hi there")}),
                "Duplicate keys should normalize case and whitespace");
    ok &= testOcr();
    ok &= testOverlay();
    ok &= testTranslation(false);
    return ok ? 0 : 1;
}
