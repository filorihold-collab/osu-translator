#include <QIcon>
#include <QFontDatabase>
#include <QFont>
#include <QFontDatabase>
#include <QFont>
#include <QPainter>
#include <QEnterEvent>
#include <QEasingCurve>
#include <QPixmap>
#include <QPropertyAnimation>
#include <QVariantAnimation>
#include <QStyleOptionButton>
#include "capture.h"
#include "chat.h"
#include "overlay.h"
#include "regiondialog.h"
#include "translator.h"

#include <QApplication>
#include <QClipboard>
#include <QLineEdit>
#include <windows.h>
#include <QDebug>
#include <QRegularExpression>
#include <QFile>
#include <QDir>
#include <QDateTime>
#include <QStandardPaths>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QMap>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QQueue>
#include <QSettings>
#include <QSignalBlocker>
#include <QStyle>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QtConcurrentRun>
#include <algorithm>

namespace {

void diagnostic(const QString &kind, const QString &value)
{
    QFile file(QDir::temp().filePath(QStringLiteral("osu-translator-debug.log")));
    if (file.open(QIODevice::WriteOnly | QIODevice::Append))
        file.write((kind + QStringLiteral(": ") + value + u'\n').toUtf8());
    else qWarning() << file.fileName() << file.errorString();
}

    class Artwork final : public QWidget {
        QPixmap art_{QStringLiteral(":/icons/background.jpg")};

    protected:
        void paintEvent(QPaintEvent *) override {
            QPainter p(this);
            p.fillRect(rect(), Qt::black);
            p.setRenderHint(QPainter::SmoothPixmapTransform);

            if (art_.isNull()) return;

            const QSize size = art_.size().scaled(
                this->size(),
                Qt::KeepAspectRatioByExpanding
            );

            p.drawPixmap(
                QRect(
                    QPoint(
                        (width() - size.width()) / 2,
                        (height() - size.height()) / 2
                    ),
                    size
                ),
                art_
            );
        }

    public:
        using QWidget::QWidget;
    };

class HoverButton final : public QPushButton {
    QVariantAnimation animation_;
    qreal lift_ = 0;
public:
    HoverButton(const QString &text, QWidget *parent) : QPushButton(text, parent) {
        setCursor(Qt::PointingHandCursor);
        animation_.setDuration(140);
        animation_.setEasingCurve(QEasingCurve::OutCubic);
        connect(&animation_, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) { lift_ = v.toReal(); update(); });
    }
protected:
    void enterEvent(QEnterEvent *e) override { QPushButton::enterEvent(e); animate(3); }
    void leaveEvent(QEvent *e) override { QPushButton::leaveEvent(e); animate(0); }
    void paintEvent(QPaintEvent *) override {
        QStyleOptionButton opt; initStyleOption(&opt);
        QPainter p(this);
        style()->drawControl(QStyle::CE_PushButtonBevel, &opt, &p, this);
        p.translate(0, -lift_);
        style()->drawControl(QStyle::CE_PushButtonLabel, &opt, &p, this);
    }
private:
    void animate(qreal end) { animation_.stop(); animation_.setStartValue(lift_); animation_.setEndValue(end); animation_.start(); }
};

