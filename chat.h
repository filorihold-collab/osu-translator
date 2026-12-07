#pragma once

#include "capture.h"

#include <QList>
#include <QString>

struct ChatMessage
{
    QString author;
    QString body;
    QRect bounds;
};

QList<ChatMessage> parseChat(const QList<capture::OcrLine> &lines, int bodyStart);
QString messageKey(const ChatMessage &message);
