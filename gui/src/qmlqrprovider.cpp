#include "qmlqrprovider.h"

#include <qrcodegen.hpp>

#include <QPainter>
#include <QUrl>

namespace
{
    // The light margin scanners need around the code, in modules
    constexpr int quiet_zone = 4;
}

QmlQrProvider::QmlQrProvider()
    : QQuickImageProvider(QQmlImageProviderBase::Image)
{
}

QImage QmlQrProvider::requestImage(const QString &id, QSize *size, const QSize &requested_size)
{
    const QByteArray text = QUrl::fromPercentEncoding(id.toUtf8()).toUtf8();
    if(text.isEmpty())
        return {};
    qrcodegen::QrCode code = qrcodegen::QrCode::encodeText(text.constData(), qrcodegen::QrCode::Ecc::MEDIUM);
    const int modules = code.getSize() + 2 * quiet_zone;
    const int wanted = qMax(requested_size.width(), requested_size.height());
    // Whole pixels per module keep the edges sharp
    const int scale = qMax(1, wanted > 0 ? wanted / modules : 8);
    QImage image(modules * scale, modules * scale, QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter painter(&image);
    for(int y = 0; y < code.getSize(); y++)
    {
        for(int x = 0; x < code.getSize(); x++)
        {
            if(code.getModule(x, y))
                painter.fillRect((x + quiet_zone) * scale, (y + quiet_zone) * scale, scale, scale, Qt::black);
        }
    }
    painter.end();
    if(size)
        *size = image.size();
    return image;
}
