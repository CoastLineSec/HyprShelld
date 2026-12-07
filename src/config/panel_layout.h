#pragma once

#include "config_values.h"

#include <QCoreApplication>

namespace HyprShelld {

// Output selections use the empty string for every connector, including monitors
// attached later. A framed output never runs a second standalone bar or dock.
struct PanelLayout {
  QString barOutput;
  QString dockOutput;
  QString frameOutput;
  QString barEdge;
  QString dockEdge;
  QString frameBarEdge;
  QString frameDockEdge;
  bool dockEnabled;
  bool frameEnabled;

  [[nodiscard]] QString conflict(bool movingBar, bool framed, const QString &edge) const {
    const auto &other = framed ? (movingBar ? frameDockEdge : frameBarEdge)
                               : (movingBar ? dockEdge : barEdge);
    if (other != edge || (movingBar && !dockEnabled))
      return {};

    QString display;
    if (framed) {
      display = frameOutput.isEmpty() ? QCoreApplication::translate("PanelLayout", "all framed displays") : frameOutput;
    } else {
      if (!barOutput.isEmpty() && !dockOutput.isEmpty() && barOutput != dockOutput)
        return {};
      display = barOutput.isEmpty() ? dockOutput : barOutput;
      if (frameEnabled && (frameOutput.isEmpty() || frameOutput == display))
        return {};
      if (display.isEmpty())
        display = QCoreApplication::translate("PanelLayout", "all standalone displays");
    }
    const auto label = edge == QStringLiteral("top") ? QCoreApplication::translate("PanelLayout", "Top")
                     : edge == QStringLiteral("bottom") ? QCoreApplication::translate("PanelLayout", "Bottom")
                     : edge == QStringLiteral("left") ? QCoreApplication::translate("PanelLayout", "Left")
                     : QCoreApplication::translate("PanelLayout", "Right");
    return (movingBar ? QCoreApplication::translate("PanelLayout", "%1 is used by the dock on %2.")
                      : QCoreApplication::translate("PanelLayout", "%1 is used by the bar on %2."))
        .arg(label, display);
  }

  [[nodiscard]] QString activeConflict() const {
    if (!dockEnabled)
      return {};
    if (frameEnabled) {
      const auto framed = conflict(false, true, frameDockEdge);
      if (!framed.isEmpty())
        return framed;
    }
    return conflict(false, false, dockEdge);
  }
};

} // namespace HyprShelld
