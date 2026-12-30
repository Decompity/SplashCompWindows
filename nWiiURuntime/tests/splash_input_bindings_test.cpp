#include "runtime/splash_input_bindings.h"
#include "test_support.h"

int main() {
    test::TempDir temp;
    const auto path = temp.path() / "splash-controls.ini";
    nwii::runtime::SplashInputBindings bindings(path);
    std::string error;

    test::require(bindings.save(error), "save initial controls file");
    bindings.source = nwii::runtime::InputSource::keyboard;
    bindings.device = "test-gamepad";
    test::require(bindings.save(error), "replace existing controls file");

    nwii::runtime::SplashInputBindings loaded(path);
    test::require(loaded.load(error), "load replaced controls file");
    test::require(loaded.source == nwii::runtime::InputSource::keyboard &&
                      loaded.device == "test-gamepad",
                  "replacement contains the latest bindings");
}