class Window final : public QWidget
{
public:
    Window()
    {
        setWindowTitle(QStringLiteral("osu! Translator"));
        setWindowIcon(QApplication::windowIcon());
        setMinimumSize(760, 440);
        resize(900, 550);
        setStyleSheet(QStringLiteral(R"(
    QWidget {
        background: transparent;
        color: white;
    }

    QLabel {
        background: transparent;
        border: none;
    }

    QPushButton {
        background: rgba(0, 0, 0, 150);
        border: 1px solid rgba(200, 30, 50, 140);
        border-radius: 6px;
        padding: 8px;
        color: white;
    }

    QPushButton:hover, QPushButton:focus {
        background: rgba(170, 0, 30, 160);
        border: 1px solid #ff304f;
    }

    QPushButton:pressed {
        background: #900020;
    }

    QPushButton:disabled {
        color: #777;
        background: rgba(0, 0, 0, 90);
        border-color: transparent;
    }

    QComboBox {
        background: rgba(0, 0, 0, 180);
        color: white;
        border: 1px solid #555;
        border-radius: 5px;
        padding: 5px;
    }

    QComboBox:hover, QComboBox:focus {
        border: 1px solid #ff304f;
    }

    QComboBox::drop-down {
        border: none;
    }

    QComboBox QAbstractItemView {
        background: #151515;
        color: white;
        selection-background-color: #a00025;
    }

    QMenu, QDialog, QMessageBox {
        background: #151515;
        color: white;
    }
)"));
        english_ = settings_.value(QStringLiteral("uiLanguage"), QStringLiteral("ru")).toString() == QStringLiteral("en");
        clock_.start();
        const QRectF defaultArea = capture::defaultChatRegion();
        regions_.chat = settings_.value(QStringLiteral("capture"), defaultArea).toRectF();
        regions_.overlay = settings_.value(QStringLiteral("overlay"), defaultArea).toRectF();
        regions_.bodyColumn = settings_.value(QStringLiteral("bodyColumn"), 0.22).toDouble();
        calibrated_ = settings_.value(QStringLiteral("calibrated"), false).toBool();

        auto *root = new QVBoxLayout(this);
        auto *header = new QHBoxLayout;
        auto *heading = new QLabel(QStringLiteral("osu! Translator"), this);
        QFont headingFont = heading->font(); headingFont.setPointSize(22); headingFont.setBold(true); heading->setFont(headingFont);
        auto *logo = new QLabel(this);

        logo->setPixmap(
            QPixmap(":/icons/moon.png").scaled(
                36, 36,
                Qt::KeepAspectRatio,
                Qt::SmoothTransformation
            )
        );

        logo->setFixedSize(36, 36);

        header->addWidget(logo);
        header->addWidget(heading);
        header->addStretch();
        auto *languageSwitch = new QComboBox(this);
        languageSwitch->addItems({QStringLiteral("RU"), QStringLiteral("EN")});
        languageSwitch->setCurrentIndex(english_ ? 1 : 0);
        header->addWidget(languageSwitch); root->addLayout(header);
        auto *body = new QHBoxLayout; root->addLayout(body, 1);
        auto *left = new QWidget(this);
        left->setMaximumWidth(490);
        left->setObjectName("controlPanel");
        left->setAttribute(Qt::WA_StyledBackground);

        left->setStyleSheet(
            "#controlPanel {"
            "background-color: rgba(0, 0, 0, 155);"
            "border-radius: 12px;"
            "}"
        );
        body->addWidget(left, 6, Qt::AlignTop);
        auto *background = new Artwork(this);
        background->setGeometry(rect());
        background->setAttribute(Qt::WA_TransparentForMouseEvents);
        background->lower();

        connect(&backgroundTimer_, &QTimer::timeout,
                this, [this, background] {
            if (background->geometry() != rect())
                background->setGeometry(rect());
        });

        backgroundTimer_.start(50);

        body->addStretch(4);
        auto *layout = new QVBoxLayout(left);
        status_ = new QLabel(this);
        status_->setWordWrap(true);
        layout->addWidget(status_);
        auto *form = new QFormLayout;
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        target_ = new QComboBox(this);
        target_->addItem(QStringLiteral("Русский"), QStringLiteral("ru"));
        target_->addItem(QStringLiteral("English"), QStringLiteral("en"));
        target_->setCurrentIndex(qMax(0, target_->findData(settings_.value(QStringLiteral("target"), QStringLiteral("ru")))));
        form->addRow(QStringLiteral("Перевод сообщений других игроков на"), target_);
        ocr_ = new QComboBox(this);
        ocr_->setToolTip(QStringLiteral("Язык OCR задаёт распознаваемый алфавит. Язык сообщения определяется автоматически."));
        form->addRow(QStringLiteral("Язык OCR"), ocr_);
        layout->addLayout(form);
        hidePlaying_ = new QCheckBox(QStringLiteral("Скрывать оверлей во время карты"), this);
        hidePlaying_->setChecked(settings_.value(QStringLiteral("hidePlaying"), true).toBool());
        layout->addWidget(hidePlaying_);

        auto *controls = new QHBoxLayout;
        start_ = new HoverButton(QStringLiteral("Start"), this);
        stop_ = new HoverButton(QStringLiteral("Stop"), this);
        auto *area = new HoverButton(QStringLiteral("Настроить область чата"), this);
        controls->addWidget(start_);
        controls->addWidget(stop_);
        layout->addLayout(controls);
        layout->addWidget(area);

        auto *hint = new QLabel(QStringLiteral(
            "Откройте чат комнаты, нажмите «Настроить область чата» и вернитесь в игру за 4 секунды. "
            "Перевод выполняется локальной ИИ-моделью."), this);
        hint->setWordWrap(true);
        layout->addWidget(hint);

        auto *draftSetup = new HoverButton(QStringLiteral("Настроить поле ввода чата"), this);
        layout->addWidget(draftSetup);
        draftRegion_ = settings_.value(QStringLiteral("draftRegion")).toRectF();
        panel_ = new QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus);
        panel_->setAttribute(Qt::WA_ShowWithoutActivating);
        panel_->setStyleSheet(QStringLiteral("QWidget { background: black; color: white; } QPushButton { background: transparent; border: 1px solid transparent; padding: 6px; } QPushButton:hover, QPushButton:focus { border: 1px solid white; } QPushButton:disabled { color: #777; border-color: transparent; }"));
        auto *pl = new QVBoxLayout(panel_);
        draftLabel_ = new QLabel(panel_); draftLabel_->setWordWrap(true); draftLabel_->setTextFormat(Qt::PlainText);
        pl->addWidget(draftLabel_);
        auto *buttons = new QHBoxLayout;
        outgoing_ = new QComboBox(this);
        const QStringList tags = {"en","ja","zh","ko","de","fr","es","pt","tr","kk","ru"};
        const QStringList names = {"English","日本語","中文","한국어","Deutsch","Français","Español","Português","Türkçe","Қазақша","Русский"};
        for (qsizetype i = 0; i < tags.size(); ++i) outgoing_->addItem(names.at(i), tags.at(i));
        form->addRow(QStringLiteral("Перевод моих сообщений на"), outgoing_);
        outgoing_->setCurrentIndex(qMax(0, outgoing_->findData(settings_.value(QStringLiteral("outgoing"), QStringLiteral("en")))));
        layout->addStretch();
        auto applyLanguage = [this, form, area, draftSetup, hint] {
            auto label = [form](QWidget *w, const QString &v) { if (auto *l = qobject_cast<QLabel *>(form->labelForField(w))) { l->setWordWrap(true); l->setText(v); } };
            label(target_, loc("Перевод сообщений других игроков на", "Translate other players' messages to"));
            label(outgoing_, loc("Перевод моих сообщений на", "Translate my messages to"));
            label(ocr_, loc("Язык OCR", "OCR language"));
            ocr_->setToolTip(loc("Язык распознавания текста", "Text recognition language"));
            if (ocr_->count()) ocr_->setItemText(0, loc("Авто (латиница и русский)", "Auto (Latin and Russian)"));
            hidePlaying_->setText(loc("Скрывать оверлей во время карты", "Hide overlay while playing"));
            area->setText(loc("Настроить область чата", "Configure chat area"));
            draftSetup->setText(loc("Настроить поле ввода чата", "Configure chat input"));
            hint->setText(loc("Откройте чат комнаты и вернитесь в игру за 4 секунды после настройки области. Перевод выполняется локальной ИИ-моделью.", "Open the room chat and return to the game within 4 seconds after selecting an area. Translation runs locally."));
        };
        applyLanguage();
        connect(languageSwitch, &QComboBox::currentIndexChanged, this, [this, applyLanguage](int index) {
            english_ = index == 1; settings_.setValue(QStringLiteral("uiLanguage"), english_ ? QStringLiteral("en") : QStringLiteral("ru")); applyLanguage(); tick();
        });
        copy_ = new HoverButton(QStringLiteral("Copy"), panel_);
        replace_ = new HoverButton(QStringLiteral("Replace"), panel_);
        buttons->addWidget(copy_); buttons->addWidget(replace_); pl->addLayout(buttons);
        copy_->setEnabled(false); replace_->setEnabled(false);
        const auto panelHandle = reinterpret_cast<HWND>(panel_->winId());
        SetWindowLongPtrW(panelHandle, GWL_EXSTYLE,
            (GetWindowLongPtrW(panelHandle, GWL_EXSTYLE) & ~WS_EX_TRANSPARENT) | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW);
        panel_->setAttribute(Qt::WA_TransparentForMouseEvents, false);
        copy_->setFocusPolicy(Qt::NoFocus); replace_->setFocusPolicy(Qt::NoFocus);
        SetWindowDisplayAffinity(panelHandle, WDA_EXCLUDEFROMCAPTURE);
        connect(draftSetup, &QPushButton::clicked, this, [this] {
            if (calibrating_) return;
            calibrating_ = true; clearWork(false); panel_->hide(); hide();
            QTimer::singleShot(4000, this, [this] {
                const auto g = capture::findGameWindow();
                const auto image = capture::grabGameChat(g, g.nativeClient);
                showNormal(); activateWindow();
                if (!image.isNull()) {
                    Regions r; r.chat = draftRegion_.isEmpty() ? QRectF(0.5,0.8,0.4,0.05) : draftRegion_; r.overlay = r.chat;
                    RegionDialog d(image,r,this); d.setWindowTitle(loc("Выделите только поле ввода (Захват)", "Select only the chat input (Capture)"));
                    if (d.exec() == QDialog::Accepted) { draftRegion_ = d.regions().chat; settings_.setValue(QStringLiteral("draftRegion"),draftRegion_); }
                }
                calibrating_ = false;
            });
        });
        connect(outgoing_, &QComboBox::currentIndexChanged, this, [this] { settings_.setValue(QStringLiteral("outgoing"), outgoing_->currentData()); draftText_.clear(); draftResult_.clear(); draftCandidate_.clear(); draftSamples_=0; draftVerified_=false; draftFrame_ = {}; ++draftRevision_; });
        connect(copy_, &QPushButton::clicked, this, [this] { if (draftVerified_ && !draftResult_.isEmpty()) QApplication::clipboard()->setText(draftResult_); });
        connect(replace_, &QPushButton::clicked, this, [this] {
            const auto g = capture::findGameWindow(game_.handle);
            if (!g.foreground || g.playing || draftResult_.isEmpty() || draftRegion_.isEmpty() ) return;
            const auto area = capture::mapRegion(g.nativeClient,draftRegion_);
            if (!draftVerified_ || draftResult_.isEmpty()) return;
            QApplication::clipboard()->setText(draftResult_);
            const auto pt = area.center(); SetCursorPos(pt.x(),pt.y());
            INPUT input[2]{}; input[0].type = input[1].type = INPUT_MOUSE; input[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN; input[1].mi.dwFlags = MOUSEEVENTF_LEFTUP; SendInput(2,input,sizeof(INPUT));
            const auto revision = draftRevision_;
            QTimer::singleShot(100,this,[this,g,revision] {
                if (!running_ || revision != draftRevision_) return;
                if (GetForegroundWindow() != reinterpret_cast<HWND>(g.handle)) return;
                INPUT keys[8]{}; const WORD codes[] = {VK_CONTROL,'A','A',VK_CONTROL,VK_CONTROL,'V','V',VK_CONTROL};
                for(int i=0;i<8;++i) { keys[i].type=INPUT_KEYBOARD; keys[i].ki.wVk=codes[i]; if(i%4>=2) keys[i].ki.dwFlags=KEYEVENTF_KEYUP; }
                SendInput(8,keys,sizeof(INPUT));
            });
        });
        connect(&draftScan_, &QFutureWatcher<capture::OcrResult>::finished, this, [this] {
            if (!canCapture() || draftScanRevision_ != draftRevision_) return;
            QStringList lines; for (const auto &line : draftScan_.result().lines) lines.append(line.text);
            auto text = lines.join(u' ').simplified();
            diagnostic(QStringLiteral("draft OCR"), text + draftScan_.result().error);
            if (text.contains(QRegularExpression(QStringLiteral("(?:введите|введи|enter|type)\\s*(?:сообщ|message)"), QRegularExpression::CaseInsensitiveOption))) text.clear();
            if (!draftScan_.result().error.isEmpty()) return;
            if (text == draftText_) {
                draftCandidate_ = text; draftSamples_ = 0; draftVerified_ = true; return;
            }
            if (text != draftCandidate_) { draftCandidate_ = text; draftSamples_ = 1; return; }
            if (++draftSamples_ < (text.isEmpty() ? 3 : 2)) return;
            draftSamples_ = 0;
            draftText_ = text; draftResult_.clear(); ++draftRevision_;
            draftVerified_ = true;
            draftDue_ = clock_.elapsed()+800;
            if (text.isEmpty()) panel_->hide();
            else draftLabel_->setText(QStringLiteral("AI…"));
        });
        tray_ = new QSystemTrayIcon(windowIcon(), this);
        tray_->setToolTip(windowTitle());
        auto *menu = new QMenu(this);
        menu->addAction(QStringLiteral("Открыть"), this, [this] { showNormal(); activateWindow(); });
        menu->addAction(QStringLiteral("Start"), start_, &QPushButton::click);
        menu->addAction(QStringLiteral("Stop"), stop_, &QPushButton::click);
        menu->addSeparator();
        menu->addAction(QStringLiteral("Выход"), qApp, &QApplication::quit);
        tray_->setContextMenu(menu);
        connect(tray_, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
                showNormal();
                activateWindow();
            }
        });
        if (QSystemTrayIcon::isSystemTrayAvailable())
            tray_->show();

