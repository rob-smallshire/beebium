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

#include "app/StorageSidebar.hpp"
#include "app/Tones.hpp"

#include "app/CassetteDeckRow.hpp"
#include "app/ClientSettings.hpp"
#include "app/DialogLocations.hpp"
#include "app/ElidedLabel.hpp"
#include "app/ErrorPresentation.hpp"
#include "app/FileReveal.hpp"
#include "app/SessionCassette.hpp"
#include "app/SessionIndicators.hpp"
#include "app/SessionPeripherals.hpp"
#include "servers/CoreCli.hpp"
#include "servers/ServerLocator.hpp"

#include "disc.pb.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <memory>

namespace beebium::linux_client {

QString disc_error_marker(int kind) {
    switch (kind) {
    case beebium::DISC_ERROR_KIND_CANNOT_OPEN: return QObject::tr("Cannot open");
    case beebium::DISC_ERROR_KIND_EMPTY: return QObject::tr("Empty disc image");
    case beebium::DISC_ERROR_KIND_READ_ERROR: return QObject::tr("Read error");
    case beebium::DISC_ERROR_KIND_UNRECOGNISED: return QObject::tr("Unrecognised format");
    case beebium::DISC_ERROR_KIND_LOAD_FAILED: return QObject::tr("Couldn't load disc");
    case beebium::DISC_ERROR_KIND_NO_CONTROLLER: return QObject::tr("No disc controller");
    case beebium::DISC_ERROR_KIND_INVALID_DRIVE: return QObject::tr("Invalid drive");
    case beebium::DISC_ERROR_KIND_DRIVE_OCCUPIED: return QObject::tr("Drive occupied");
    case beebium::DISC_ERROR_KIND_UNKNOWN_LIBRARY_DISC: return QObject::tr("Not in library");
    case beebium::DISC_ERROR_KIND_LIBRARY_DISC_IN_OTHER_DRIVE:
        return QObject::tr("Already in other drive");
    case beebium::DISC_ERROR_KIND_NO_DISC: return QObject::tr("No disc");
    case beebium::DISC_ERROR_KIND_NOT_BORROWED: return QObject::tr("Not a library disc");
    case beebium::DISC_ERROR_KIND_READ_ONLY_ITEM: return QObject::tr("Read-only");
    case beebium::DISC_ERROR_KIND_DESTINATION_EXISTS: return QObject::tr("File exists");
    case beebium::DISC_ERROR_KIND_WRONG_EXTENSION: return QObject::tr("Wrong extension");
    case beebium::DISC_ERROR_KIND_WRITE_FAILED: return QObject::tr("Couldn't write disc");
    default: return {};
    }
}

QString create_disc_error_marker(int kind) {
    switch (kind) {
    case beebium::CREATE_DISC_ERROR_KIND_UNKNOWN_LABEL: return QObject::tr("Unknown template");
    case beebium::CREATE_DISC_ERROR_KIND_DESTINATION_EXISTS: return QObject::tr("File exists");
    case beebium::CREATE_DISC_ERROR_KIND_WRITE_FAILED: return QObject::tr("Couldn't write disc");
    case beebium::CREATE_DISC_ERROR_KIND_WRONG_EXTENSION: return QObject::tr("Wrong extension");
    default: return {};
    }
}

QString create_disc_error_sentence(int kind) {
    switch (kind) {
    case beebium::CREATE_DISC_ERROR_KIND_UNKNOWN_LABEL:
        return QObject::tr("That blank disc template is not available.");
    case beebium::CREATE_DISC_ERROR_KIND_DESTINATION_EXISTS:
        return QObject::tr("A file already exists there.");
    case beebium::CREATE_DISC_ERROR_KIND_WRITE_FAILED:
        return QObject::tr("The disc image could not be written.");
    case beebium::CREATE_DISC_ERROR_KIND_WRONG_EXTENSION:
        return QObject::tr("That name has the wrong file extension for this disc.");
    default:
        return QObject::tr("The disc image could not be created.");
    }
}

QStringList recent_disc_labels(const QStringList& paths) {
    QStringList labels;
    for (const QString& path : paths) {
        const QString name = QFileInfo(path).fileName();
        int same = 0;
        for (const QString& other : paths) {
            if (QFileInfo(other).fileName() == name) {
                ++same;
            }
        }
        labels << (same > 1 ? QStringLiteral("%1 (%2)").arg(name, QFileInfo(path).dir().dirName())
                            : name);
    }
    return labels;
}

namespace {

QPixmap motor_dot() {
    QPixmap pixmap(10, 10);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0x2e, 0xb8, 0x4d));
    painter.drawEllipse(1, 1, 8, 8);
    return pixmap;
}

}  // namespace

