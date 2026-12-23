pkg_check_modules(CalculatorMath REQUIRED IMPORTED_TARGET gmpxx mpfr>=4.2)
qt_add_library(hyprshelld-calculator-core STATIC expression.cpp expression.h calculation.cpp calculation.h
    units.cpp units.h
    programmer.cpp programmer.h)
target_include_directories(hyprshelld-calculator-core PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-calculator-core PUBLIC Qt6::Core Qt6::Gui PRIVATE PkgConfig::CalculatorMath)

qt_add_executable(hyprshelld-calculatord main.cpp)
qt_add_qml_module(hyprshelld-calculatord
    URI HyprShelld.Calculator
    QML_FILES Main.qml HistoryPage.qml StandardPage.qml ConverterPage.qml ProgrammerPage.qml)
target_link_libraries(hyprshelld-calculatord PRIVATE
    Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 hyprshelld-calculator-core
    hyprshelld-application-lifecycle hyprshelld-client hyprshelld-ui)
file(RELATIVE_PATH calculator_library_path "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
set_target_properties(hyprshelld-calculatord PROPERTIES INSTALL_RPATH "$ORIGIN/${calculator_library_path}")
install(TARGETS hyprshelld-calculatord RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
