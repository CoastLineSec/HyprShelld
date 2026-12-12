#pragma once

#include <QStringView>

namespace HyprShelld {
inline bool validDnsDomain(QStringView domain)
{
    if (domain == u"~.")
        return true;
    if (domain.startsWith(u'~'))
        domain = domain.sliced(1);
    if (domain.endsWith(u'.'))
        domain.chop(1);
    if (domain.isEmpty() || domain.size() > 253)
        return false;
    for (const auto label : domain.split(u'.')) {
        if (label.isEmpty() || label.size() > 63 || label.startsWith(u'-') || label.endsWith(u'-'))
            return false;
        for (const QChar c : label) {
            if (!((c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'-'))
                return false;
        }
    }
    return true;
}
}