DriveRow::DriveRow(SessionDiscs& discs, int number, ClientSettings* settings, Shares shares,
                   Extensions extensions, QWidget* parent)
    : QWidget(parent), discs_(discs), number_(number), settings_(settings),
      shares_(std::move(shares)), extensions_(std::move(extensions)) {
    setObjectName(QStringLiteral("drive%1").arg(number));
    setAcceptDrops(true);
    setAutoFillBackground(true);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 8, 12, 8);
    layout->setSpacing(4);

    auto* header = new QHBoxLayout;
    title_ = new QLabel(tr("Floppy Disc Drive %1").arg(number), this);
    QFont bold = title_->font();
    bold.setBold(true);
    title_->setFont(bold);
    activity_ = new QLabel(this);
    activity_->setPixmap(motor_dot());
    activity_->setToolTip(tr("Disc activity"));
    activity_->hide();
    header->addWidget(title_);
    header->addWidget(activity_);
    header->addStretch(1);
    layout->addLayout(header);

    // The one content line: the state, or instead of it a message (9.6),
    // never both, so the sidebar does not jump.
    // Not selectable text: a right-click on the name brings the row's own
    // menu, Copy Path among it.
    // No line of text widens the row past the sidebar: a long one ends in an
    // ellipsis at the sidebar's edge, the whole of it in the tooltip.
    state_ = new ElidedLabel(this);
    state_->setTextInteractionFlags(Qt::NoTextInteraction);
    // A borrowed disc's title carries a small Library badge where a file's
    // name has its path, so the two are told apart at a glance.
    badge_ = new QLabel(tr("Library"), this);
    badge_->setObjectName(QStringLiteral("libraryBadge"));
    badge_->setToolTip(tr("Borrowed from the library"));
    QFont small = badge_->font();
    small.setPointSizeF(small.pointSizeF() * 0.8);
    badge_->setFont(small);
    make_secondary(badge_);
    badge_->setStyleSheet(QStringLiteral("QLabel#libraryBadge { border: 1px solid %1; border-radius: 6px; "
                                         "padding: 0px 4px; }")
                              .arg(outline(palette()).name()));
    badge_->hide();
    detail_line_ = new ElidedLabel(this);
    make_secondary(detail_line_);
    auto* state_line = new QHBoxLayout;
    state_line->setContentsMargins(0, 0, 0, 0);
    state_line->setSpacing(6);
    state_line->addWidget(state_, 1);
    state_line->addWidget(badge_, 0, Qt::AlignVCenter);
    layout->addLayout(state_line);
    layout->addWidget(detail_line_);
    // While the image cannot be written: the server's sentence, whole and
    // wrapped, under a warning sign. A condition of the drive, like
    // write-protect, so there is nothing to dismiss; it goes when the
    // server has written every change (#375).
    write_failure_line_ = new QWidget(this);
    write_failure_line_->setObjectName(QStringLiteral("writeFailure"));
    auto* failure_layout = new QHBoxLayout(write_failure_line_);
    failure_layout->setContentsMargins(0, 0, 0, 0);
    auto* failure_sign = new QLabel(write_failure_line_);
    failure_sign->setPixmap(style()->standardIcon(QStyle::SP_MessageBoxWarning).pixmap(14, 14));
    failure_sign->setAlignment(Qt::AlignTop);
    write_failure_label_ = new QLabel(write_failure_line_);
    write_failure_label_->setWordWrap(true);
    failure_layout->addWidget(failure_sign, 0, Qt::AlignTop);
    failure_layout->addWidget(write_failure_label_, 1);
    layout->addWidget(write_failure_line_);
    write_failure_line_->hide();
    message_line_ = new QWidget(this);
    auto* message_layout = new QHBoxLayout(message_line_);
    message_layout->setContentsMargins(0, 0, 0, 0);
    auto* warning = new QLabel(message_line_);
    warning->setPixmap(style()->standardIcon(QStyle::SP_MessageBoxWarning).pixmap(14, 14));
    // The marker gives way, with an ellipsis, before Details and the cross do.
    message_marker_ = new ElidedLabel(message_line_);
    details_ = new QPushButton(tr("Details..."), message_line_);
    details_->setFlat(true);
    // A cross at the end of the line, as the macOS client's, the explicit
    // way to clear a failure (9.6).
    dismiss_ = new QToolButton(message_line_);
    dismiss_->setIcon(QIcon::fromTheme(QStringLiteral("window-close"),
                                       style()->standardIcon(QStyle::SP_TitleBarCloseButton)));
    dismiss_->setAutoRaise(true);
    dismiss_->setToolTip(tr("Dismiss this error"));
    for (QWidget* widget : {static_cast<QWidget*>(details_), static_cast<QWidget*>(dismiss_)}) {
        widget->setFocusPolicy(Qt::NoFocus);
    }
    message_layout->addWidget(warning);
    message_layout->addWidget(message_marker_, 1);
    message_layout->addWidget(details_);
    message_layout->addWidget(dismiss_);
    layout->addWidget(message_line_);
    message_line_->hide();

    auto* actions = new QHBoxLayout;
    // Browse and Eject as bare icons, as the macOS client's: a folder whose
    // click browses, with a small arrow beside it for the menu (Recent, New
    // Blank Disc, Library), and an eject glyph. Flat until the pointer is
    // over them.
    browse_ = new QToolButton(this);
    browse_->setObjectName(QStringLiteral("browse"));
    browse_->setText(tr("Browse..."));
    browse_->setToolTip(tr("Choose a disc image to insert; the arrow offers recent, blank and "
                           "library discs"));
    browse_->setIcon(QIcon::fromTheme(QStringLiteral("folder"),
                                      style()->standardIcon(QStyle::SP_DirIcon)));
    browse_->setPopupMode(QToolButton::MenuButtonPopup);
    menu_ = new QMenu(browse_);
    browse_->setMenu(menu_);
    eject_ = new QToolButton(this);
    eject_->setObjectName(QStringLiteral("eject"));
    eject_->setText(tr("Eject"));
    eject_->setToolTip(tr("Eject disc"));
    eject_->setIcon(QIcon::fromTheme(QStringLiteral("media-eject"),
                                     style()->standardIcon(QStyle::SP_ArrowUp)));
    for (QToolButton* button : {browse_, eject_}) {
        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        button->setAutoRaise(true);
        button->setIconSize(QSize(20, 20));
    }
    cancel_ = new QPushButton(tr("Cancel"), this);
    cancel_->setToolTip(tr("Stop ejecting and keep the disc in the drive"));
    force_ = new QPushButton(tr("Force Eject"), this);
    force_->setToolTip(tr("Remove the disc now, without waiting for the drive to stop"));
    for (QWidget* widget : {static_cast<QWidget*>(browse_), static_cast<QWidget*>(eject_),
                            static_cast<QWidget*>(cancel_),
                            static_cast<QWidget*>(force_)}) {
        widget->setFocusPolicy(Qt::NoFocus);  // the keys stay the machine's
    }
    actions->addWidget(browse_);
    actions->addStretch(1);
    actions->addWidget(cancel_);
    actions->addWidget(force_);
    actions->addWidget(eject_);
    layout->addLayout(actions);

    connect(browse_, &QToolButton::clicked, this, &DriveRow::browse);
    connect(menu_, &QMenu::aboutToShow, this, &DriveRow::rebuild_menu);
    connect(eject_, &QToolButton::clicked, this, [this] { discs_.eject(number_, false); });
    connect(cancel_, &QPushButton::clicked, this, [this] { discs_.cancel_eject(number_); });
    connect(force_, &QPushButton::clicked, this, [this] { discs_.eject(number_, true); });
    connect(details_, &QPushButton::clicked, this, &DriveRow::show_details);
    connect(dismiss_, &QToolButton::clicked, this, &DriveRow::clear_message);
    notice_timer_.setSingleShot(true);
    notice_timer_.setInterval(NOTICE_MS);
    connect(&notice_timer_, &QTimer::timeout, this, [this] {
        if (message_.kind == DriveMessage::Kind::notice) {
            clear_message();
        }
    });
    stall_timer_.setSingleShot(true);
    stall_timer_.setInterval(EJECT_STALL_MS);
    connect(&stall_timer_, &QTimer::timeout, this, [this] {
        eject_stalled_ = true;
        present();
    });
    refresh();
}

