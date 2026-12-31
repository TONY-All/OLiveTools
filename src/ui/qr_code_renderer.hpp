#pragma once

#include <QPixmap>
#include <QString>

namespace olivetools {

class QrCodeRenderer {
public:
    static QPixmap render(const QString &text, int targetSizePx = 220, int quietZoneModules = 4);
};

} // namespace olivetools
