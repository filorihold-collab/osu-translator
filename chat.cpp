#include "chat.h"

#include <QRegularExpression>
#include <algorithm>

QList<ChatMessage> parseChat(const QList<capture::OcrLine> &lines, int bodyStart)
{
    QList<capture::OcrWord> words;
    for (const auto &line : lines)
        words.append(line.words);
    std::sort(words.begin(), words.end(), [](const auto &a, const auto &b) {
        return a.bounds.center().y() < b.bounds.center().y();
    });

    static const QRegularExpression timestamp(
        QStringLiteral(R"(^\[?\d{1,2}:\d{2}(?::\d{2})?(?:\s+[AP]M\b)?\]?\s*)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression validAuthor(QStringLiteral(R"(^[\p{L}\p{N}_\[\] -]{2,25}$)"));
    static const QRegularExpression letter(QStringLiteral(R"([\p{L}])"));
    static const QRegularExpression dateHeader(QStringLiteral(R"(\b\d{1,2}\s+(?:January|February|March|April|May|June|July|August|September|October|November|December|января|февраля|марта|апреля|мая|июня|июля|августа|сентября|октября|ноября|декабря)\s+\d{4}\b)"), QRegularExpression::CaseInsensitiveOption);
    QList<ChatMessage> messages;
    int previousY = -1;
    for (qsizetype first = 0; first < words.size();) {
        const auto initial = words.at(first).bounds;
        const int y = initial.center().y();
        qsizetype last = first + 1;
        while (last < words.size()
               && words.at(last).bounds.center().y() - y <= qMax(3, initial.height() * 2 / 5))
            ++last;
        std::sort(words.begin() + first, words.begin() + last, [](const auto &a, const auto &b) {
            return a.bounds.left() < b.bounds.left();
        });
        QStringList authorWords;
        QStringList bodyWords;
        QRect bodyBounds;
        for (qsizetype i = first; i < last; ++i) {
            const auto &word = words.at(i);
            if (word.bounds.left() >= bodyStart) {
                bodyWords.append(word.text);
                bodyBounds = bodyBounds.united(word.bounds);
            }
            else
                authorWords.append(word.text);
        }
        first = last;
        if (dateHeader.match(authorWords.join(u' ') + u' ' + bodyWords.join(u' ')).hasMatch()) {
            previousY = -1;
            continue;
        }
        QString author = authorWords.join(u' ').trimmed();
        author.remove(timestamp);
        if (author.endsWith(u':'))
            author.chop(1);
        const QString body = bodyWords.join(u' ').trimmed();
        if (body.isEmpty())
            continue;
        if (validAuthor.match(author).hasMatch()) {
            messages.append({author, body, bodyBounds});
            previousY = y;
        } else if (author.isEmpty() && previousY >= 0 && y - previousY <= initial.height() * 2 + 3) {
            messages.last().body += u' ' + body;
            messages.last().bounds = messages.last().bounds.united(bodyBounds);
            previousY = y;
        }
    }
    messages.removeIf([](const auto &message) { return !message.body.contains(letter); });
    return messages;
}

QString messageKey(const ChatMessage &message)
{
    return message.author.toCaseFolded() + u'\n' + message.body.simplified().toCaseFolded()
        .normalized(QString::NormalizationForm_C);
}