void DriveRow::refresh() {
    const DriveInfo* info = drive();
    const DriveInfo::State state = info ? info->state : DriveInfo::State::empty;
    if (state != shown_state_) {
        if (state == DriveInfo::State::ejecting) {
            eject_stalled_ = false;
            stall_timer_.start();
        } else {
            stall_timer_.stop();
            eject_stalled_ = false;
        }
        force_offered_ = false;
        // An eject ends what a failure on the old disc said.
        if (state == DriveInfo::State::empty && message_.kind == DriveMessage::Kind::failure &&
            shown_state_ != DriveInfo::State::empty) {
            message_ = {};
        }
        shown_state_ = state;
    }
    present();
}

QString DriveRow::write_failure_text() const {
    return write_failure_line_->isVisibleTo(this) ? write_failure_label_->text() : QString();
}

void DriveRow::offer_force_eject() {
    force_offered_ = true;
    present();
}

QString DriveRow::detail_text() const {
    return detail_line_->isVisibleTo(this) ? detail_line_->whole() : QString();
}

bool DriveRow::shows_library_badge() const {
    return badge_->isVisibleTo(this);
}

QString DriveRow::state_text() const {
    return state_->whole();
}

const QLabel* DriveRow::state_label() const {
    return state_;
}

void DriveRow::set_active(bool active) {
    active_ = active;
    activity_->setVisible(active);
}

void DriveRow::present() {
    const DriveInfo* info = drive();
    const bool local = shares_ && shares_();
    const DriveInfo::State state = info ? info->state : DriveInfo::State::empty;

    const bool messaging = message_.kind != DriveMessage::Kind::none;
    message_line_->setVisible(messaging);
    message_marker_->set_whole(message_.marker);
    message_marker_->set_note(message_.detail.isEmpty() ? message_.marker : message_.detail);
    details_->setVisible(message_.kind == DriveMessage::Kind::failure && !message_.detail.isEmpty());
    dismiss_->setVisible(message_.kind == DriveMessage::Kind::failure);
    state_->setVisible(!messaging);

    // A disc's name is the row's main line; an empty drive's hint is set a
    // level down, smaller and in the secondary colour.
    QFont font = this->font();
    if (state == DriveInfo::State::empty) {
        font.setPointSizeF(font.pointSizeF() * HINT_SCALE);
    }
    font.setWeight(state == DriveInfo::State::loaded ? QFont::Medium : QFont::Normal);
    state_->setFont(font);
    empty_ = state == DriveInfo::State::empty;
    update_state_tone();
    switch (state) {
    case DriveInfo::State::empty:
        state_->set_whole(local ? tr("Empty - Drop disc image here")
                                : tr("Empty - server is on another host"));
        state_->set_note({});
        break;
    case DriveInfo::State::loaded:
    case DriveInfo::State::ejecting: {
        state_->set_whole(state == DriveInfo::State::ejecting
                              ? (eject_stalled_ ? tr("Ejecting - drive busy") : tr("Ejecting..."))
                              : info->borrowed() && !info->library_title.isEmpty()
                                  ? info->library_title
                                  : info->disc_name);
        // The name only; the path is in the tooltip and the context menu. A
        // borrowed disc's url is its library id, no path at all.
        state_->set_note(info->borrowed() ? QString() : path_for_disc_url(info->disc_url));
        // No format or sides: the server knows them, and the row reads
        // better without them.
        detail_line_->set_whole(state == DriveInfo::State::ejecting ? info->disc_name
                                : info->write_protected             ? tr("Read-only")
                                                                    : QString());
        break;
    }
    }

    badge_->setVisible(!messaging && state == DriveInfo::State::loaded && info->borrowed());

    // Shown only with something to say, so no blank band.
    detail_line_->setVisible(!messaging && state != DriveInfo::State::empty &&
                             !detail_line_->whole().isEmpty());

    // An empty drive offers its menu wherever the server is: Library lends
    // by id. Browse and the other path items need a server sharing this
    // filesystem (3.2), and say so.
    browse_->setEnabled(state == DriveInfo::State::empty);
    browse_->setToolTip(local ? tr("Choose a disc image to insert; the arrow offers recent, blank "
                                   "and library discs")
                              : tr("The server is on another host, so it cannot open files here; "
                                   "the arrow offers its library discs"));
    eject_->setVisible(state != DriveInfo::State::ejecting);
    eject_->setEnabled(state == DriveInfo::State::loaded);
    const bool unwritable = info && !info->write_failure.isEmpty();
    write_failure_line_->setVisible(state != DriveInfo::State::empty && unwritable);
    write_failure_label_->setText(unwritable ? info->write_failure : QString());
    cancel_->setVisible(state == DriveInfo::State::ejecting);
    const bool refused = state == DriveInfo::State::loaded && force_offered_ && unwritable;
    force_->setVisible((state == DriveInfo::State::ejecting && eject_stalled_) || refused);
    force_->setToolTip(refused ? tr("Remove the disc now, losing the changes that could not be "
                                    "written")
                               : tr("Remove the disc now, without waiting for the drive to stop"));
}

