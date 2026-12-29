// Qt registers the module at load time. Reference the generated symbol to
// retain its library without calling the registration function a second time.
void qml_register_types_HyprShelld_UI();

namespace {
[[gnu::used, gnu::retain]] const auto keepUiRegistration = &qml_register_types_HyprShelld_UI;
}
