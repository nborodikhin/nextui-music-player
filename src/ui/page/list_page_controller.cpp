#include "ui/page/list_page_controller.hpp"

#include <array>
#include <optional>
#include <variant>

#include "ui_utils.h"

using namespace input;

namespace {

constexpr std::array<ButtonRequest, 14> kRequests = {
    request::Repeat{Button::DpadUp},
    request::Repeat{Button::DpadDown},
    request::Repeat{Button::DpadLeft},
    request::Repeat{Button::DpadRight},
    request::Repeat{Button::AnalogUp},
    request::Repeat{Button::AnalogDown},
    request::Repeat{Button::AnalogLeft},
    request::Repeat{Button::AnalogRight},
    request::Repeat{Button::L1},
    request::Repeat{Button::L2},
    request::Repeat{Button::L3},
    request::Repeat{Button::R1},
    request::Repeat{Button::R2},
    request::Repeat{Button::R3},
};

/** Returns the button of a short press or a repeat. */
std::optional<Button> getPressedButton(const ButtonEvent& event) {
    if (const auto* typedEvent = std::get_if<event::ShortPress>(&event.kind)) return typedEvent->button;
    if (const auto* typedEvent = std::get_if<event::Repeat>(&event.kind)) return typedEvent->button;
    return std::nullopt;
}

/** Puts the text of `view` at rest, and starts the wait before it scrolls. */
template <class View>
void restartScrolling(UiTaskScheduler& scheduler, View& view, TaskId& start) {
    view.stopScrolling();
    view.resetScrolling();
    scheduler.cancelTask(start);
    start = scheduler.postDelayed([&view] { view.startScrolling(); }, SCROLL_START_DELAY);
}

}  // namespace

ListPageController::ListPageController(ListScreenView& view, UiTaskScheduler& scheduler,
                                       ListPageListener& listener)
    : list(view.listView), screen(&view), scheduler(scheduler), listener(listener) {}

ListPageController::ListPageController(ListDialogView& view, UiTaskScheduler& scheduler,
                                       ListPageListener& listener)
    : list(view.rows.listView), screen(nullptr), scheduler(scheduler), listener(listener) {}

std::span<const ButtonRequest> ListPageController::getButtonRequests() {
    return kRequests;
}

void ListPageController::start() {
    if (screen) screen->start();
    shownIndex = -1;
    showSelection();
}

bool ListPageController::onButtonEvent(const ButtonEvent& event) {
    const std::optional<Button> button = getPressedButton(event);
    if (!button) return false;
    const bool isRepeat = std::holds_alternative<event::Repeat>(event.kind);
    bool moved          = false;
    switch (*button) {
        case Button::DpadUp:
        case Button::AnalogUp:   moved = list.moveBackward(); break;
        case Button::DpadDown:
        case Button::AnalogDown: moved = list.moveForward(); break;
        case Button::DpadLeft:
        case Button::AnalogLeft:
        case Button::DpadRight:
        case Button::AnalogRight: {
            const bool forward = getPagingStep(*button) > 0;
            const HorizontalDirection direction = forward ? HorizontalDirection::Right : HorizontalDirection::Left;
            const int position = list.getSelectedIndex();
            if (position >= 0 && listener.onLeftRight(position, direction, isRepeat)) return true;
            moved = forward ? list.pageForward() : list.pageBackward();
            break;
        }
        default: {
            // A shoulder button pages the list, also on a row that has its own action for LEFT and RIGHT
            const int step = getPagingStep(*button);
            if (step == 0) return false;
            moved = step > 0 ? list.pageForward() : list.pageBackward();
            break;
        }
    }
    if (moved) showSelection();
    return true;
}

void ListPageController::notifyDataChanged() {
    list.notifyDataChanged();
    showSelection();
}

int ListPageController::getSelectedIndex() const {
    return list.getSelectedIndex();
}

int ListPageController::getFirstVisibleIndex() const {
    return list.getFirstVisibleIndex();
}

int ListPageController::getLastVisibleIndex() const {
    return list.getLastVisibleIndex();
}

void ListPageController::setSelectedIndex(int index, bool center) {
    list.setSelectedIndex(index, center);
    showSelection();
}

int ListPageController::getItemCount() const {
    return list.getItemCount();
}

ListItemView& ListPageController::getItemView(int index) {
    return list.getItemView(index);
}

void ListPageController::restartRowScrolling() {
    const int index = list.getSelectedIndex();
    if (index < 0) {
        scheduler.cancelTask(rowStart);
        return;
    }
    restartScrolling(scheduler, list.getItemView(index), rowStart);
}

void ListPageController::showSelection() {
    const int index      = list.getSelectedIndex();
    const long id        = index >= 0 ? list.getItemId(index) : 0;
    if (index == shownIndex && id == shownId) return;
    const bool sameItem = shownIndex >= 0 && index >= 0 && id == shownId;
    shownIndex          = index;
    shownId             = id;
    // The row keeps its scroll when only its position changes
    if (!sameItem) restartRowScrolling();
    listener.onSelectionChanged(index);
}