void DriveRow::show_failure(const QString& marker, const QString& sentence,
                            const QString& detail) {
    notice_timer_.stop();
    message_ = {DriveMessage::Kind::failure, marker, sentence, detail};
    present();
}

void DriveRow::show_notice(const QString& text) {
    // A failure still standing is not hidden by a passing notice.
    if (message_.kind == DriveMessage::Kind::failure) {
        return;
    }
    message_ = {DriveMessage::Kind::notice, text, {}, {}};
    notice_timer_.start();
    present();
}

void DriveRow::clear_message() {
    notice_timer_.stop();
    message_ = {};
    present();
}

void DriveRow::show_details() {
    auto* dialog = new ServerMessageDialog(tr("Disc Problem"), message_.sentence, message_.detail,
                                           window());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    // Clear ends the failure; closing the dialog otherwise keeps it.
    dialog->offer_clear([row = QPointer<DriveRow>(this)] {
        if (row) {
            row->clear_message();
        }
    });
    dialog->show();
}

void DriveRow::browse() {
    if (!(shares_ && shares_())) {
        show_notice(tr("The server is on another host, so it cannot open files here"));
        return;
    }
    QStringList patterns;
    for (const QString& extension : extensions_ ? extensions_() : QStringList{}) {
        patterns << QStringLiteral("*.") + extension;
    }
    const QString filter = patterns.isEmpty()
                               ? tr("All files (*)")
                               : tr("Disc images (%1);;All files (*)").arg(patterns.join(QLatin1Char(' ')));
    // Where Insert Disc last chose, else Documents (3.6).
    const QString path = open_file(this, DialogLocations(settings_), QStringLiteral("insert-disc"),
                                   tr("Insert a Disc in Drive %1").arg(number_), filter);
    if (!path.isEmpty()) {
        clear_message();
        discs_.insert(number_, path);
    }
}

void DriveRow::rebuild_menu() {
    const bool local = shares_ && shares_();
    menu_->clear();
    // The items that hand the server a path, for a server that shares this
    // filesystem only.
    menu_->addAction(tr("Browse..."), this, &DriveRow::browse)->setEnabled(local);
    QMenu* recent = menu_->addMenu(tr("Recent"));
    recent->menuAction()->setEnabled(local);
    const QStringList paths = settings_ ? settings_->recent_discs() : QStringList{};
    const QStringList labels = recent_disc_labels(paths);
    for (int i = 0; i < paths.size(); ++i) {
        const QString path = paths.at(i);
        QAction* action = recent->addAction(labels.at(i), this, [this, path] {
            clear_message();
            discs_.insert(number_, path);
        });
        action->setToolTip(path);
        // A disc since moved or deleted is shown, not hidden, but cannot be
        // chosen.
        action->setEnabled(QFileInfo::exists(path));
    }
    if (paths.isEmpty()) {
        recent->addAction(tr("No Recent Discs"))->setEnabled(false);
    } else {
        recent->addSeparator();
        recent->addAction(tr("Clear Recent Discs"), this, [this] {
            if (settings_) {
                settings_->clear_discs();
            }
        });
    }
    menu_->setToolTipsVisible(true);
    recent->setToolTipsVisible(true);
    QMenu* blank = menu_->addMenu(tr("New Blank Disc"));
    for (const BlankDiscTemplate& disc : discs_.blank_discs()) {
        blank->addAction(disc.label, this, [this, disc] { new_blank_disc(disc); });
    }
    blank->setEnabled(local && !discs_.blank_discs().empty());
    // The library's discs this machine can use, lent by id: offered whatever
    // the server's host. Not recorded in Recent, which is the user's files.
    QMenu* library = menu_->addMenu(tr("Library"));
    library->setToolTipsVisible(true);
    const std::vector<LibraryEntry> lendable = visible_library_entries(discs_.library_discs());
    LibraryMenuSections sections(library);
    for (const LibraryEntry& disc : lendable) {
        sections.before_item(disc.from_preset);
        QAction* action = library->addAction(disc.title, this, [this, disc] {
            clear_message();
            discs_.insert_from_library(number_, disc.id, disc.title);
        });
        action->setToolTip(disc.description);
    }
    if (lendable.empty()) {
        library->addAction(tr("No library discs for this machine"))->setEnabled(false);
    }
}

