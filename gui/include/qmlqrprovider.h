#pragma once

#include <QQuickImageProvider>

// Draws QR codes for QML: image://qr/<percent-encoded text>
class QmlQrProvider : public QQuickImageProvider
{
public:
    explicit QmlQrProvider();
    QImage requestImage(const QString &id, QSize *size, const QSize &requested_size) override;
};
