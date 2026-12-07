#include "capture.h"

#include <QDeadlineTimer>
#include <QScopeGuard>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <asyncinfo.h>
#include <roapi.h>
#include <robuffer.h>
#include <winstring.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <string_view>

namespace capture {
namespace winrt_abi {

// These interfaces follow the Windows Runtime metadata. MinGW provides the
// base interfaces, but does not include the OCR and imaging projections.
// https://github.com/microsoft/windows-rs/tree/master/crates/libs/windows/src/Windows
// Give the types external linkage so the compiler knows implementations can
// exist outside this translation unit.
template <typename Item>
struct VectorView : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE GetAt(UINT32 index, Item **item) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Size(UINT32 *count) = 0;
};

struct Language : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_LanguageTag(HSTRING *tag) = 0;
};

struct LanguageFactory : IInspectable {
    static constexpr GUID id{0x9b0252ac, 0x0c27, 0x44f8, {0xb7, 0x92, 0x97, 0x93, 0xfb, 0x66, 0xc6, 0x3e}};
    virtual HRESULT STDMETHODCALLTYPE CreateLanguage(HSTRING tag, Language **language) = 0;
};

struct RuntimeBuffer : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Capacity(UINT32 *capacity) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Length(UINT32 *length) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_Length(UINT32 length) = 0;
};

struct BufferFactory : IInspectable {
    static constexpr GUID id{0x71af914d, 0xc10f, 0x484b, {0xbc, 0x50, 0x14, 0xbc, 0x62, 0x3b, 0x3a, 0x27}};
    virtual HRESULT STDMETHODCALLTYPE Create(UINT32 capacity, RuntimeBuffer **buffer) = 0;
};

struct SoftwareBitmapStatics : IInspectable {
    static constexpr GUID id{0xdf0385db, 0x672f, 0x4a9d, {0x80, 0x6e, 0xc2, 0x44, 0x2f, 0x34, 0x3e, 0x86}};
    virtual HRESULT STDMETHODCALLTYPE Copy(IInspectable *source, IInspectable **bitmap) = 0;
    virtual HRESULT STDMETHODCALLTYPE Convert(IInspectable *source, int format, IInspectable **bitmap) = 0;
    virtual HRESULT STDMETHODCALLTYPE ConvertWithAlpha(IInspectable *source, int format, int alphaMode, IInspectable **bitmap) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateCopyFromBuffer(RuntimeBuffer *source, int format, int width, int height, IInspectable **bitmap) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateCopyWithAlphaFromBuffer(RuntimeBuffer *source, int format, int width, int height,
                                                                   int alphaMode, IInspectable **bitmap) = 0;
};

struct WordRect {
    float x, y, width, height;
};

struct RuntimeOcrWord : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_BoundingRect(WordRect *bounds) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Text(HSTRING *text) = 0;
};

struct RuntimeOcrLine : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Words(VectorView<RuntimeOcrWord> **words) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Text(HSTRING *text) = 0;
};

struct RuntimeOcrResult : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Lines(VectorView<RuntimeOcrLine> **lines) = 0;
};

struct AsyncOcr : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE put_Completed(IUnknown *handler) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Completed(IUnknown **handler) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetResults(RuntimeOcrResult **result) = 0;
};

struct OcrEngine : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE RecognizeAsync(IInspectable *bitmap, AsyncOcr **operation) = 0;
};

struct OcrEngineStatics : IInspectable {
    static constexpr GUID id{0x5bffa85a, 0x3384, 0x3540, {0x99, 0x40, 0x69, 0x91, 0x20, 0xd4, 0x28, 0xa8}};
    virtual HRESULT STDMETHODCALLTYPE get_MaxImageDimension(UINT32 *pixels) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_AvailableRecognizerLanguages(VectorView<Language> **languages) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsLanguageSupported(Language *language, boolean *supported) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryCreateFromLanguage(Language *language, OcrEngine **engine) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryCreateFromUserProfileLanguages(OcrEngine **engine) = 0;
};

} // namespace winrt_abi

namespace {

using namespace winrt_abi;
using Microsoft::WRL::ComPtr;
using Windows::Storage::Streams::IBufferByteAccess;

class RuntimeString {
public:
    RuntimeString() = default;
    explicit RuntimeString(std::wstring_view value)
    {
        WindowsCreateString(value.data(), static_cast<UINT32>(value.size()), &handle);
    }
    ~RuntimeString() { WindowsDeleteString(handle); }