void DriveRow::new_blank_disc(const BlankDiscTemplate& blank) {
    // The server knows the format from the extension: only the template's
    // own is offered, and added if the name lacks it (9.3).
    const QString extension = blank.extension();
    // The template's label as the name, where New Blank Disc last saved,
    // else Documents; never among the templates (3.6).
    QString path = save_file(this, DialogLocations(settings_), QStringLiteral("new-blank-disc"),
                             tr("New Blank Disc"), blank.label + extension,
                             tr("%1 disc image (*%2)").arg(extension.mid(1).toUpper(), extension));
    if (path.isEmpty()) {
        return;
    }
    if (!path.toLower().endsWith(extension)) {
        path += extension;
    }
    clear_message();
    Q_EMIT blank_disc_requested(number_, blank.label, path);
}

QString DriveRow::drop_refusal() const {
    if (!(shares_ && shares_())) {
        return tr("Server is on another host");
    }
    const DriveInfo* info = drive();
    if (info && info->state != DriveInfo::State::empty) {
        return tr("Eject disc first");
    }
    return {};
}

void DriveRow::drop_files(const QStringList& paths) {
    // The state may have changed during the drag.
    const QString refusal = drop_refusal();
    if (!refusal.isEmpty()) {
        show_notice(refusal);
        return;
    }
    if (paths.size() != 1) {
        show_notice(tr("Drop a single disc image"));
        return;
    }
    clear_message();
    discs_.insert(number_, paths.front());
}

void DriveRow::set_highlighted(bool highlighted) {
    highlighted_ = highlighted;
    setBackgroundRole(highlighted ? QPalette::Highlight : QPalette::Window);
    setForegroundRole(highlighted ? QPalette::HighlightedText : QPalette::WindowText);
    update_state_tone();
}

void DriveRow::update_state_tone() {
    // An empty drive's line is a state of the row, not a control turned
    // off: secondary, never the disabled tone.
    state_->setForegroundRole(highlighted_ ? QPalette::HighlightedText
                              : empty_     ? QPalette::PlaceholderText
                                           : QPalette::WindowText);
}

void DriveRow::dragEnterEvent(QDragEnterEvent* event) {
    if (!event->mimeData()->hasUrls()) {
        event->ignore();
        return;
    }
    // Judged on what is known without the file: the drive and the server.
    const QString refusal = drop_refusal();
    if (!refusal.isEmpty()) {
        show_notice(refusal);
        event->ignore();
        return;
    }
    // A fresh, acceptable drag clears what an earlier one left.
    if (message_.kind != DriveMessage::Kind::none) {
        clear_message();
    }
    set_highlighted(true);
    event->acceptProposedAction();
}

void DriveRow::dragLeaveEvent(QDragLeaveEvent* event) {
    set_highlighted(false);
    QWidget::dragLeaveEvent(event);
}

void DriveRow::dropEvent(QDropEvent* event) {
    set_highlighted(false);
    QStringList paths;
    for (const QUrl& url : event->mimeData()->urls()) {
        if (url.isLocalFile()) {
            paths << url.toLocalFile();
        }
    }
    event->acceptProposedAction();
    drop_files(paths);
}

QMenu* DriveRow::make_path_menu() {
    const DriveInfo* info = drive();
    if (!info || info->state == DriveInfo::State::empty || info->disc_url.isEmpty() ||
        info->borrowed()) {
        return nullptr;
    }
    const QString path = path_for_disc_url(info->disc_url);
    auto* menu = new QMenu(this);
    menu->setToolTipsVisible(true);
    // Worth quoting wherever the server is.
    menu->addAction(tr("Copy Path"), this, [path] { QApplication::clipboard()->setText(path); });
    // Only where the path names this host's file (3.2, 11).
    QAction* reveal =
        menu->addAction(tr("Open Containing Folder"), this, [path] { reveal_file(path); });
    const QString refusal = reveal_refusal(path, shares_ && shares_());
    reveal->setEnabled(refusal.isEmpty());
    reveal->setToolTip(refusal);
    return menu;
}

bool DriveRow::offers_library_actions() const {
    const DriveInfo* info = drive();
    if (!info || info->state != DriveInfo::State::loaded || !info->borrowed()) {
        return false;
    }
    // An item the listing does not hold is offered nothing; the server
    // would refuse a read-only one regardless.
    const LibraryEntry* item = discs_.library_disc(info->library_id);
    return item && item->writable;
}

QString DriveRow::borrowed_title() const {
    const DriveInfo* info = drive();
    if (!info) {
        return {};
    }
    return info->library_title.isEmpty() ? info->disc_name : info->library_title;
}

QString DriveRow::save_copy_name() const {
    const DriveInfo* info = drive();
    if (!info) {
        return {};
    }
    const LibraryEntry* item = discs_.library_disc(info->library_id);
    return item && !item->filename.isEmpty() ? item->filename : info->library_id;
}

