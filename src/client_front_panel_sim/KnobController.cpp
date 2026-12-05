/**
 * @file KnobController.cpp
 * @brief Implementation of virtual rotary-knob interaction logic.
 * @ingroup vso_client_front_panel_sim
 */

#include <vso/client_front_panel_sim/KnobController.h>

#include <algorithm>
#include <cstdlib>

namespace vso::client_front_panel_sim
{

bool hitKnob(const KnobWidget &knob, int mx, int my)
{
    const int dx = mx - knob.cx;
    const int dy = my - knob.cy;
    const int r  = knob.radius + kKnobHitPadding;
    return (dx * dx + dy * dy) <= (r * r);
}

FrontPanelInputController::FrontPanelInputController()
    : knob1_{ 1u, 185, 586, 42, "K1: NAV", "W/S TURN  M/CLICK: MUTE" }
    , knob2_{ 2u, 515, 586, 42, "K2: VOL", "A/D TURN  TAB: MODE  L: SLEEP" }
{
}

FrontPanelInputController::FrontPanelInputController(KnobWidget k1, KnobWidget k2)
    : knob1_(k1)
    , knob2_(k2)
{
}

KnobWidget *FrontPanelInputController::findKnob(uint8_t id)
{
    if (id == knob1_.id)
    {
        return &knob1_;
    }
    if (id == knob2_.id)
    {
        return &knob2_;
    }
    return nullptr;
}

std::vector<PanelCommand> FrontPanelInputController::tick(uint32_t now_ms)
{
    std::vector<PanelCommand> out;
    if (k2_timed_hold_ && static_cast<int32_t>(now_ms - k2_release_at_ms_) >= 0)
    {
        k2_timed_hold_ = false;
        knob2_.pressed = false;
        out.push_back(PanelCommand{ PanelCommand::Kind::Button, knob2_.id, 0 });
    }
    return out;
}

std::vector<PanelCommand> FrontPanelInputController::rotateEncoder(uint8_t enc_id, int8_t detents)
{
    std::vector<PanelCommand> out;
    if (detents == 0)
    {
        return out;
    }
    KnobWidget *knob = findKnob(enc_id);
    if (knob == nullptr)
    {
        return out;
    }
    knob->angle_rad += static_cast<float>(detents) * kRadiansPerDetent;
    out.push_back(PanelCommand{ PanelCommand::Kind::Encoder, knob->id, detents });
    return out;
}

std::vector<PanelCommand> FrontPanelInputController::setButton(uint8_t btn_id, bool pressed)
{
    std::vector<PanelCommand> out;
    KnobWidget *knob = findKnob(btn_id);
    if (knob == nullptr)
    {
        return out;
    }
    if (btn_id == knob2_.id && !pressed)
    {
        k2_timed_hold_ = false;
    }
    knob->pressed = pressed;
    out.push_back(PanelCommand{ PanelCommand::Kind::Button, knob->id, static_cast<int8_t>(pressed ? 1 : 0) });
    return out;
}

std::vector<PanelCommand> FrontPanelInputController::triggerK2LongPress(uint32_t now_ms, uint32_t hold_ms)
{
    knob2_.pressed    = true;
    k2_timed_hold_    = true;
    k2_release_at_ms_ = now_ms + hold_ms;
    return { PanelCommand{ PanelCommand::Kind::Button, knob2_.id, 1 } };
}

std::vector<PanelCommand> FrontPanelInputController::onMouseWheel(int mx, int my, int wheel_y)
{
    const int8_t step = (wheel_y > 0) ? 1 : ((wheel_y < 0) ? -1 : 0);
    if (step == 0)
    {
        return {};
    }
    if (hitKnob(knob1_, mx, my))
    {
        return rotateEncoder(knob1_.id, static_cast<int8_t>(-step));
    }
    if (hitKnob(knob2_, mx, my))
    {
        return rotateEncoder(knob2_.id, step);
    }
    return {};
}

std::vector<PanelCommand> FrontPanelInputController::onMouseDown(
    int      mx,
    int      my,
    bool     left_button,
    bool     right_button,
    uint32_t now_ms)
{
    if (left_button)
    {
        if (hitKnob(knob1_, mx, my))
        {
            knob1_.pressed     = true;
            knob1_.dragging    = true;
            knob1_.drag_last_y = my;
            knob1_.drag_accum  = 0;
            return { PanelCommand{ PanelCommand::Kind::Button, knob1_.id, 1 } };
        }
        if (hitKnob(knob2_, mx, my))
        {
            knob2_.pressed     = true;
            knob2_.dragging    = true;
            knob2_.drag_last_y = my;
            knob2_.drag_accum  = 0;
            return { PanelCommand{ PanelCommand::Kind::Button, knob2_.id, 1 } };
        }
    }
    else if (right_button && hitKnob(knob2_, mx, my))
    {
        return triggerK2LongPress(now_ms);
    }
    return {};
}

void FrontPanelInputController::handleDrag(
    KnobWidget                &knob,
    int                        my,
    int                        sign,
    std::vector<PanelCommand> &out)
{
    if (!knob.dragging)
    {
        return;
    }
    const int dy    = my - knob.drag_last_y;
    knob.drag_last_y = my;
    knob.drag_accum += dy;

    if (std::abs(knob.drag_accum) >= kPixelsPerDetent)
    {
        if (knob.pressed)
        {
            knob.pressed = false;
            out.push_back(PanelCommand{ PanelCommand::Kind::Button, knob.id, 0 });
        }
        const int raw_detents = (knob.drag_accum / kPixelsPerDetent) * sign;
        knob.drag_accum %= kPixelsPerDetent;
        const int8_t clamped = static_cast<int8_t>(std::clamp(raw_detents, -127, 127));
        if (clamped != 0)
        {
            knob.angle_rad += static_cast<float>(clamped) * kRadiansPerDetent;
            out.push_back(PanelCommand{ PanelCommand::Kind::Encoder, knob.id, clamped });
        }
    }
}

std::vector<PanelCommand> FrontPanelInputController::onMouseMove(int my)
{
    std::vector<PanelCommand> out;
    handleDrag(knob1_, my, 1, out);
    handleDrag(knob2_, my, -1, out);
    return out;
}

std::vector<PanelCommand> FrontPanelInputController::onMouseUp(bool left_button)
{
    std::vector<PanelCommand> out;
    if (!left_button)
    {
        return out;
    }

    if (knob1_.pressed)
    {
        knob1_.pressed = false;
        out.push_back(PanelCommand{ PanelCommand::Kind::Button, knob1_.id, 0 });
    }
    knob1_.dragging = false;

    if (knob2_.pressed && !k2_timed_hold_)
    {
        knob2_.pressed = false;
        out.push_back(PanelCommand{ PanelCommand::Kind::Button, knob2_.id, 0 });
    }
    knob2_.dragging = false;

    return out;
}

} // namespace vso::client_front_panel_sim
