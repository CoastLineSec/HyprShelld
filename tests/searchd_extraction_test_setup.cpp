#include "searchd/extraction_process.h"
#include <QCoreApplication>

static void configureExtractionHelper() {
  HyprShelld::Searchd::setExtractionHelperExecutable(
      QStringLiteral(HYPRSHELLD_TEST_EXTRACT_EXECUTABLE));
}
Q_COREAPP_STARTUP_FUNCTION(configureExtractionHelper)