QMenu* DriveRow::make_library_menu() {
    if (!offers_library_actions()) {
        return nullptr;
    }
    const bool local = shares_ && shares_();
    auto* menu = new QMenu(this);
    menu->setToolTipsVisible(true);
    // Save a Copy hands the server a path, so needs one that is this host's.
    QAction* save = menu->addAction(tr("Save a Copy..."), this, &DriveRow::save_copy);
    save->setEnabled(local);
    save->setToolTip(local ? QString()
                           : tr("The server is on another host, so it cannot save files here"));
    menu->addAction(tr("Restore Original"), this, &DriveRow::restore_original);
    return menu;
}

void DriveRow::save_copy() {
    const QString name = save_copy_name();
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    const QString extension = dot < 0 ? QString() : name.mid(dot).toLower();
    const QString filter = extension.isEmpty()
                               ? tr("All files (*)")
                               : tr("%1 disc image (*%2)").arg(extension.mid(1).toUpper(), extension);
    // Where Save a Copy last saved, else Documents (3.6).
    const QString path = save_file(this, DialogLocations(settings_), QStringLiteral("save-disc-copy"),
                                   tr("Save a Copy"), name, filter);
    if (!path.isEmpty()) {
        save_copy_to(path);
    }
}

void DriveRow::save_copy_to(const QString& path) {
    clear_message();
    // A bare name gains the disc's own extension at the server.
    discs_.save_disc_copy(number_, borrowed_title(), path);
}

void DriveRow::restore_original() {
    const QString title = borrowed_title();
    const bool confirmed = confirm_restore_ ? confirm_restore_(title) : [&] {
        QMessageBox box(QMessageBox::Warning, tr("Restore Original"),
                        tr("Restore \"%1\" to its original contents?").arg(title),
                        QMessageBox::Cancel, window());
        box.setInformativeText(tr("Your changes to it will be lost."));
        QPushButton* restore = box.addButton(tr("Restore"), QMessageBox::DestructiveRole);
        box.setDefaultButton(QMessageBox::Cancel);
        box.exec();
        return box.clickedButton() == restore;
    }();
    if (!confirmed) {
        return;
    }
    clear_message();
    discs_.restore_original(number_, title);
}

void DriveRow::contextMenuEvent(QContextMenuEvent* event) {
    std::unique_ptr<QMenu> library(make_library_menu());
    if (library) {
        library->exec(event->globalPos());
        return;
    }
    std::unique_ptr<QMenu> menu(make_path_menu());
    if (menu) {
        menu->exec(event->globalPos());
    }
}

PeripheralStorageRow::PeripheralStorageRow(const PeripheralStorageDevice& device,
                                           DriveRow::Shares shares, QWidget* parent)
    : QWidget(parent), device_(device), shares_(std::move(shares)) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 8, 12, 8);
    layout->setSpacing(4);
    auto* header = new QHBoxLayout;
    title_ = new QLabel(QString::fromStdString(device_.name), this);
    QFont bold = title_->font();
    bold.setBold(true);
    title_->setFont(bold);
    activity_ = new QLabel(this);
    activity_->setPixmap(motor_dot());
    activity_->setToolTip(tr("Disc activity"));
    activity_->hide();
    header->addWidget(title_);
    header->addWidget(activity_);
    header->addStretch(1);
    layout->addLayout(header);
    const QString path = QString::fromStdString(device_.backing_path);
    file_ = new QLabel(path.isEmpty() ? tr("No image") : QFileInfo(path).fileName(), this);
    file_->setEnabled(!path.isEmpty());
    layout->addWidget(file_);
    setToolTip(path);
}

QString PeripheralStorageRow::title_text() const {
    return title_->text();
}

QString PeripheralStorageRow::file_text() const {
    return file_->text();
}

void PeripheralStorageRow::set_active(bool active) {
    active_ = active;
    activity_->setVisible(active);
}

QMenu* PeripheralStorageRow::make_path_menu() {
    const QString path = QString::fromStdString(device_.backing_path);
    auto* menu = new QMenu(this);
    menu->setToolTipsVisible(true);
    QAction* copy =
        menu->addAction(tr("Copy Path"), this, [path] { QApplication::clipboard()->setText(path); });
    copy->setEnabled(!path.isEmpty());
    QAction* reveal =
        menu->addAction(tr("Open Containing Folder"), this, [path] { reveal_file(path); });
    if (path.isEmpty()) {
        reveal->setEnabled(false);
    } else {
        const QString refusal = reveal_refusal(path, shares_ && shares_());
        reveal->setEnabled(refusal.isEmpty());
        reveal->setToolTip(refusal);
    }
    return menu;
}

void PeripheralStorageRow::contextMenuEvent(QContextMenuEvent* event) {
    std::unique_ptr<QMenu> menu(make_path_menu());
    menu->exec(event->globalPos());
}

