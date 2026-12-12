/**
 * @file InteractiveRunner.cpp
 * @brief Implementation of `vmxdeck::server_test_client::runInteractive()`
 *        rendering live `vmxdeck::server_test_client::ClientSnapshot` state.
 */

/* ==== Application Includes ================================================ */
#include "InteractiveRunner.h"

#include "InteractiveInput.h"
#include "InteractiveState.h"
#include "InteractiveView.h"
#include "MixerRows.h"

/* ==== Library Includes ==================================================== */
#include <ftxui/component/component.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/component/screen_interactive.hpp>

/* ==== Standard Library Includes =========================================== */
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <utility>

namespace vmxdeck::server_test_client
{

/* ==== Public Function Implementations ===================================== */

int
runInteractive
(
    ClientModel &model,
    const std::shared_ptr<vmxdeck::server_transport::TcpClientTransport>
        &pTcpTransport
)
{
    auto screen = ftxui::ScreenInteractive::Fullscreen();
    screen.ForceHandleCtrlC(false);

    std::atomic<bool> bUiAlive{false};
    const auto        notifyUi = [&screen, &bUiAlive]
    {
        if (bUiAlive.load(std::memory_order_acquire))
        {
            screen.PostEvent(ftxui::Event::Custom);
        }
    };

    ClientCallbacks cbs;
    cbs.onStateChanged = [notifyUi](ClientState)
    {
        notifyUi();
    };
    cbs.onModelUpdated = [notifyUi]
    {
        notifyUi();
    };
    cbs.onSnapshotComplete = [notifyUi](uint32_t, size_t, size_t)
    {
        notifyUi();
    };
    cbs.onProtocolEvent = [notifyUi](const ProtocolEvent &)
    {
        notifyUi();
    };
    model.setCallbacks(std::move(cbs));

    InteractiveState ui;

    const auto requestExit = [&]
    {
        bUiAlive.store(false, std::memory_order_release);
        model.setCallbacks({});
        screen.Exit();
    };

    const auto root = ftxui::Renderer(
        [&]
        {
            if (!ui.bModelStarted)
            {
                ui.bModelStarted = true;
                bUiAlive.store(true, std::memory_order_release);
                if (!model.start())
                {
                    ui.bStartFailed = true;
                    requestExit();
                }
            }

            ClientSnapshot snap = model.snapshot();
            if (ui.bLogFrozen)
            {
                snap.recentEvents = ui.frozenEvents;
            }
            const auto rows = buildMixerRows(snap);
            ui.selectedIndex =
                resolveSelection(rows, ui.selection, ui.selectedIndex);

            return ftxui::vbox(
                {
                    renderHeader(snap, ui.bManuallyDisconnected),
                    renderMixerPanel(snap, rows, ui.selectedIndex),
                    renderProtocolLogPanel(snap, ui.bLogFrozen),
                    renderFooter(ui.statusMessage, pTcpTransport != nullptr),
                }
            );
        }
    );

    const auto app = ftxui::CatchEvent(
        root,
        [&](const ftxui::Event &event)
        {
            if (event == ftxui::Event::Custom)
            {
                return true;
            }

            if ((event == ftxui::Event::Character('q')) ||
                (event == ftxui::Event::Character('Q')) ||
                (event == ftxui::Event::Escape) ||
                (event == ftxui::Event::CtrlC))
            {
                requestExit();
                return true;
            }

            if (handleNavigationEvent(event, model, ui))
            {
                return true;
            }

            return handleCommandEvent(event, model, pTcpTransport, ui);
        }
    );

    screen.Loop(app);

    bUiAlive.store(false, std::memory_order_release);
    model.setCallbacks({});
    model.stop();
    return ui.bStartFailed ? EXIT_FAILURE : EXIT_SUCCESS;
}

} // namespace vmxdeck::server_test_client
