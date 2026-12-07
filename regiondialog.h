#pragma once

#include <QDialog>
#include <QImage>
#include <QRectF>

struct Regions
{
    QRectF chat;
    QRectF overlay;
    double bodyColumn = 0.22;
};

class RegionPreview;

class RegionDialog final : public QDialog
{
public:
    RegionDialog(const QImage &snapshot, const Regions &regions, QWidget *parent);
    Regions regions() const;

private:
    RegionPreview *preview_;
};