StorageSidebar::StorageSidebar(SessionDiscs& discs, ClientSettings* settings,
                               DriveRow::Shares shares, QWidget* parent)
    : QWidget(parent), discs_(discs), settings_(settings), shares_(std::move(shares)),
      cli_(std::make_unique<CoreCli>()) {
    setObjectName(QStringLiteral("storageSidebar"));
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setFocusPolicy(Qt::NoFocus);  // a click in it leaves the keys the machine's
    outer->addWidget(scroll);
    auto* content = new QWidget(scroll);
    scroll->setWidget(content);
    auto* layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 8);
    status_ = new QLabel(content);
    status_->setAlignment(Qt::AlignCenter);
    QFont bold = status_->font();
    bold.setBold(true);
    status_->setFont(bold);
    status_detail_ = new QLabel(content);
    status_detail_->setAlignment(Qt::AlignCenter);
    status_detail_->setWordWrap(true);
    make_secondary(status_detail_);
    layout->addWidget(status_);
    layout->addWidget(status_detail_);
    // The cassette above the floppy drives, which sit above the hard discs.
    deck_layout_ = new QVBoxLayout;
    deck_layout_->setSpacing(0);
    layout->addLayout(deck_layout_);
    rows_layout_ = new QVBoxLayout;
    rows_layout_->setSpacing(0);
    layout->addLayout(rows_layout_);
    peripheral_divider_ = new QFrame(content);
    peripheral_divider_->setFrameShape(QFrame::HLine);
    peripheral_divider_->setFrameShadow(QFrame::Sunken);
    peripheral_divider_->hide();
    layout->addWidget(peripheral_divider_);
    peripheral_layout_ = new QVBoxLayout;
    peripheral_layout_->setSpacing(0);
    layout->addLayout(peripheral_layout_);
    layout->addStretch(1);

    connect(&discs_, &SessionDiscs::loaded_changed, this, &StorageSidebar::rebuild);
    connect(&discs_, &SessionDiscs::drives_changed, this, [this] {
        if (rows_.size() != discs_.drives().size()) {
            rebuild();
            return;
        }
        for (DriveRow* row : rows_) {
            row->refresh();
        }
    });
    connect(&discs_, &SessionDiscs::insert_finished, this,
            [this](int drive, const QString& path, const DiscOutcome& outcome) {
                if (outcome.ok) {
                    // A recent disc is one the server took (9.2).
                    if (settings_) {
                        settings_->remember_disc(path);
                    }
                    return;
                }
                if (DriveRow* target = row(drive)) {
                    const QString marker = disc_error_marker(outcome.kind);
                    target->show_failure(
                        marker.isEmpty() ? tr("Insert failed") : marker,
                        tr("Beebium could not insert %1 in drive %2.")
                            .arg(QFileInfo(path).fileName())
                            .arg(drive),
                        outcome.message);
                }
            });
    connect(&discs_, &SessionDiscs::library_insert_finished, this,
            [this](int drive, const QString& title, const DiscOutcome& outcome) {
                if (outcome.ok) {
                    return;  // not recent: Recent is the user's own files
                }
                if (DriveRow* target = row(drive)) {
                    const QString marker = disc_error_marker(outcome.kind);
                    target->show_failure(marker.isEmpty() ? tr("Insert failed") : marker,
                                         tr("Beebium could not insert %1 in drive %2.")
                                             .arg(title)
                                             .arg(drive),
                                         outcome.message);
                }
            });
    connect(&discs_, &SessionDiscs::save_copy_finished, this,
            [this](int drive, const QString& title, const DiscOutcome& outcome) {
                DriveRow* target = row(drive);
                if (!target) {
                    return;
                }
                if (outcome.ok) {
                    target->show_notice(tr("Saved a copy as %1")
                                            .arg(QFileInfo(outcome.created_path).fileName()));
                    return;
                }
                const QString marker = disc_error_marker(outcome.kind);
                target->show_failure(marker.isEmpty() ? tr("Couldn't save copy") : marker,
                                     tr("Beebium could not save a copy of %1.").arg(title),
                                     outcome.message);
            });
    connect(&discs_, &SessionDiscs::restore_finished, this,
            [this](int drive, const QString& title, const DiscOutcome& outcome) {
                if (DriveRow* target = row(drive); target && !outcome.ok) {
                    const QString marker = disc_error_marker(outcome.kind);
                    target->show_failure(marker.isEmpty() ? tr("Couldn't restore disc") : marker,
                                         tr("Beebium could not restore %1 to its original "
                                            "contents.")
                                             .arg(title),
                                         outcome.message);
                }
            });
    connect(&discs_, &SessionDiscs::eject_finished, this,
            [this](int drive, const DiscOutcome& outcome) {
                DriveRow* target = row(drive);
                if (!target) {
                    return;
                }
                if (outcome.ok) {
                    // A Force Eject that lost changes: the user must be told,
                    // once, in the server's words.
                    if (!outcome.write_failure.isEmpty()) {
                        show_server_message(window(), tr("Disc Changes Lost"),
                                            outcome.write_failure, {});
                    }
                    return;
                }
                const QString marker = disc_error_marker(outcome.kind);
                target->show_failure(marker.isEmpty() ? tr("Eject failed") : marker,
                                     tr("The disc in drive %1 could not be ejected.").arg(drive),
                                     outcome.message);
                // Refused because the changes cannot be written: Force Eject
                // takes the disc all the same, now rather than after a wait.
                if (outcome.kind == beebium::DISC_ERROR_KIND_WRITE_FAILED) {
                    target->offer_force_eject();
                }
            });
    connect(&discs_, &SessionDiscs::cancel_finished, this,
            [this](int drive, const DiscOutcome& outcome) {
                if (DriveRow* target = row(drive); target && !outcome.ok) {
                    const QString marker = disc_error_marker(outcome.kind);
                    target->show_failure(marker.isEmpty() ? tr("Couldn't cancel eject") : marker,
                                         tr("The eject in drive %1 could not be cancelled.").arg(drive),
                                         outcome.message);
                }
            });
    connect(&discs_, &SessionDiscs::create_finished, this,
            [this](const QString&, const DiscOutcome& outcome) {
                // The row that asked for it.
                DriveRow* target = pending_blank_drive_ ? row(*pending_blank_drive_) : nullptr;
                pending_blank_drive_.reset();
                if (!target) {
                    return;
                }
                if (!outcome.ok) {
                    const QString marker = create_disc_error_marker(outcome.kind);
                    target->show_failure(marker.isEmpty() ? tr("Couldn't create disc") : marker,
                                         create_disc_error_sentence(outcome.kind),
                                         outcome.message);
                    return;
                }
                // Then the second step: insert what was made, which enters
                // the recents as any insert does.
                discs_.insert(target->number(), outcome.created_path);
            });
    rebuild();
}

