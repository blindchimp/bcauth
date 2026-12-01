#include "core/QrDecoder.h"

#include <QImage>

#include <BarcodeFormat.h>
#include <ImageView.h>
#include <ReadBarcode.h>

QString QrDecoder::decode(const QImage &image)
{
    if (image.isNull())
        return {};

    const QImage gray = image.convertToFormat(QImage::Format_Grayscale8);
    if (gray.isNull())
        return {};

    try {
        const ZXing::ImageView view(
            gray.constBits(),
            gray.width(),
            gray.height(),
            ZXing::ImageFormat::Lum,
            gray.bytesPerLine());

        const ZXing::Barcode result = ZXing::ReadBarcode(
            view,
            ZXing::ReaderOptions().setFormats(ZXing::BarcodeFormat::QRCode));

        if (result.isValid())
            return QString::fromStdString(result.text());
    } catch (const std::exception &) {
    }

    return {};
}