    RuntimeString(const RuntimeString &) = delete;
    RuntimeString &operator=(const RuntimeString &) = delete;

    HSTRING get() const { return handle; }
    HSTRING *put() { return &handle; }
    QString toString() const
    {
        UINT32 length = 0;
        const auto *characters = WindowsGetStringRawBuffer(handle, &length);
        return QString::fromWCharArray(characters, length);
    }

private:
    HSTRING handle = nullptr;
};

template <typename T>
HRESULT activationFactory(std::wstring_view name, const GUID &id, ComPtr<T> &factory)
{
    RuntimeString runtimeName(name);
    return RoGetActivationFactory(runtimeName.get(), id, reinterpret_cast<void **>(factory.GetAddressOf()));
}

OcrResult ocrError(const char *step, HRESULT status)
{
    return {{}, QStringLiteral("Windows OCR: %1 (0x%2)")
                    .arg(QString::fromUtf8(step), QString::number(static_cast<quint32>(status), 16))};
}

template <typename T>
UINT32 vectorSize(const ComPtr<VectorView<T>> &vector)
{
    UINT32 count = 0;
    if (vector)
        vector->get_Size(&count);
    return count;
}

GameWindow readGameWindow(HWND window, HWND foreground, bool checkIdentity)
{
    if (!window || !IsWindowVisible(window))
        return {};

    wchar_t title[512]{};
    const int length = GetWindowTextW(window, title, static_cast<int>(std::size(title)));
    const std::wstring_view name(title, length);
    constexpr std::wstring_view titlePrefix = L"osu! - ";
    constexpr std::wstring_view developmentPrefix = L"osu! (development) - ";
    const bool playing = name.starts_with(titlePrefix) || name.starts_with(developmentPrefix);
    if (!playing && name != L"osu!" && name != L"osu! (development)")
        return {};

    if (checkIdentity) {
        wchar_t windowClass[256]{};
        GetClassNameW(window, windowClass, static_cast<int>(std::size(windowClass)));
        if (!std::wstring_view(windowClass).starts_with(L"SDL"))
            return {};

        DWORD processId = 0;
        GetWindowThreadProcessId(window, &processId);
        const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
        if (!process)
            return {};
        const auto closeProcess = qScopeGuard([process] { CloseHandle(process); });
        wchar_t path[32768];
        DWORD pathLength = static_cast<DWORD>(std::size(path));
        if (!QueryFullProcessImageNameW(process, 0, path, &pathLength))
            return {};
        const std::wstring_view fullPath(path, pathLength);
        const auto filename = fullPath.substr(fullPath.find_last_of(L"\\/") + 1);
        if (_wcsicmp(filename.data(), L"osu!.exe") != 0
            && _wcsicmp(filename.data(), L"osu.exe") != 0
            && _wcsicmp(filename.data(), L"osu.Desktop.exe") != 0)
            return {};
    }

    QRect nativeClient;
    const bool minimized = IsIconic(window);
    RECT client{};
    POINT topLeft{};
    if (!minimized && GetClientRect(window, &client) && ClientToScreen(window, &topLeft))
        nativeClient = QRect(topLeft.x, topLeft.y, client.right, client.bottom);

    return {reinterpret_cast<quintptr>(window), nativeClient, !minimized && window == foreground, playing};
}

QList<OcrLine> readOcrLines(const ComPtr<RuntimeOcrResult> &result, double scaleX, double scaleY)
{
    ComPtr<VectorView<RuntimeOcrLine>> lines;
    result->get_Lines(lines.GetAddressOf());
    QList<OcrLine> output;

    for (UINT32 i = 0, count = vectorSize(lines); i < count; ++i) {
        ComPtr<RuntimeOcrLine> line;
        RuntimeString lineText;
        if (FAILED(lines->GetAt(i, line.GetAddressOf()))
            || FAILED(line->get_Text(lineText.put())))
            continue;

        OcrLine item{lineText.toString().trimmed(), {}, {}};
        ComPtr<VectorView<RuntimeOcrWord>> words;
        line->get_Words(words.GetAddressOf());
        for (UINT32 j = 0, wordCount = vectorSize(words); j < wordCount; ++j) {
            ComPtr<RuntimeOcrWord> word;
            WordRect wordRect{};
            RuntimeString wordText;
            if (FAILED(words->GetAt(j, word.GetAddressOf()))
                || FAILED(word->get_BoundingRect(&wordRect))
                || FAILED(word->get_Text(wordText.put())))
                continue;
            const QRect bounds = QRectF(wordRect.x / scaleX, wordRect.y / scaleY,
                                       wordRect.width / scaleX, wordRect.height / scaleY).toAlignedRect();
            item.bounds = item.bounds.united(bounds);
            item.words.append({wordText.toString(), bounds});
        }
        if (!item.text.isEmpty() && !item.bounds.isEmpty())
            output.append(std::move(item));
    }
    return output;
}

OcrLine makeOcrLine(QList<OcrWord> words)
{
    OcrLine line;
    QStringList text;
    for (const auto &word : words) {
        line.bounds = line.bounds.united(word.bounds);
        text.append(word.text);
    }
    line.text = text.join(u' ');
    line.words = std::move(words);
    return line;
}

bool readsAsCyrillic(const QString &text)
{
    // Some English letters look identical in Cyrillic. Require positive
    // evidence from distinct letters before replacing the English OCR row.
    constexpr QStringView distinguishing = u"бгдёжзийлпфцчшщъыьэюя";
    QString distinct;
    int cyrillic = 0;
    int otherLetters = 0;
    for (QChar character : text) {
        if (character.script() == QChar::Script_Cyrillic) {
            ++cyrillic;
            const QChar lower = character.toLower();
            if (distinguishing.contains(lower) && !distinct.contains(lower))
                distinct += lower;
        } else if (character.isLetter()) {
            ++otherLetters;
        }
    }
    if (cyrillic <= otherLetters)
        return false;
    if (distinct.size() >= 2)
        return true;
    if (otherLetters <= 1 && cyrillic >= 3 && distinct.size() >= 1)
        return true;
    const QString shortMessage = text.toLower().trimmed();
    return shortMessage == QStringLiteral("да") || shortMessage == QStringLiteral("нет")
        || shortMessage == QStringLiteral("ок") || shortMessage == QStringLiteral("гг");
}

} // namespace

