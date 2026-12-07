#include "regiondialog.h"

#include <QDialogButtonBox>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QRadioButton>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>

class RegionPreview final : public QWidget
{
public:
    enum Mode { Chat, Column, Overlay };
    RegionPreview(const QImage &image, const Regions &regions, QWidget *parent)
        : QWidget(parent), image_(image), regions(regions)
    {
        setMinimumSize(500, 275);
        setCursor(Qt::CrossCursor);
    }

    Regions regions;
    Mode mode = Chat;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor(25, 25, 25));
        const QRectF imageArea = previewRect();
        p.drawImage(imageArea, image_);
        const auto toPixels = [&imageArea](const QRectF &area) {
            return QRectF(imageArea.x() + area.x() * imageArea.width(),
                          imageArea.y() + area.y() * imageArea.height(),
                          area.width() * imageArea.width(), area.height() * imageArea.height());
        };
        const QRectF capture = toPixels(regions.chat);
        p.setPen(QPen(QColor(242, 82, 178), 2, Qt::DashLine));
        p.drawRect(toPixels(regions.overlay));
        p.setPen(QPen(QColor(86, 230, 164), 2));
        p.drawRect(capture);
        p.setPen(QPen(QColor(255, 205, 77), 2));
        const qreal column = capture.x() + capture.width() * regions.bodyColumn;
        p.drawLine(QPointF(column, capture.top()), QPointF(column, capture.bottom()));
        if (dragging_) {
            p.setPen(QPen(Qt::white, 1));
            p.drawRect(toPixels(QRectF(first_, current_).normalized()));
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton || !previewRect().contains(event->position()))
            return;
        first_ = current_ = normalize(event->position());
        if (mode == Column) {
            regions.bodyColumn = qBound(0.02, (first_.x() - regions.chat.x()) / regions.chat.width(), 0.95);
        } else {
            dragging_ = true;
        }
        update();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (dragging_) {
            current_ = normalize(event->position());
            update();
        }
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (!dragging_ || event->button() != Qt::LeftButton)
            return;
        dragging_ = false;
        const QRectF selection = QRectF(first_, normalize(event->position())).normalized();
        if (selection.width() >= 0.05 && selection.height() >= 0.025) {
            if (mode == Chat)
                regions.chat = selection;
            else
                regions.overlay = selection;
        }
        update();
    }

private:
    QRectF previewRect() const
    {
        const QSize scaled = image_.size().scaled(size(), Qt::KeepAspectRatio);
        return QRectF((width() - scaled.width()) / 2.0, (height() - scaled.height()) / 2.0,
                      scaled.width(), scaled.height());
    }

    QPointF normalize(const QPointF &position) const
    {
        const QRectF bounds = previewRect();
        return {qBound(0.0, (position.x() - bounds.x()) / bounds.width(), 1.0),
                qBound(0.0, (position.y() - bounds.y()) / bounds.height(), 1.0)};
    }

    QImage image_;
    QPointF first_;
    QPointF current_;
    bool dragging_ = false;
};

RegionDialog::RegionDialog(const QImage &snapshot, const Regions &regions, QWidget *parent)
    : QDialog(parent), preview_(new RegionPreview(snapshot, regions, this))
{
    setWindowTitle(QStringLiteral("Настройка чата osu!lazer"));
    resize(950, 650);
    auto *layout = new QVBoxLayout(this);
    auto *instructions = new QLabel(QStringLiteral(
        "Обведите строки чата вместе с именами, без поля ввода и заголовка. "
        "Затем поставьте линию в зазоре между именами и сообщениями. "
        "Розовый прямоугольник задаёт положение перевода."), this);
    instructions->setWordWrap(true);
    layout->addWidget(instructions);
    auto *modes = new QHBoxLayout;
    const auto addMode = [&](const QString &label, RegionPreview::Mode mode) {
        auto *button = new QRadioButton(label, this);
        modes->addWidget(button);
        connect(button, &QRadioButton::toggled, this, [this, mode](bool checked) {
            if (checked)
                preview_->mode = mode;
        });
        return button;
    };
    addMode(QStringLiteral("Захват"), RegionPreview::Chat)->setChecked(true);
    addMode(QStringLiteral("Граница имени"), RegionPreview::Column);
    addMode(QStringLiteral("Оверлей"), RegionPreview::Overlay);
    auto *match = new QPushButton(QStringLiteral("Оверлей поверх чата"), this);
    connect(match, &QPushButton::clicked, this, [this] {
        preview_->regions.overlay = preview_->regions.chat;
        preview_->update();
    });
    modes->addWidget(match);
    layout->addLayout(modes);
    layout->addWidget(preview_, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

Regions RegionDialog::regions() const
{
    return preview_->regions;
}
