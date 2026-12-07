#pragma once
#include <QRect>
#include <QString>
#include <QStringList>
#include <QList>
struct PositionedText { QString text; QRect bounds; };
#include <QWidget>

class Overlay final : public QWidget
{
public:
    Overlay();
    bool displayRows(const QRect &nativeRect, const QList<PositionedText> &rows);
    bool display(const QRect &nativeRect, const QStringList &messages, bool overlapsCapture);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    bool excludedFromCapture_ = false;
    QStringList messages_;
    QList<PositionedText> rows_;
    QSize nativeSize_;
};