using namespace winrt_abi;

GameWindow findGameWindow(quintptr previous)
{
    const HWND foreground = GetForegroundWindow();
    if (const auto game = readGameWindow(reinterpret_cast<HWND>(previous), foreground, false); game.handle)
        return game;
    if (const auto game = readGameWindow(foreground, foreground, true); game.handle)
        return game;

    struct Search {
        HWND foreground;
        GameWindow game;
    } search{foreground, {}};
    EnumWindows([](HWND window, LPARAM parameter) -> BOOL {
        auto &search = *reinterpret_cast<Search *>(parameter);
        search.game = readGameWindow(window, search.foreground, true);
        return search.game.handle == 0;
    }, reinterpret_cast<LPARAM>(&search));
    return search.game;
}

QRectF defaultChatRegion()
{
    return QRectF(0.02, 0.58, 0.56, 0.31);
}

QRect mapRegion(const QRect &nativeClient, const QRectF &normalizedRegion)
{
    const QRectF region = normalizedRegion.intersected(QRectF(0, 0, 1, 1));
    if (nativeClient.isEmpty() || region.isEmpty())
        return {};
    return QRectF(nativeClient.x() + region.x() * nativeClient.width(),
                  nativeClient.y() + region.y() * nativeClient.height(),
                  region.width() * nativeClient.width(),
                  region.height() * nativeClient.height()).toAlignedRect().intersected(nativeClient);
}

QImage grab(const QRect &nativeScreenRect)
{
    if (nativeScreenRect.isEmpty()
        || qint64(nativeScreenRect.width()) * nativeScreenRect.height() > 32'000'000)
        return {};

    const QRect virtualScreen(GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
                              GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN));
    const QRect visibleArea = nativeScreenRect.intersected(virtualScreen);
    if (visibleArea.isEmpty())
        return {};

    const HDC screen = GetDC(nullptr);
    if (!screen)
        return {};
    const auto releaseScreen = qScopeGuard([screen] { ReleaseDC(nullptr, screen); });
    const HDC destination = CreateCompatibleDC(screen);
    if (!destination)
        return {};
    const auto deleteDestination = qScopeGuard([destination] { DeleteDC(destination); });

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = nativeScreenRect.width();
    info.bmiHeader.biHeight = -nativeScreenRect.height();
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    const HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap)
        return {};
    const auto deleteBitmap = qScopeGuard([bitmap] { DeleteObject(bitmap); });
    const HGDIOBJ original = SelectObject(destination, bitmap);
    if (!original || original == HGDI_ERROR)
        return {};
    const auto selectOriginal = qScopeGuard([destination, original] { SelectObject(destination, original); });

    if (visibleArea != nativeScreenRect)
        PatBlt(destination, 0, 0, nativeScreenRect.width(), nativeScreenRect.height(), BLACKNESS);
    const QPoint offset = visibleArea.topLeft() - nativeScreenRect.topLeft();
    // SRCCOPY omits layered windows such as our transparent overlay.
    if (!BitBlt(destination, offset.x(), offset.y(), visibleArea.width(), visibleArea.height(),
                screen, visibleArea.x(), visibleArea.y(), SRCCOPY))
        return {};
    GdiFlush();

    QImage image = QImage(static_cast<const uchar *>(bits), nativeScreenRect.width(), nativeScreenRect.height(),
                          QImage::Format_RGB32).copy();
    return image;
}

