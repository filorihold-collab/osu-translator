#include "translator.h"

#include <QJsonArray>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QProcess>
#include <QTcpServer>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QStringList>
#include <QTextDocumentFragment>
#include <QTimer>
#include <QUrl>

#include <windows.h>
#include <elscore.h>
#include <elssrvc.h>

#include <algorithm>
#include <utility>

namespace
{
constexpr int maxPartBytes = 500; // MyMemory's UTF-8 limit for one query.
constexpr int googleTimeoutMs = 5000;
constexpr int extendedTimeoutMs = 6000;

QString languageTag(QString language)
{
    language = language.trimmed().toLower();
    if (language == QStringLiteral("zh-hans"))
        return QStringLiteral("zh-cn");
    if (language == QStringLiteral("zh-hant"))
        return QStringLiteral("zh-tw");
    return language;
}

bool sameLanguage(const QString &first, const QString &second)
{
    const QString firstBase = first.section(u'-', 0, 0);
    const QString secondBase = second.section(u'-', 0, 0);
    if (firstBase == QStringLiteral("zh") && first.contains(u'-') && second.contains(u'-'))
        return first == second;
    return firstBase == secondBase;
}

bool usesOnlyRussianLetters(const QList<uint> &characters)
{
    return std::all_of(characters.begin(), characters.end(), [](auto character) {
        return !QChar::isLetter(character) || (character >= 0x410 && character <= 0x44f)
            || character == 0x401 || character == 0x451;
    });
}

QStringList splitQuery(const QString &text)
{
    QStringList parts;
    qsizetype start = 0;
    while (start < text.size()) {
        int bytes = 0;
        qsizetype end = start;
        qsizetype lastSpace = start;
        while (end < text.size()) {
            const QChar character = text.at(end);
            const bool surrogatePair = character.isHighSurrogate() && end + 1 < text.size()
                && text.at(end + 1).isLowSurrogate();
            int width = 1;
            if (surrogatePair)
                width = 4;
            else if (character.unicode() >= 0x800)
                width = 3;
            else if (character.unicode() >= 0x80)
                width = 2;
            if (bytes + width > maxPartBytes)
                break;

            bytes += width;
            if (character.isSpace())
                lastSpace = end;
            end += surrogatePair ? 2 : 1;
        }

        if (end < text.size() && lastSpace > start)
            end = lastSpace;
        const QString part = text.mid(start, end - start).trimmed();
        if (!part.isEmpty())
            parts.append(part);
        start = end;
        while (start < text.size() && text.at(start).isSpace())
            ++start;
    }
    return parts;
}

QString decodeTranslation(QString text)
{
    if (!text.contains(u'&'))
        return text.trimmed();

    // The API can return HTML entities in an otherwise plain-text response.
    text.replace(u'<', QStringLiteral("&lt;"));
    text.replace(u'>', QStringLiteral("&gt;"));
    return QTextDocumentFragment::fromHtml(QStringLiteral("<pre>") + text
                                           + QStringLiteral("</pre>")).toPlainText().trimmed();
}
}

