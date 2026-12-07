// A picture file of any pixel size that costs nothing: a BMP header (with a few pixels' worth of
// data) that QImageReader::size() reads as `size`. It does not decode; the tests that use it read
// sizes only.
#pragma once

#include <QByteArray>
#include <QSize>
#include <QtEndian>

namespace fake {

inline QByteArray sizedPicture(QSize size)
{
    QByteArray bmp(54, '\0');
    const auto put32 = [&bmp](int at, quint32 value) { qToLittleEndian(value, bmp.data() + at); };
    const auto put16 = [&bmp](int at, quint16 value) { qToLittleEndian(value, bmp.data() + at); };
    bmp[0] = 'B';
    bmp[1] = 'M';
    put32(2, 54 + 16);
    put32(10, 54); // where the pixels start
    put32(14, 40); // BITMAPINFOHEADER
    put32(18, quint32(size.width()));
    put32(22, quint32(size.height()));
    put16(26, 1); // planes
    put16(28, 24); // bits per pixel
    bmp.append(16, '\x7f');
    return bmp;
}

} // namespace fake
