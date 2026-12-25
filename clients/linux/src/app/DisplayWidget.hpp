// Copyright 2026 Robert Smallshire <robert@smallshire.org.uk>
//
// This file is part of Beebium.
//
// Beebium is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version. Beebium is distributed in the hope that it will
// be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
// FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
// You should have received a copy of the GNU General Public License along with Beebium.
// If not, see <https://www.gnu.org/licenses/>.

#ifndef BEEBIUM_LINUX_APP_DISPLAY_WIDGET_HPP
#define BEEBIUM_LINUX_APP_DISPLAY_WIDGET_HPP

#include "app/HostLockState.hpp"
#include "app/KeyboardInput.hpp"
#include "app/PointerController.hpp"
#include "app/ShortcutInhibition.hpp"
#include "connection/FrameMailbox.hpp"
#include "display/DisplayRenderer.hpp"
#include "display/PictureMapping.hpp"
#include "metrics/IntervalStats.hpp"

#include <QRhiWidget>

#include <chrono>
#include <memory>
#include <optional>

namespace beebium::linux_client {

class SelectionCoordinator;
class SelectionInput;

// The emulator display: a QRhiWidget drawing frames from the mailbox with
// DisplayRenderer. It repaints when a frame arrives (frame_ready), on resize
// and on exposure, never from a timer or a vsync callback, so a sleeping
// display cannot stall it (client specification 6.1, 4.4).
class DisplayWidget : public QRhiWidget {
    Q_OBJECT

public:
    explicit DisplayWidget(FrameMailbox& mailbox, QWidget* parent = nullptr);
    ~DisplayWidget() override;

    // Time from a frame's arrival to the render that drew it, and between
    // renders that drew a new frame.
    IntervalRecorder& receive_to_render() { return receive_to_render_; }
    IntervalRecorder& render_intervals() { return render_intervals_; }

    // The host's Caps Lock as this window's platform reads it (7.3).
    std::optional<bool> host_caps_lock() const { return host_locks_->caps_lock(); }

    // Key events typed into the display go to the machine through this.
    KeyboardInput& keyboard() { return keyboard_; }

    // This window's video settings (6.3, 6.6); a change repaints, even with
    // the machine paused.
    void set_video_settings(const VideoSettings& settings);
    const VideoSettings& video_settings() const { return renderer_.video_settings(); }
    // The device QRhi is drawing with, once initialised.
    QString graphics_description() const { return graphics_description_; }

    // Screen text selection (6.5): the mouse and the qualifier keys go to
    // this coordinator's selection before the machine. The window owns it
    // and detaches it before it goes.
    void attach_selection(SelectionCoordinator* coordinator);
    // Edit > Select Screen Text (#343): a plain drag selects and no key or
    // mouse button is the machine's. Kept across a new selection
    // coordinator; text_mode_ended says Escape ended it.
    void set_text_mode(bool on);
    bool text_mode() const { return text_mode_; }
    // What a selection lays its geometry out by: the frame showing now, and
    // this widget's size and settings.
    std::optional<ScreenContent> live_content() const;
    ScreenPresentation presentation() const;
    // The machine's pointing devices (15): the mouse goes to this after the
    // selection has had its pick. The window owns it and detaches it before
    // it goes.
    void attach_pointer(PointerController* pointer) { pointer_ = pointer; }
    // Whether the machine has a pointing device to give the mouse to.
    bool takes_mouse() const { return pointer_ && pointer_->attached(); }
    // While frozen the stream's frames wait unshown, so the picture holds
    // still; a still may be shown in the meantime, and resuming draws the
    // stream's latest frame.
    void freeze();
    void show_still(const DecodedFrame& still);
    void resume();
    bool frozen() const { return frozen_; }

public Q_SLOTS:
    // A new frame is waiting in the mailbox. Call on the GUI thread (queue it
    // there from the reader thread).
    void frame_ready();

    // Where keys go now (7.1): to the machine only while this display has
    // focus and a machine is attached.
    KeysGoTo keys_go_to() const;
    // Call after attaching or detaching the keyboard, to refresh the above.
    void keyboard_changed();

    // Whether the desktop's shortcuts are held back from the machine (#377),
    // as last settled: not the moments between an Alt or Meta press and its
    // release, nor a request the compositor has answered before.
    InhibitionState shortcut_inhibition() const { return shown_inhibition_; }

Q_SIGNALS:
    void graphics_ready(const QString& description, bool software_renderer);
    void keys_go_to_changed(beebium::linux_client::KeysGoTo destination);
    void shortcut_inhibition_changed(beebium::linux_client::InhibitionState state);
    void text_mode_ended();

protected:
    void initialize(QRhiCommandBuffer* command_buffer) override;
    void render(QRhiCommandBuffer* command_buffer) override;
    void releaseResources() override;

    bool event(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    // Tab and Shift+Tab belong to the machine, not to widget focus.
    bool focusNextPrevChild(bool next) override;
    void changeEvent(QEvent* event) override;

private:
    // Give the machine a mouse event, or tell it that this one was not its
    // own; true when the event goes no further.
    bool report_mouse(const QMouseEvent& event, bool selections);
    // Give the inhibition what holds now: focus, activation, liveness, and
    // Alt or Meta down.
    void update_shortcut_inhibition();
    void note_inhibition(InhibitionState state);

    FrameMailbox& mailbox_;
    DisplayRenderer renderer_;
    KeyboardInput keyboard_;
    KeysGoTo published_keys_go_to_ = KeysGoTo::application;
    std::unique_ptr<HostLockState> host_locks_;
    std::unique_ptr<ShortcutInhibition> shortcut_inhibition_;
    InhibitionState shown_inhibition_ = InhibitionState::not_wayland;
    bool inhibition_answered_ = false;
    QRhi* initialised_for_ = nullptr;
    QString graphics_description_;
    IntervalRecorder receive_to_render_;
    IntervalRecorder render_intervals_;
    std::optional<std::chrono::steady_clock::time_point> previous_new_frame_render_;
    SelectionCoordinator* selection_ = nullptr;
    std::unique_ptr<SelectionInput> selection_input_;
    PointerController* pointer_ = nullptr;
    bool frozen_ = false;
    bool text_mode_ = false;
};

// A one-line description of the device a QRhi drives, and whether it is a
// software rasteriser (llvmpipe) rather than a GPU.
QString describe_rhi(QRhi* rhi, bool* software_renderer);

}  // namespace beebium::linux_client

#endif  // BEEBIUM_LINUX_APP_DISPLAY_WIDGET_HPP