class Translator::LanguageDetector
{
public:
    LanguageDetector()
    {
        // MinGW distributions can omit the import library for this system DLL.
        module_ = LoadLibraryExW(L"elscore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module_)
            return;

        const auto getServices = reinterpret_cast<decltype(&MappingGetServices)>(
            GetProcAddress(module_, "MappingGetServices"));
        freeServices_ = reinterpret_cast<decltype(&MappingFreeServices)>(
            GetProcAddress(module_, "MappingFreeServices"));
        recognize_ = reinterpret_cast<decltype(&MappingRecognizeText)>(
            GetProcAddress(module_, "MappingRecognizeText"));
        freePropertyBag_ = reinterpret_cast<decltype(&MappingFreePropertyBag)>(
            GetProcAddress(module_, "MappingFreePropertyBag"));
        if (!getServices || !freeServices_ || !recognize_ || !freePropertyBag_)
            return;

        GUID guid = ELS_GUID_LANGUAGE_DETECTION;
        MAPPING_ENUM_OPTIONS options{};
        options.Size = sizeof(options);
        options.pGuid = &guid;
        DWORD count = 0;
        if (FAILED(getServices(&options, &services_, &count)) || count == 0) {
            if (services_)
                freeServices_(services_);
            services_ = nullptr;
        }
    }

    ~LanguageDetector()
    {
        if (services_)
            freeServices_(services_);
        if (module_)
            FreeLibrary(module_);
    }

    QString detect(const QString &text) const
    {
        if (!services_)
            return {};

        const QString normalized = text.normalized(QString::NormalizationForm_C);
        MAPPING_PROPERTY_BAG bag{};
        bag.Size = sizeof(bag);
        const auto *utf16 = reinterpret_cast<const wchar_t *>(normalized.utf16());
        if (recognize_(services_, utf16, static_cast<DWORD>(normalized.size()),
                       0, nullptr, &bag) != S_OK)
            return {};

        QString language;
        if (bag.dwRangesCount > 0 && bag.prgResultRanges) {
            const auto &range = bag.prgResultRanges[0];
            if (range.pData && range.dwDataSize >= sizeof(wchar_t)) {
                const auto *start = static_cast<const wchar_t *>(range.pData);
                const auto *end = start + range.dwDataSize / sizeof(wchar_t);
                language = QString::fromWCharArray(start, std::find(start, end, L'\0') - start);
            }
        }
        freePropertyBag_(&bag);
        return languageTag(language);
    }

private:
    HMODULE module_ = nullptr;
    decltype(&MappingFreeServices) freeServices_ = nullptr;
    decltype(&MappingRecognizeText) recognize_ = nullptr;
    decltype(&MappingFreePropertyBag) freePropertyBag_ = nullptr;
    PMAPPING_SERVICE_INFO services_ = nullptr;
};

struct Translator::Request
{
    quint64 id;
    QString text;
    QString source;
    QString target;
    QString detectedSource;
    QStringList parts;
    QStringList translations;
};

Translator::Translator(QObject *parent)
    : QObject(parent)
    , detector_(std::make_unique<LanguageDetector>())
{
}

Translator::~Translator()
{
    cancelAll();
    server_.kill();
    server_.waitForFinished(2000);
}

void Translator::translate(quint64 requestId, const QString &text, const QString &targetLanguage)
{
    const QString cleaned = text.trimmed();
    const auto characters = cleaned.toUcs4();
    const bool hasLetters = std::any_of(characters.begin(), characters.end(),
                                       [](auto character) { return QChar::isLetter(character); });
    if (!hasLetters) {
        completeLater(requestId, {}, {});
        return;
    }

    const QString target = languageTag(targetLanguage);
    const bool russian = usesOnlyRussianLetters(characters) || [&] {
        int ru=0, other=0;
        for (auto c : characters) {
            if ((c >= 0x410 && c <= 0x44f) || c == 0x401 || c == 0x451) ++ru;
            else if (QChar::isLetter(c)) ++other;
        }
        return ru >= 3 && ru >= 3*other;
    }();
    const QString source = russian ? QStringLiteral("ru") : (QRegularExpression(QStringLiteral("^[\\x00-\\x7F]+$")).match(cleaned).hasMatch() ? QStringLiteral("en") : QStringLiteral("auto"));
    if (russian && target == QStringLiteral("ru")) {
        completeLater(requestId, source, {});
        return;
    }

    auto request = std::make_shared<Request>();
    request->id = requestId;
    request->text = cleaned;
    request->source = source;
    request->target = target;
    translateNextPart(request);
}

void Translator::cancelAll()
{
    ++generation_;
    const auto replies = std::exchange(replies_, {});
    for (QNetworkReply *reply : replies) {
        disconnect(reply, nullptr, this, nullptr);
        reply->abort();
        reply->deleteLater();
    }
}

void Translator::completeLater(quint64 requestId, const QString &sourceLanguage, const QString &error)
{
    QTimer::singleShot(0, this, [this, requestId, sourceLanguage, error, generation = generation_] {
        if (generation == generation_)
            emit finished(requestId, {}, sourceLanguage, error);
    });
}

void Translator::translateNextPart(const std::shared_ptr<Request> &request, bool)
{
    const QDir dir(QCoreApplication::applicationDirPath() + QStringLiteral("/ai"));
    const auto exe = dir.filePath(QStringLiteral("llama-server.exe"));
    const auto model = dir.filePath(QStringLiteral("model.gguf"));
    if (!QFileInfo::exists(exe) || !QFileInfo::exists(model)) {
        completeLater(request->id, request->source, tr("AI files missing: run setup-ai.ps1."));
        return;
    }
    if (server_.state() == QProcess::NotRunning) {
        QTcpServer port;
        if (!port.listen(QHostAddress::LocalHost, 0)) {
            completeLater(request->id, request->source, tr("Cannot allocate local AI port."));
            return;
        }
        port_ = port.serverPort();
        port.close();
        server_.setWorkingDirectory(dir.absolutePath());
        server_.setStandardOutputFile(QProcess::nullDevice());
        server_.setStandardErrorFile(QProcess::nullDevice());
        QString gpuLayers = QStringLiteral("99");

        QFile backendFile(dir.filePath(QStringLiteral("backend.txt")));

        if (backendFile.open(QIODevice::ReadOnly)) {
            const QString backend =
                QString::fromUtf8(backendFile.readAll()).trimmed();

            if (backend.compare(QStringLiteral("CPU"),
                                Qt::CaseInsensitive) == 0) {
                gpuLayers = QStringLiteral("0");
                                }
        }

        server_.start(exe, {
            QStringLiteral("-m"), model,
            QStringLiteral("--host"), QStringLiteral("127.0.0.1"),
            QStringLiteral("--port"), QString::number(port_),
            QStringLiteral("-ngl"), gpuLayers,
            QStringLiteral("-c"), QStringLiteral("2048"),
            QStringLiteral("-np"), QStringLiteral("1"),
            QStringLiteral("--jinja")
        });
    }
    QNetworkRequest query(QUrl(QStringLiteral("http://127.0.0.1:%1/v1/chat/completions").arg(port_)));
    query.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    query.setTransferTimeout(90000);
    const QString prompt = QStringLiteral(
        "Translate the complete osu! multiplayer chat message into %1. "
        "Return only the translation. Preserve every sentence, question, negation and name. "
        "Use natural casual gaming language. In osu!, streams are rapid sequences of notes, not broadcasts. "
        "For Russian: bro = бро, map = карта, hit streams = жать стримы, aim = аим, "
        "jumps = джампы, FC = фулл-комбо, acc = точность. /no_think").arg(request->target);
    QJsonArray messages{QJsonObject{{"role", "system"}, {"content", prompt}}, QJsonObject{{"role", "user"}, {"content", request->text}}};
    QJsonObject payload{{"messages", messages}, {"temperature", 0.1}, {"max_tokens", 384}, {"stream", false}, {"chat_template_kwargs", QJsonObject{{"enable_thinking", false}}}};
    auto *reply = network_.post(query, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    replies_.insert(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, request] {
        replies_.remove(reply);
        const auto doc = QJsonDocument::fromJson(reply->readAll()).object();
        const auto error = reply->error();
        reply->deleteLater();
        const auto choices = doc.value("choices").toArray();
        QString result = (choices.isEmpty() ? QJsonValue{} : choices.at(0)).toObject().value("message").toObject().value("content").toString().trimmed();
        {
            QFile log(QDir::temp().filePath(QStringLiteral("osu-translator-debug.log")));
            if (log.open(QIODevice::WriteOnly | QIODevice::Append))
                log.write((QStringLiteral("AI raw %1: ").arg(request->id) + request->text + QStringLiteral(" => ") + result + u'\n').toUtf8());
        }
        result.remove(QRegularExpression(QStringLiteral("<think>[\\s\\S]*?</think>")));
        result = result.trimmed();
        if (error != QNetworkReply::NoError || result.isEmpty()) {
            emit finished(request->id, {}, request->source, tr("Local AI loading or unavailable; retrying in 15 seconds."));
            return;
        }
        if (request->target == QStringLiteral("ru") && !result.contains(QRegularExpression(QStringLiteral("[А-Яа-яЁё]")))) {
            emit finished(request->id, {}, request->source, tr("AI returned no Russian text."));
            return;
        }
        emit finished(request->id, result == request->text && request->target == QStringLiteral("ru") ? QString{} : result, request->source, {});
    });
}
