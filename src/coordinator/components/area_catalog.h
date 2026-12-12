#pragma once

#include <QIODevice>
#include <QList>
#include <QString>

namespace HyprShelld {

class AreaCatalog final {
public:
    static AreaCatalog read(QIODevice &source);
    bool isEmpty() const { return cities_.isEmpty(); }
    QString labelFor(double latitude, double longitude, double accuracyMetres) const;

private:
    struct City {
        QString name;
        double latitude;
        double longitude;
    };
    QList<City> cities_;
};

bool hasOfflineAreaCatalog();
QString approximateAreaLabel(double latitude, double longitude, double accuracyMetres);

} // namespace HyprShelld