QImage grabGameChat(const GameWindow &game, const QRect &nativeScreenRect)
{
    const auto window = reinterpret_cast<HWND>(game.handle);
    if (!window || !game.foreground || GetForegroundWindow() != window || IsIconic(window)
        || !game.nativeClient.contains(nativeScreenRect))
        return {};
    auto image = grab(nativeScreenRect);
    if (GetForegroundWindow() != window)
        return {};
    return image;
}

OcrResult recognize(const QImage &image, const QString &languageTag)
{
    if (image.isNull())
        return {};

    const HRESULT initialized = RoInitialize(RO_INIT_MULTITHREADED);
    if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE)
        return ocrError("initialization", initialized);
    const auto uninitialize = qScopeGuard([initialized] {
        if (SUCCEEDED(initialized))
            RoUninitialize();
    });

    ComPtr<OcrEngineStatics> ocr;
    auto status = activationFactory(L"Windows.Media.Ocr.OcrEngine", OcrEngineStatics::id, ocr);
    if (FAILED(status))
        return ocrError("engine activation", status);

    ComPtr<OcrEngine> engine;
    if (languageTag.isEmpty()) {
        status = ocr->TryCreateFromUserProfileLanguages(engine.GetAddressOf());
    } else {
        ComPtr<LanguageFactory> languageFactory;
        status = activationFactory(L"Windows.Globalization.Language", LanguageFactory::id, languageFactory);
        if (FAILED(status))
            return ocrError("language factory", status);
        const RuntimeString tag(languageTag.toStdWString());
        ComPtr<Language> language;
        status = languageFactory->CreateLanguage(tag.get(), language.GetAddressOf());
        if (SUCCEEDED(status))
            status = ocr->TryCreateFromLanguage(language.Get(), engine.GetAddressOf());
    }
    if (FAILED(status))
        return ocrError("language selection", status);
    if (!engine) {
        return {{}, QStringLiteral("Установите компонент Windows «Оптическое распознавание текста» для языка %1.")
                        .arg(languageTag.isEmpty() ? QStringLiteral("из настроек профиля") : languageTag)};
    }

    UINT32 maxDimension = 0;
    status = ocr->get_MaxImageDimension(&maxDimension);
    if (FAILED(status))
        return ocrError("image size limit", status);
    constexpr double preferredScale = 2.5;
    const double scale = std::min(preferredScale, double(maxDimension) / std::max(image.width(), image.height()));
    const QSize resized(qMax(1, qRound(image.width() * scale)), qMax(1, qRound(image.height() * scale)));
    const QImage pixels = image.scaled(resized, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                              .convertToFormat(QImage::Format_RGB32);
    if (pixels.isNull())
        return ocrError("image allocation", E_OUTOFMEMORY);

    ComPtr<BufferFactory> bufferFactory;
    status = activationFactory(L"Windows.Storage.Streams.Buffer", BufferFactory::id, bufferFactory);
    if (FAILED(status))
        return ocrError("buffer factory", status);
    const auto size = static_cast<UINT32>(pixels.sizeInBytes());
    ComPtr<RuntimeBuffer> buffer;
    status = bufferFactory->Create(size, buffer.GetAddressOf());
    if (FAILED(status))
        return ocrError("buffer allocation", status);
    ComPtr<IBufferByteAccess> access;
    status = buffer.As(&access);
    if (FAILED(status))
        return ocrError("buffer access", status);
    BYTE *destination = nullptr;
    status = access->Buffer(&destination);
    if (FAILED(status))
        return ocrError("buffer write", status);
    std::memcpy(destination, pixels.constBits(), size);
    status = buffer->put_Length(size);
    if (FAILED(status))
        return ocrError("buffer length", status);

    ComPtr<SoftwareBitmapStatics> bitmapFactory;
    status = activationFactory(L"Windows.Graphics.Imaging.SoftwareBitmap", SoftwareBitmapStatics::id, bitmapFactory);
    if (FAILED(status))
        return ocrError("bitmap factory", status);
    constexpr int bgra8 = 87;
    constexpr int ignoreAlpha = 2;
    ComPtr<IInspectable> bitmap;
    status = bitmapFactory->CreateCopyWithAlphaFromBuffer(buffer.Get(), bgra8, pixels.width(), pixels.height(),
                                                         ignoreAlpha, bitmap.GetAddressOf());
    if (FAILED(status))
        return ocrError("bitmap creation", status);

    ComPtr<AsyncOcr> operation;
    status = engine->RecognizeAsync(bitmap.Get(), operation.GetAddressOf());
    if (FAILED(status))
        return ocrError("recognition start", status);
    ComPtr<IAsyncInfo> progress;
    status = operation.As(&progress);
    if (FAILED(status))
        return ocrError("recognition status", status);

    const QDeadlineTimer deadline(2500);
    AsyncStatus stage = Started;
    while (stage == Started) {
        status = progress->get_Status(&stage);
        if (FAILED(status))
            return ocrError("recognition status", status);
        if (stage != Started)
            break;
        if (deadline.hasExpired()) {
            progress->Cancel();
            return ocrError("recognition timeout", HRESULT_FROM_WIN32(ERROR_TIMEOUT));
        }
        Sleep(5);
    }

    ComPtr<RuntimeOcrResult> result;
    status = operation->GetResults(result.GetAddressOf());
    if (FAILED(status))
        return ocrError("recognition", status);
    return {readOcrLines(result, double(pixels.width()) / image.width(), double(pixels.height()) / image.height()), {}};
}

