/**
 * @file KnobController.cpp
 * @brief Implementation of virtual rotary-knob interaction logic.
 * @ingroup vso_client_front_panel_sim
 */

/* ========================================================================== */
/* Application Includes                                                       */
/* ========================================================================== */
#include <vso/client_front_panel_sim/KnobController.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <algorithm>
#include <cstdlib>

namespace vso::client_front_panel_sim
{

/* ========================================================================== */
/* Public Function Implementations                                            */
/* ========================================================================== */

bool hitKnob(const KnobWidget &knob, int mx, int my)
{
    const int dx = mx - knob.cx;
    const int dy = my - knob.cy;
    const int r  = knob.radius + kKnobHitPadding;
    return ((dx * dx) + (dy * dy)) <= (r * r);
}

FrontPanelInputController::FrontPanelInputController()
    : m_knob1{
          .id        = 1U,
          .cx        = 185,
          .cy        = 586,
          .radius    = 42,
          .pTitle    = "K1: NAV",
          .pSubtitle = "W/S TURN  TAB: MODE  L: SLEEP",
      },
      m_knob2{
          .id        = 2U,
          .cx        = 515,
          .cy        = 586,
          .radius    = 42,
          .pTitle    = "K2: VOL",
          .pSubtitle = "A/D TURN  M/CLICK: MUTE",
      }
{
}

FrontPanelInputController::FrontPanelInputController(KnobWidget k1,
                                                     KnobWidget k2)
    : m_knob1(k1), m_knob2(k2)
{
}

std::vector<PanelCommand> FrontPanelInputController::tick(uint32_t nowMs)
{
    std::vector<PanelCommand> out;
    if (m_bK1TimedHold && static_cast<int32_t>(nowMs - m_k1ReleaseAtMs) >= 0)
    {
        m_bK1TimedHold   = false;
        m_knob1.bPressed = false;
        out.push_back(PanelCommand{
            .kind  = PanelCommand::Kind::Button,
            .id    = m_knob1.id,
            .value = 0,
        });
    }
    return out;
}

std::vector<PanelCommand>
FrontPanelInputController::rotateEncoder(uint8_t encId, int8_t detents)
{
    std::vector<PanelCommand> out;
    if (detents == 0)
    {
        return out;
    }
    KnobWidget *pKnob = findKnob(encId);
    if (pKnob == nullptr)
    {
        return out;
    }
    pKnob->angleRad += static_cast<float>(detents) * kRadiansPerDetent;
    out.push_back(PanelCommand{
        .kind  = PanelCommand::Kind::Encoder,
        .id    = pKnob->id,
        .value = detents,
    });
    return out;
}

std::vector<PanelCommand> FrontPanelInputController::setButton(uint8_t btnId,
                                                               bool    bPressed)
{
    std::vector<PanelCommand> out;
    KnobWidget               *pKnob = findKnob(btnId);
    if (pKnob == nullptr)
    {
        return out;
    }
    if (btnId == m_knob1.id && !bPressed)
    {
        m_bK1TimedHold = false;
    }
    pKnob->bPressed = bPressed;
    out.push_back(PanelCommand{
        .kind  = PanelCommand::Kind::Button,
        .id    = pKnob->id,
        .value = static_cast<int8_t>(bPressed ? 1 : 0),
    });
    return out;
}

std::vector<PanelCommand>
FrontPanelInputController::triggerK1LongPress(uint32_t nowMs, uint32_t holdMs)
{
    m_knob1.bPressed = true;
    m_bK1TimedHold   = true;
    m_k1ReleaseAtMs  = nowMs + holdMs;
    return {
        PanelCommand{
            .kind  = PanelCommand::Kind::Button,
            .id    = m_knob1.id,
            .value = 1,
        },
    };
}

std::vector<PanelCommand>
FrontPanelInputController::onMouseWheel(int mx, int my, int wheelY)
{
    int8_t step = 0;
    if (wheelY > 0)
    {
        step = 1;
    }
    else if (wheelY < 0)
    {
        step = -1;
    }
    if (step == 0)
    {
        return {};
    }
    if (hitKnob(m_knob1, mx, my))
    {
        return rotateEncoder(m_knob1.id, static_cast<int8_t>(-step));
    }
    if (hitKnob(m_knob2, mx, my))
    {
        return rotateEncoder(m_knob2.id, step);
    }
    return {};
}

std::vector<PanelCommand>
FrontPanelInputController::onMouseDown(int mx, int my, bool bLeftButton,
                                       bool bRightButton, uint32_t nowMs)
{
    if (bLeftButton)
    {
        if (hitKnob(m_knob1, mx, my))
        {
            m_knob1.bPressed  = true;
            m_knob1.bDragging = true;
            m_knob1.dragLastY = my;
            m_knob1.dragAccum = 0;
            return {
                PanelCommand{
                    .kind  = PanelCommand::Kind::Button,
                    .id    = m_knob1.id,
                    .value = 1,
                },
            };
        }
        if (hitKnob(m_knob2, mx, my))
        {
            m_knob2.bPressed  = true;
            m_knob2.bDragging = true;
            m_knob2.dragLastY = my;
            m_knob2.dragAccum = 0;
            return {
                PanelCommand{
                    .kind  = PanelCommand::Kind::Button,
                    .id    = m_knob2.id,
                    .value = 1,
                },
            };
        }
    }
    else if (bRightButton && hitKnob(m_knob1, mx, my))
    {
        return triggerK1LongPress(nowMs);
    }
    return {};
}

std::vector<PanelCommand> FrontPanelInputController::onMouseMove(int my)
{
    std::vector<PanelCommand> out;
    handleDrag(m_knob1, my, 1, out);
    handleDrag(m_knob2, my, -1, out);
    return out;
}

std::vector<PanelCommand> FrontPanelInputController::onMouseUp(bool bLeftButton)
{
    std::vector<PanelCommand> out;
    if (!bLeftButton)
    {
        return out;
    }

    if (m_knob1.bPressed && !m_bK1TimedHold)
    {
        m_knob1.bPressed = false;
        out.push_back(PanelCommand{
            .kind  = PanelCommand::Kind::Button,
            .id    = m_knob1.id,
            .value = 0,
        });
    }
    m_knob1.bDragging = false;

    if (m_knob2.bPressed)
    {
        m_knob2.bPressed = false;
        out.push_back(PanelCommand{
            .kind  = PanelCommand::Kind::Button,
            .id    = m_knob2.id,
            .value = 0,
        });
    }
    m_knob2.bDragging = false;

    return out;
}

/* ========================================================================== */
/* Private Function Implementations                                           */
/* ========================================================================== */

KnobWidget *FrontPanelInputController::findKnob(uint8_t id)
{
    if (id == m_knob1.id)
    {
        return &m_knob1;
    }
    if (id == m_knob2.id)
    {
        return &m_knob2;
    }
    return nullptr;
}

void FrontPanelInputController::handleDrag(KnobWidget &knob, int my, int sign,
                                           std::vector<PanelCommand> &out)
{
    if (!knob.bDragging)
    {
        return;
    }
    const int dy    = my - knob.dragLastY;
    knob.dragLastY  = my;
    knob.dragAccum += dy;

    if (std::abs(knob.dragAccum) >= kPixelsPerDetent)
    {
        if (knob.bPressed)
        {
            knob.bPressed = false;
            out.push_back(PanelCommand{
                .kind  = PanelCommand::Kind::Button,
                .id    = knob.id,
                .value = 0,
            });
        }
        const int rawDetents  = (knob.dragAccum / kPixelsPerDetent) * sign;
        knob.dragAccum       %= kPixelsPerDetent;
        const auto clamped =
            static_cast<int8_t>(std::clamp(rawDetents, -127, 127));
        if (clamped != 0)
        {
            knob.angleRad += static_cast<float>(clamped) * kRadiansPerDetent;
            out.push_back(PanelCommand{
                .kind  = PanelCommand::Kind::Encoder,
                .id    = knob.id,
                .value = clamped,
            });
        }
    }
}

} // namespace vso::client_front_panel_sim
