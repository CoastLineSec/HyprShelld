#include <hyprgraphics/resource/resources/TextResource.hpp>
#include <iostream>

int main() {
    for (const int width : {48, 176, 368}) {
        for (const auto& text : {
                 std::string("English (US)"),
                 std::string("CAPS LOCK · ") + std::string(200, 'W'),
                 std::string("Audio unavailable before sign-in")}) {
            Hyprgraphics::CTextResource resource({
                .text = text, .font = "Sans Serif", .fontSize = 8,
                .align = Hyprgraphics::CTextResource::TEXT_ALIGN_CENTER,
                .maxSize = Hyprutils::Math::Vector2D{double(width), 16.0},
                .ellipsize = true, .wrap = true});
            resource.render();
            const auto size = resource.m_asset.pixelSize;
            std::cout << width << ": " << size.x << 'x' << size.y << '\n';
            if (!resource.m_asset.cairoSurface || size.x > width || size.y > 16 || size.x <= 0 || size.y <= 0)
                return 1;
        }
    }
}