OcrResult recognizeChat(const QImage &image, int bodyStart, const QString &languageTag)
{
    if (languageTag != QStringLiteral("auto"))
        return recognize(image, languageTag);

    auto latin = recognize(image, QStringLiteral("en-US"));
    auto cyrillic = recognize(image, QStringLiteral("ru-RU"));
    if (!cyrillic.error.isEmpty()) cyrillic = recognize(image, QStringLiteral("ru"));
    if (!latin.error.isEmpty() && !cyrillic.error.isEmpty())
        return recognize(image, {});
    if (!latin.error.isEmpty())
        return cyrillic;
    if (!cyrillic.error.isEmpty())
        return latin;

    QList<OcrLine> cyrillicBodies;
    for (auto &line : cyrillic.lines) {
        line.words.removeIf([bodyStart](const OcrWord &word) {
            return word.bounds.left() < bodyStart;
        });
        auto body = makeOcrLine(std::move(line.words));
        if (readsAsCyrillic(body.text))
            cyrillicBodies.append(std::move(body));
    }
    if (cyrillicBodies.isEmpty())
        return latin;

    for (auto &line : latin.lines) {
        line.words.removeIf([&cyrillicBodies, bodyStart](const OcrWord &word) {
            if (word.bounds.left() < bodyStart)
                return false;
            return std::any_of(cyrillicBodies.cbegin(), cyrillicBodies.cend(), [&word](const OcrLine &body) {
                return word.bounds.center().y() >= body.bounds.top()
                    && word.bounds.center().y() <= body.bounds.bottom();
            });
        });
        line = makeOcrLine(std::move(line.words));
    }
    latin.lines.removeIf([](const OcrLine &line) { return line.words.isEmpty(); });
    latin.lines.append(cyrillicBodies);
    return latin;
}

QStringList availableLanguages()
{
    const HRESULT initialized = RoInitialize(RO_INIT_MULTITHREADED);
    if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE)
        return {};
    const auto uninitialize = qScopeGuard([initialized] {
        if (SUCCEEDED(initialized))
            RoUninitialize();
    });

    ComPtr<OcrEngineStatics> ocr;
    if (FAILED(activationFactory(L"Windows.Media.Ocr.OcrEngine", OcrEngineStatics::id, ocr)))
        return {};
    ComPtr<VectorView<Language>> languages;
    ocr->get_AvailableRecognizerLanguages(languages.GetAddressOf());
    QStringList result;
    for (UINT32 i = 0, count = vectorSize(languages); i < count; ++i) {
        ComPtr<Language> language;
        RuntimeString tag;
        if (SUCCEEDED(languages->GetAt(i, language.GetAddressOf()))
            && SUCCEEDED(language->get_LanguageTag(tag.put())))
            result.append(tag.toString());
    }
    return result;
}

} // namespace capture
