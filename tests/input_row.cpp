// Standalone renderer test. No interactive console is required.
#include <sstream>
#include <stdexcept>
#include "../src/console_gui.cpp"

int main() {
    using namespace zfm::console;
    const auto border = borderStyle("");
    const auto frame = std::string(dialogBackground) + border;
    for (int width : {36, 72, 86}) {
        for (const std::string& value : std::vector<std::string>{"", "test", "Каталог", std::string(120, 'a') + "Я"}) {
            std::ostringstream capture;
            auto* old = paint().rdbuf(capture.rdbuf());
            drawInputRow(value, width, border);
            paint().rdbuf(old);
            const auto body = value.size() > 100 ? std::string(width - 6, 'a') + "Я" : value;
            const auto expected = frame + "│ " + dialogInputBackground + body + "│"
                + std::string(width - 5 - textWidth(body), ' ') + frame + " │";
            if (capture.str() != expected) throw std::runtime_error("Input row crossed its border");
        }
    }
    std::cout << "12 input row checks passed\n";
}
