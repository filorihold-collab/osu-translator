#include "overlay.h"

#include <QPainter>
#include <QFontMetrics>
#include <QTextLayout>
#include <windows.h>

Overlay::Overlay()
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint
                        | Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setFocusPolicy(Qt::NoFocus);
    const auto handle = reinterpret_cast<HWND>(winId());
    const auto style = GetWindowLongPtrW(handle, GWL_EXSTYLE);
    SetWindowLongPtrW(handle, GWL_EXSTYLE, style | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW);
    excludedFromCapture_ = SetWindowDisplayAffinity(handle, WDA_EXCLUDEFROMCAPTURE);
}

bool Overlay::display(const QRect &nativeRect, const QStringList &messages, bool overlapsCapture)
{
    rows_.clear();
    if (messages.isEmpty() || nativeRect.isEmpty()) {
        hide();
        return true;
    }
    if (overlapsCapture && !excludedFromCapture_) {
        hide();
        return false;
    }
    if (messages_ != messages) {
        messages_ = messages;
        update();
    }
    if (!isVisible())
        show();
    const auto handle = reinterpret_cast<HWND>(winId());
    SetWindowPos(handle, HWND_TOPMOST, nativeRect.x(), nativeRect.y(), nativeRect.width(), nativeRect.height(),
                 SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    return true;
}

bool Overlay::displayRows(const QRect &nativeRect, const QList<PositionedText> &rows)
{
    if (rows.isEmpty() || nativeRect.isEmpty()) { hide(); return true; }
    if (!excludedFromCapture_) { hide(); return false; }
    rows_ = rows;
    nativeSize_ = nativeRect.size();
    if (!isVisible()) show();
    SetWindowPos(reinterpret_cast<HWND>(winId()), HWND_TOPMOST, nativeRect.x(), nativeRect.y(),
                 nativeRect.width(), nativeRect.height(), SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    update();
    return true;
}

void Overlay::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    if (!rows_.isEmpty() && !nativeSize_.isEmpty()) {
        painter.scale(double(width()) / nativeSize_.width(), double(height()) / nativeSize_.height());
        for (const auto &row : rows_) {
            QRect r = row.bounds.adjusted(-2, -2, 2, 2).intersected(QRect(QPoint(), nativeSize_));
            if (r.isEmpty()) continue;
            // Extend to the right, but never cover the author column.
            r.setRight(nativeSize_.width() - 1);
            QFont f = font();
            const QRect textRect = r.adjusted(2, 0, -2, 0);
            int px = qBound(8, row.bounds.height() * 3 / 4, 17);
            const int flags = Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap;
            for (; px >= 7; --px) {
                f.setPixelSize(px);
                if (QFontMetrics(f).boundingRect(textRect, flags, row.text).height() <= textRect.height()) break;
            }
            if (px < 7) continue; // Preserve original rather than clip an unreadable translation.
            painter.save();
            painter.setClipRect(r);
            painter.fillRect(r, QColor(35, 32, 40, 255));
            painter.setFont(f);
            painter.setPen(Qt::white);
            painter.drawText(textRect, flags, row.text);
            painter.restore();
        }
        return;
    }
    QFont textFont = font();
    textFont.setPixelSize(15);
    painter.setFont(textFont);
    const int margin = 7;
    const int textWidth = width() - margin * 2 - 14;
    if (textWidth < 20)
        return;
    int bottom = height() - margin;
    for (auto it = messages_.crbegin(); it != messages_.crend(); ++it) {
        QTextLayout layout(*it, textFont);
        QTextOption options;
        options.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(options);
        layout.beginLayout();
        qreal textHeight = 0;
        for (auto line = layout.createLine(); line.isValid(); line = layout.createLine()) {
            line.setLineWidth(textWidth);
            line.setPosition({0, textHeight});
            textHeight += line.height();
        }
        layout.endLayout();
        const int bubbleHeight = qCeil(textHeight) + 8;
        if (bottom - bubbleHeight < 0)
            break;
        const QRect bubble(margin, bottom - bubbleHeight, textWidth + 14, bubbleHeight);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(20, 17, 23, 205));
        painter.drawRoundedRect(bubble, 6, 6);
        painter.setPen(QColor(250, 246, 250));
        layout.draw(&painter, QPointF(bubble.x() + 7, bubble.y() + 4));
        bottom -= bubbleHeight + 4;
    }
}
