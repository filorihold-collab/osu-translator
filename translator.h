#pragma once

#include <QNetworkAccessManager>
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QString>

#include <memory>

class QNetworkReply;

class Translator final : public QObject
{
    Q_OBJECT

public:
    explicit Translator(QObject *parent = nullptr);
    ~Translator() override;

    void translate(quint64 requestId, const QString &text, const QString &targetLanguage);
    void cancelAll();

signals:
    // An empty translation with no error means the text was intentionally skipped.
    void finished(quint64 requestId, const QString &translated,
                  const QString &sourceLanguage, const QString &error);

private:
    class LanguageDetector;
    struct Request;

    void translateNextPart(const std::shared_ptr<Request> &request, bool useFallback = false);
    void completeLater(quint64 requestId, const QString &sourceLanguage, const QString &error);

    std::unique_ptr<LanguageDetector> detector_;
    QNetworkAccessManager network_;
    QSet<QNetworkReply *> replies_;
    QProcess server_;
    quint16 port_ = 0;
    quint64 generation_ = 0;
};