        connect(start_, &QPushButton::clicked, this, [this] {
            if (!calibrated_) {
                calibrate();
                return;
            }
            if (ocr_->count() == 0) {
                refreshLanguages();
                if (ocr_->count() == 0) {
                    QMessageBox::information(this, windowTitle(), QStringLiteral(
                        "Добавьте язык с компонентом распознавания текста в параметрах Windows и нажмите Start снова."));
                    return;
                }
            }

            running_ = true;
            lastFrame_ = {};
            tick();
        });
        connect(stop_, &QPushButton::clicked, this, [this] {
            running_ = false;
            clearWork(false);
            tick();
        });
        connect(area, &QPushButton::clicked, this, [this] { calibrate(); });
        connect(target_, &QComboBox::currentIndexChanged, this, [this] {
            settings_.setValue(QStringLiteral("target"), target_->currentData());
            clearWork(true);
        });
        connect(ocr_, &QComboBox::currentIndexChanged, this, [this] {
            settings_.setValue(QStringLiteral("ocr"), ocr_->currentData());
            clearWork(false);
        });
        connect(hidePlaying_, &QCheckBox::toggled, this, [this](bool checked) {
            settings_.setValue(QStringLiteral("hidePlaying"), checked);
            tick();
        });
        connect(&scan_, &QFutureWatcher<capture::OcrResult>::finished, this, [this] { acceptScan(); });
        connect(&translator_, &Translator::finished, this, [this](quint64 id, const QString &value,
                                                                  const QString &, const QString &error) {

            if (id == draftJob_ && draftJob_ != 0) {
                draftJob_ = 0;
                diagnostic(QStringLiteral("draft AI"), value + error);
                if (draftJobRevision_ == draftRevision_) { draftResult_ = error.isEmpty() ? value : QString{}; draftLabel_->setText(error.isEmpty() ? value : error); if (!error.isEmpty()) { draftSubmitted_=0; draftDue_=clock_.elapsed()+3000; } }
                pumpTranslations(); return;
            }
            auto token = jobs_.find(id);
            if (token == jobs_.end())
                return;
            diagnostic(QStringLiteral("chat response %1").arg(id), error.isEmpty() ? value : error);
            const auto message = token.value();
            jobs_.erase(token);
            const auto key = messageKey(message);
            if (error.isEmpty()) {
                seen_.insert(key);
                order_.enqueue(key);
                if (order_.size() > 4096) seen_.remove(order_.dequeue());
            }
            if (!error.isEmpty()) {
                retryAfter_.insert(key, clock_.elapsed() + 15000);
                error_ = error;
            }
            else if (!value.isEmpty()) {
                cache_.insert(key, value);
                if (cache_.size() > 4096) cache_.erase(cache_.begin());
                error_.clear();
            }
            updateOverlay();
            pumpTranslations();
        });
        refreshLanguages();
        connect(&timer_, &QTimer::timeout, this, [this] { tick(); });
        timer_.start(250);
        tick();
    }

    ~Window() override
    {
        timer_.stop();
        scan_.waitForFinished();
        draftScan_.waitForFinished();
        delete panel_;
    }

