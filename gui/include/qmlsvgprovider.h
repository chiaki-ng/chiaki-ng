#pragma once

#include <QQuickImageProvider>

class QmlSvgProvider : public QQuickImageProvider
{
public:
    explicit QmlSvgProvider();
    QImage requestImage(const QString &id, QSize *size, const QSize &requested_size) override;

private:
    QImage drawIcon(const QString &file_name, const QColor &color, QSize *size, const QSize &requested_size) const;
    QImage drawConsoleImage(const QString &file_name, const QString &state, QSize *size, const QSize &requested_size) const;
    QImage drawButtonImage(const QString &file_name, const QString &button, QSize *size, const QSize &requested_size) const;
};