StorageSidebar::~StorageSidebar() = default;

void StorageSidebar::make_blank_disc(int drive, const QString& label, const QString& path) {
    pending_blank_drive_ = drive;
    discs_.create_disc(label, path);
}

DriveRow* StorageSidebar::row(int number) const {
    for (DriveRow* candidate : rows_) {
        if (candidate->number() == number) {
            return candidate;
        }
    }
    return nullptr;
}

QString StorageSidebar::status_text() const {
    return status_->isHidden() ? QString() : status_->text();
}

void StorageSidebar::set_peripheral_storage(SessionPeripherals& peripherals,
                                            SessionIndicators& indicators) {
    peripherals_ = &peripherals;
    indicators_ = &indicators;
    connect(peripherals_, &SessionPeripherals::changed, this, &StorageSidebar::rebuild);
    connect(indicators_, &SessionIndicators::value_changed, this, &StorageSidebar::show_activity);
    rebuild();
}

void StorageSidebar::set_cassette(SessionCassette& cassette) {
    cassette_ = &cassette;
    deck_ = new CassetteDeckRow(cassette, settings_, shares_, this);
    deck_layout_->addWidget(deck_);
    // Only the deck's presence changes the sidebar; the deck follows the
    // rest of its state itself.
    connect(cassette_, &SessionCassette::deck_changed, this, [this] {
        if (deck_->isVisibleTo(this) != deck_shown()) {
            rebuild();
        }
    });
    rebuild();
}

bool StorageSidebar::deck_shown() const {
    return cassette_ && cassette_->deck().has_interface;
}

void StorageSidebar::rebuild_peripherals() {
    for (PeripheralStorageRow* row : peripheral_rows_) {
        delete row;
    }
    peripheral_rows_.clear();
    if (peripherals_) {
        for (const auto& device : peripherals_->tree().storage_devices()) {
            auto* row = new PeripheralStorageRow(device, shares_, this);
            peripheral_layout_->addWidget(row);
            peripheral_rows_.push_back(row);
        }
    }
    show_activity();
}

void StorageSidebar::show_activity() {
    const auto lit = [this](const QString& name) {
        return indicators_ && !name.isEmpty() && indicators_->value(name) > 0;
    };
    for (DriveRow* row : rows_) {
        row->set_active(lit(QStringLiteral("floppy-%1-activity-led").arg(row->number())));
    }
    for (PeripheralStorageRow* row : peripheral_rows_) {
        const QString name = QString::fromStdString(row->device().activity_indicator);
        row->set_active(lit(name));
    }
}

void StorageSidebar::rebuild() {
    for (DriveRow* row : rows_) {
        delete row;
    }
    rows_.clear();
    rebuild_peripherals();
    const bool peripheral = !peripheral_rows_.empty();
    // A model without a cassette interface has no deck: absent, not disabled.
    const bool deck = deck_shown();
    if (deck_) {
        deck_->setVisible(deck);
    }
    status_->show();
    status_detail_->hide();
    peripheral_divider_->hide();
    if (!discs_.loaded()) {
        status_->setText(tr("Loading..."));
        return;
    }
    if (!discs_.has_controller() || discs_.drives().empty()) {
        if (peripheral || deck) {
            status_->hide();  // the deck or the peripherals' storage is the machine's
            peripheral_divider_->setVisible(peripheral && deck);
            return;
        }
        status_->setText(tr("No Storage Devices"));
        status_detail_->setText(tr("This machine has no disc controller."));
        status_detail_->show();
        return;
    }
    status_->hide();
    peripheral_divider_->setVisible(peripheral);
    load_formats();
    for (const DriveInfo& drive : discs_.drives()) {
        auto* row = new DriveRow(discs_, drive.number, settings_, shares_,
                                 [this] { return extensions_; }, this);
        connect(row, &DriveRow::blank_disc_requested, this, &StorageSidebar::make_blank_disc);
        rows_layout_->addWidget(row);
        rows_.push_back(row);
    }
    show_activity();
}

void StorageSidebar::load_formats() {
    // Once, from this host's servers: Browse is only offered for a server
    // sharing this filesystem, so a local server's list is the right one.
    // Any model's server lists the same formats, so model-b's is asked.
    if (formats_asked_) {
        return;
    }
    const auto servers =
        locate_servers_on_this_host(settings_ ? settings_->servers_dirpath() : QString());
    if (!servers) {
        return;  // an unfiltered picker rather than a stale list
    }
    formats_asked_ = true;
    QPointer<StorageSidebar> guard(this);
    cli_->run(servers->executable_filepath(QStringLiteral("model-b")),
              {QStringLiteral("list-disc-formats")}, [this, guard](const CliResult& result) {
                  if (!guard) {
                      return;
                  }
                  if (result.ok()) {
                      extensions_ = disc_extensions(parse_disc_formats(result.standard_output),
                                                    QStringLiteral("floppy"));
                  } else {
                      formats_asked_ = false;  // asked again next time
                  }
              });
}

}  // namespace beebium::linux_client