protected:
    void closeEvent(QCloseEvent *event) override
    {
        if (tray_->isVisible()) {
            hide();
            event->ignore();
        } else {
            event->accept();
        }
    }

    void changeEvent(QEvent *event) override
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::WindowStateChange && isMinimized() && tray_->isVisible())
            QTimer::singleShot(0, this, [this] { if (isMinimized()) hide(); });
    }

private:
    bool english_ = false;
    QString loc(const char *ru, const char *en) const { return QString::fromUtf8(english_ ? en : ru); }
    void refreshLanguages()
    {
        const QSignalBlocker block(ocr_);
        ocr_->clear();
        const auto languages = capture::availableLanguages();
        if (!languages.isEmpty())
            ocr_->addItem(loc("Авто (латиница и русский)", "Auto (Latin and Russian)"), QStringLiteral("auto"));
        for (const auto &tag : languages)
            ocr_->addItem(tag, tag);
        const auto language = QStringLiteral("auto");
        ocr_->setCurrentIndex(qMax(0, ocr_->findData(language)));
    }

    void clearWork(bool clearSeen)
    {
        ++generation_;
        translator_.cancelAll();
        jobs_.clear();
        draftVerified_=false; draftCandidate_.clear(); draftSamples_=0; draftJob_=0; ++draftRevision_; draftText_.clear(); draftResult_.clear(); draftFrame_={}; panel_->hide();
        retryAfter_.clear();
        visible_.clear();
        lastFrame_ = {};
        if (clearSeen) {
            cache_.clear();
            seen_.clear();
            order_.clear();
        }
        error_.clear();
        overlay_.hide();
    }

    bool canCapture() const
    {
        return running_ && !calibrating_ && game_.foreground && !game_.nativeClient.isEmpty()
            && !(hidePlaying_->isChecked() && game_.playing);
    }

    void tick()
    {
        game_ = capture::findGameWindow(game_.handle);
        if (game_.handle && game_.handle != lastGame_) {
            lastGame_ = game_.handle;
            clearWork(true);
        }
        const auto state = !game_.handle ? loc("osu!lazer не найден", "osu!lazer not found")
            : !game_.foreground ? loc("osu!lazer найден, ожидаю активное окно", "osu!lazer found, waiting for active window")
            : hidePlaying_->isChecked() && game_.playing ? loc("Карта запущена, захват приостановлен", "Playing, capture paused")
            : !running_ ? loc("osu!lazer найден, перевод остановлен", "osu!lazer found, translation stopped")
            : loc("osu!lazer найден, читаю чат", "osu!lazer found, reading chat");
        status_->setText(error_.isEmpty() ? state : state + u'\n' + error_);
        start_->setEnabled(!running_ && !calibrating_);
        stop_->setEnabled(running_ && !calibrating_);
        updateOverlay();
        tickDraft();
        pumpTranslations();
        if (!canCapture() || scan_.isRunning() || scanPending_)
            return;

        const QRect area = capture::mapRegion(game_.nativeClient, regions_.chat);
        const QImage frame = capture::grabGameChat(game_, area);
        if (frame.isNull() || frame == lastFrame_)
            return;
        lastFrame_ = frame;
        scanGeneration_ = generation_;
        scanPending_ = true;
        const QString language = ocr_->currentData().toString();
        const int bodyStart = qRound(frame.width() * regions_.bodyColumn);

        scan_.setFuture(QtConcurrent::run([frame, language, bodyStart] {
            return capture::recognizeChat(frame, bodyStart, language);
        }));
    }

    void acceptScan()
    {
        scanPending_ = false;
        if (scanGeneration_ != generation_)
            return;
        if (!canCapture()) {
            lastFrame_ = {};
            return;
        }
        const auto current = capture::findGameWindow(game_.handle);
        if (current.handle != game_.handle || !current.foreground
            || (hidePlaying_->isChecked() && current.playing)) {
            lastFrame_ = {};
            return;
        }

        const auto result = scan_.result();

        if (!result.error.isEmpty()) {
            diagnostic(QStringLiteral("OCR error"), result.error);
            error_ = result.error;
            lastFrame_ = {};
            return;
        }
        for (const auto &line : result.lines) diagnostic(QStringLiteral("raw OCR"), line.text);
        const auto messages = parseChat(result.lines, qRound(lastFrame_.width() * regions_.bodyColumn));

        for (const auto &message : messages) diagnostic(QStringLiteral("parsed chat"), message.author + QStringLiteral(" | ") + message.body);
        visible_ = messages;
        updateOverlay();
        pumpTranslations();
    }

    void tickDraft()
    {
        if (!canCapture() || draftRegion_.isEmpty()) { panel_->hide(); draftVerified_=false; draftFrame_={}; return; }
        const auto area = capture::mapRegion(game_.nativeClient,draftRegion_);
        if (!draftScan_.isRunning() && clock_.elapsed() >= draftNextScan_) {
            draftNextScan_ = clock_.elapsed()+350;
            const auto frame = capture::grabGameChat(game_,area);
            if (!frame.isNull()) {
                draftFrame_=frame; draftScanRevision_=draftRevision_;
                draftScan_.setFuture(QtConcurrent::run([frame] { return capture::recognizeChat(frame.scaled(frame.width()*2,frame.height()*2,Qt::IgnoreAspectRatio,Qt::SmoothTransformation),0,QStringLiteral("auto")); }));
            }
        }
        if (draftText_.isEmpty()) { panel_->hide(); return; }
        if (!draftResult_.isEmpty()) draftLabel_->setText(draftResult_);
        else if (draftJob_ || draftSubmitted_ != draftRevision_) draftLabel_->setText(QStringLiteral("AI…"));
        copy_->setEnabled(draftVerified_ && !draftResult_.isEmpty()); replace_->setEnabled(draftVerified_ && !draftResult_.isEmpty());
        if (!panel_->isVisible()) { panel_->resize(360,65); panel_->show(); }
        const HWND hwnd = reinterpret_cast<HWND>(panel_->winId());

        RECT panelRect{};
        GetWindowRect(hwnd, &panelRect);

        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);

        const int panelHeight = panelRect.bottom - panelRect.top;
        const int y = qMin(area.bottom() + 6,
                           int(mi.rcWork.bottom) - panelHeight - 5);

        SetWindowPos(hwnd, HWND_TOPMOST, area.x(), y,
                     0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    }

    void pumpTranslations()
    {
        if (!canCapture() || draftJob_) return;
        if (!draftText_.isEmpty() && draftSubmitted_ != draftRevision_ && (!draftVerified_ || clock_.elapsed() < draftDue_)) return;
        if (jobs_.isEmpty() && !draftText_.isEmpty() && draftSubmitted_ != draftRevision_ && clock_.elapsed() >= draftDue_ && draftVerified_) {
            draftSubmitted_=draftJobRevision_=draftRevision_; draftJob_=++nextId_;
            translator_.translate(draftJob_,draftText_,outgoing_->currentData().toString()); return;
        }
        for (const auto &message : visible_) {
            if (jobs_.size() >= 1) break;
            
            const auto key = messageKey(message);
            if (cache_.contains(key) || seen_.contains(key) || retryAfter_.value(key, 0) > clock_.elapsed()
                || std::any_of(jobs_.cbegin(), jobs_.cend(), [&key](const auto &job) {
                    return messageKey(job) == key;
                }))
                continue;
            retryAfter_.remove(key);
            const quint64 id = ++nextId_;
            jobs_.insert(id, message);
            diagnostic(QStringLiteral("chat request %1 target=%2").arg(id).arg(target_->currentData().toString()), message.body);

            translator_.translate(id, message.body, target_->currentData().toString());
        }
    }

    void updateOverlay()
    {
        if (!canCapture()) { overlay_.hide(); return; }
        QList<PositionedText> rows;
        for (const auto &message : visible_) {
            const auto it = cache_.constFind(messageKey(message));
            if (it != cache_.constEnd()) rows.append({it.value(), message.bounds});
        }
        const auto area = capture::mapRegion(game_.nativeClient, regions_.chat);
        if (!overlay_.displayRows(area, rows))
            error_ = loc("Windows не исключила оверлей из захвата.", "Windows did not exclude the overlay from capture.");
    }

    void calibrate()
    {
        if (calibrating_)
            return;
        if (!capture::findGameWindow().handle) {
            QMessageBox::information(this, windowTitle(), loc("Сначала откройте osu!lazer и чат комнаты.", "Open osu!lazer and the room chat first."));
            return;
        }
        calibrating_ = true;
        clearWork(false);
        hide();
        QTimer::singleShot(4000, this, [this] {
            const auto game = capture::findGameWindow();
            const auto snapshot = capture::grabGameChat(game, game.nativeClient);
            showNormal();
            activateWindow();
            if (snapshot.isNull()) {
                QMessageBox::information(this, windowTitle(), QStringLiteral(
                    "Снимок не получен. После нажатия кнопки сделайте osu!lazer активным окном за 4 секунды."));
            } else {
                RegionDialog dialog(snapshot, regions_, this);
                if (dialog.exec() == QDialog::Accepted) {
                    regions_ = dialog.regions();
                    calibrated_ = true;
                    settings_.setValue(QStringLiteral("capture"), regions_.chat);
                    settings_.setValue(QStringLiteral("overlay"), regions_.overlay);
                    settings_.setValue(QStringLiteral("bodyColumn"), regions_.bodyColumn);
                    settings_.setValue(QStringLiteral("calibrated"), true);
                }
            }
            calibrating_ = false;
            tick();
        });
    }


    QWidget *panel_ = nullptr;
    QLabel *draftLabel_ = nullptr;
    QPushButton *copy_ = nullptr, *replace_ = nullptr;
    QComboBox *outgoing_ = nullptr;
    QRectF draftRegion_;
    QImage draftFrame_;
    bool draftVerified_=false;
    QString draftText_, draftResult_, draftCandidate_;
    int draftSamples_=0;
    qint64 draftNextScan_=0;
    QFutureWatcher<capture::OcrResult> draftScan_;
    quint64 draftRevision_=0, draftScanRevision_=0, draftJob_=0, draftJobRevision_=0, draftSubmitted_=0;
    qint64 draftDue_=0;
    QSettings settings_;
    Regions regions_;
    capture::GameWindow game_;
    Overlay overlay_;
    Translator translator_;
    QFutureWatcher<capture::OcrResult> scan_;
    QElapsedTimer clock_;
    QTimer timer_;
    QTimer backgroundTimer_;
    QImage lastFrame_;
    QSet<QString> seen_;
    QQueue<QString> order_;
    QMap<quint64, ChatMessage> jobs_;
    QMap<QString, QString> cache_;
    QMap<QString, qint64> retryAfter_;
    QList<ChatMessage> visible_;
    QString error_;
    quintptr lastGame_ = 0;
    quint64 nextId_ = 0;
    quint64 generation_ = 0;
    quint64 scanGeneration_ = 0;
    bool running_ = false;
    bool calibrated_ = false;
    bool calibrating_ = false;
    bool scanPending_ = false;
    QLabel *status_;
    QComboBox *target_;
    QComboBox *ocr_;
    QCheckBox *hidePlaying_;
    QPushButton *start_;
    QPushButton *stop_;
    QSystemTrayIcon *tray_;
};

} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    const int fontId = QFontDatabase::addApplicationFont(
        QStringLiteral(":/fonts/Exo2-Medium.ttf")
    );

    if (fontId >= 0) {
        const auto families =
            QFontDatabase::applicationFontFamilies(fontId);

        if (!families.isEmpty()) {
            app.setFont(QFont(families.first(), 11));
        }
    } else {
        qWarning() << "Failed to load Exo 2 font";
    }

    if (app.arguments().contains(QStringLiteral("--debug-translation")))
        qputenv("OSU_TRANSLATOR_DEBUG", "1");

    diagnostic(QStringLiteral("startup"),
        QDateTime::currentDateTime().toString(Qt::ISODate)
        + QStringLiteral(" v0.7.0"));

    QIcon heart(QStringLiteral(":/icons/moon.png"));

    if (heart.isNull())
        heart = QIcon(QStringLiteral(":/icons/moon.ico"));

    app.setWindowIcon(heart);

    diagnostic(QStringLiteral("icon"),
        heart.isNull() ? QStringLiteral("missing")
                       : QStringLiteral("loaded"));

    QCoreApplication::setOrganizationName(QStringLiteral("osu-Translator"));
    QCoreApplication::setApplicationName(QStringLiteral("osu! Translator"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.7.0"));

    app.setQuitOnLastWindowClosed(
        !QSystemTrayIcon::isSystemTrayAvailable());

    Window window;
    window.show();

    return app.exec();
}
