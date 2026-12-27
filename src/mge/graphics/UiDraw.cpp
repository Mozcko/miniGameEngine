#include <mge/graphics/UiDraw.h>

#include <algorithm>

namespace mge {

    void drawUi(Renderer2D& renderer, const ui::DrawList& list, const std::vector<UiFont>& fonts) {
        for (const ui::DrawCommand& cmd : list) {
            switch (cmd.kind) {
            case ui::DrawCommand::Kind::Rect: renderer.rect(cmd.rect.pos, cmd.rect.size, cmd.color); break;
            case ui::DrawCommand::Kind::RectOutline:
                renderer.rectOutline(cmd.rect.pos, cmd.rect.size, cmd.color, cmd.thickness);
                break;
            case ui::DrawCommand::Kind::Circle:
                renderer.circle(cmd.rect.center(), std::min(cmd.rect.size.x, cmd.rect.size.y) * 0.5f,
                                cmd.color);
                break;
            case ui::DrawCommand::Kind::Triangle: {
                const glm::vec2 half = cmd.rect.size * 0.5f, middle = cmd.rect.center();
                const glm::vec2 way = cmd.uvMin, side(-way.y, way.x);
                const glm::vec2 corners[] = {middle + way * half, middle + (side - way) * half,
                                             middle - (side + way) * half};
                renderer.polygon(corners, 3, cmd.color);
                break;
            }
            case ui::DrawCommand::Kind::Text: {
                const GpuFont* gpu = &renderer.builtinFont();
                for (const UiFont& f : fonts)
                    if (f.font == cmd.font && f.gpu) gpu = f.gpu;
                renderer.text(*gpu, cmd.rect.pos, cmd.text, cmd.color, cmd.scale, cmd.effects);
                break;
            }
            case ui::DrawCommand::Kind::Image:
                renderer.image(static_cast<const Texture2D*>(cmd.texture), cmd.rect.pos, cmd.rect.size,
                               cmd.uvMin, cmd.uvMax, cmd.color);
                break;
            case ui::DrawCommand::Kind::PushClip: renderer.pushClip({cmd.rect.pos, cmd.rect.size}); break;
            case ui::DrawCommand::Kind::PopClip: renderer.popClip(); break;
            }
        }
    }

} // namespace mge
