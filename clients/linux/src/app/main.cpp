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

#include "app/Application.hpp"
#include "app/ApplicationInfo.hpp"
#include "app/DisplayWidget.hpp"
#include "app/GraphicsApi.hpp"
#include "app/HostKeyboards.hpp"
#include "app/MainWindow.hpp"
#include "app/SingleInstance.hpp"
#include "app/SpikeMetrics.hpp"
#include "app/SystemHostPointer.hpp"
#include "app/UserDirectories.hpp"

#include <QApplication>
#include <QIcon>
#include <QCommandLineParser>
#include <QDir>
#include <QSurfaceFormat>
#include <QTimer>

#include <cstdio>
#include <cstring>
#include <memory>

using namespace beebium::linux_client;

int main(int argc, char* argv[]) {
    // Answered before QApplication exists, so it works with no display: a
    // packaging script or a remote shell asking which build this is.
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--version") == 0) {
            std::puts(version_text().c_str());
            return 0;
        }
    }

    QApplication application(argc, argv);
    QApplication::setApplicationName(QStringLiteral("Beebium"));
    QApplication::setApplicationVersion(QString::fromLatin1(
        client_version().data(), static_cast<qsizetype>(client_version().size())));
    // The application ID, the freedesktop one the package installs its
    // desktop entry, icons and metainfo under; Wayland compositors match the
    // desktop entry by it.
    QApplication::setDesktopFileName(QStringLiteral("org.beebium.Beebium"));
    // The installed icon from the theme, or the built-in copy when the
    // program runs without its package.
    QApplication::setWindowIcon(application_icon());
    // The keyboards attached now, which mapping entries are decided against;
    // read once, and logged.
    host_keyboard_classes();
    // Break's hold, under trial (#339): read once, and logged.
    break_hold_from_environment();

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Beebium BBC Micro emulator client"));
    parser.addHelpOption();
    parser.addOption({QStringLiteral("version"), QStringLiteral("Show version information.")});
    const QCommandLineOption connect_option(
        QStringLiteral("connect"), QStringLiteral("Connect to the server at <host:port>."),
        QStringLiteral("host:port"));
    const QCommandLineOption api_option(
        QStringLiteral("graphics-api"),
        QStringLiteral("Draw with <api>: vulkan or opengl (OpenGL ES). Default: Vulkan, "
                       "but OpenGL ES on Wayland."),
        QStringLiteral("api"));
    const QCommandLineOption stats_option(
        QStringLiteral("stats-interval"),
        QStringLiteral("Print frame pacing and CPU use every <seconds>."),
        QStringLiteral("seconds"));
    const QCommandLineOption quit_option(
        QStringLiteral("quit-after"), QStringLiteral("Quit after <seconds>."),
        QStringLiteral("seconds"));
    const QCommandLineOption new_machine_option(
        QStringLiteral("new-machine"), QStringLiteral("Launch the preset <id> as a new machine."),
        QStringLiteral("id"));
    const QCommandLineOption immersive_option(
        QStringLiteral("immersive"),
        QStringLiteral("Show machine windows immersive, the picture to the screen's edges, once "
                       "their machine is live."));
    const QCommandLineOption new_instance_option(
        QStringLiteral("new-instance"),
        QStringLiteral("Run a client of its own rather than hand over to a running one."));
    parser.addOptions({connect_option, api_option, stats_option, quit_option, new_machine_option,
                       new_instance_option, immersive_option});
    parser.addPositionalArgument(
        QStringLiteral("machine"),
        QStringLiteral("Saved machines (a .beebium-machine directory or its document) to open, "
                       "presets (a .beebium-preset file) to launch, or "
                       "beebium://connect?host=H&port=P links."),
        QStringLiteral("[machine|link...]"));
    parser.process(application);

    const auto choice = choose_graphics_api(parser.value(api_option).toLower().toStdString(),
                                            QGuiApplication::platformName().toStdString());
    if (!choice) {
        std::fprintf(stderr, "beebium: unknown graphics API '%s'\n",
                     qPrintable(parser.value(api_option)));
        return 2;
    }
    std::fprintf(stderr, "beebium: graphics API %s, %s\n",
                 std::string(graphics_api_name(choice->api)).c_str(), choice->reason.c_str());
    QRhiWidget::Api api = QRhiWidget::Api::Vulkan;
    if (choice->api == GraphicsApi::opengl_es) {
        // OpenGL ES, the GPU's native API: Debian's Qt would otherwise ask Mesa
        // for desktop GL, a 3.1 subset on the Pi's V3D. Set before any window
        // exists, so before the first context.
        QSurfaceFormat format = QSurfaceFormat::defaultFormat();
        format.setRenderableType(QSurfaceFormat::OpenGLES);
        format.setVersion(3, 0);
        QSurfaceFormat::setDefaultFormat(format);
        api = QRhiWidget::Api::OpenGL;
    }

    // One client per session: a later launch, or a beebium:// link, hands its
    // arguments to the running client (4.1). Scripts that need a client of
    // their own, the spike's measurements among them, opt out.
    const QStringList arguments =
        launch_requests(parser.values(connect_option), parser.values(new_machine_option),
                        parser.positionalArguments(), QDir::currentPath());
    SingleInstance instance;
    if (!parser.isSet(new_instance_option) && !instance.claim(arguments)) {
        return 0;
    }

    // Before any setting is read: the files an earlier client kept under the
    // capitalised name join the server's per-user tree (#374).
    coalesce_user_directories();
    Application client(api);
    QObject::connect(&instance, &SingleInstance::arguments_received, &client,
                     &Application::handle_arguments);
    QObject::connect(&client, &Application::finished, &application, &QCoreApplication::quit);

    std::vector<std::unique_ptr<SpikeMetrics>> metrics;
    client.on_window_opened([&](MainWindow& window) {
        window.set_host_pointer(make_system_host_pointer(window.display()));
        if (parser.isSet(immersive_option)) {
            window.set_immersive_when_live();
        }
        if (parser.isSet(stats_option)) {
            metrics.push_back(
                std::make_unique<SpikeMetrics>(window, parser.value(stats_option).toInt()));
        }
    });
    if (parser.isSet(quit_option)) {
        QTimer::singleShot(parser.value(quit_option).toInt() * 1000, &client,
                           [&client] { client.quit_all(); });
    }
    client.handle_arguments(arguments);
    return QApplication::exec();
}
