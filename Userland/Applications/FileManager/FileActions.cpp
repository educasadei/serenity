/*
 * Copyright (c) 2026, the SerenityOS developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include "DirectoryView.h"
#include "FileActions.h"
#include "PropertiesWindow.h"
#include <AK/AllOf.h>
#include <AK/LexicalPath.h>
#include <AK/StringBuilder.h>
#include <LibCore/StandardPaths.h>
#include <LibCore/System.h>
#include <LibFileSystem/FileSystem.h>
#include <LibGUI/Action.h>
#include <LibGUI/Clipboard.h>
#include <LibGUI/Desktop.h>
#include <LibGUI/InputBox.h>
#include <LibGUI/MessageBox.h>
#include <LibGUI/Window.h>
#include <LibURL/URL.h>
#include <sys/wait.h>

namespace FileManager {

static bool can_restore_path(ByteString const& path)
{
    auto parent = LexicalPath(path).parent();
    return parent.basename() == "Trash"sv
        && FileSystem::is_regular_file(LexicalPath::join(parent.string(), ByteString::formatted(".{}.trash", LexicalPath::basename(path))).string());
}

static bool is_in_trash(ByteString const& path)
{
    LexicalPath lexical_path(path);
    return lexical_path.parts().contains_slow("Trash"sv);
}

void FileActions::update_selected_paths(Vector<ByteString> const& paths)
{
    m_selected_paths = paths;

    m_copy_action->set_enabled(!m_selected_paths.is_empty());
    m_copy_path_action->set_enabled(!m_selected_paths.is_empty());

    bool can_modify_selected_paths = !m_selected_paths.is_empty() && all_of(m_selected_paths, FileSystem::can_delete_or_move);
    m_cut_action->set_enabled(can_modify_selected_paths);
    m_delete_action->set_enabled(can_modify_selected_paths);
    m_force_delete_action->set_enabled(can_modify_selected_paths);

    bool can_modify_current_path = !Core::System::access(m_directory_view->path(), W_OK).is_error();
    m_mkdir_action->set_enabled(can_modify_current_path);
    m_touch_action->set_enabled(can_modify_current_path);
    m_paste_action->set_enabled(can_modify_current_path && GUI::Clipboard::the().fetch_mime_type() == "text/uri-list");

    bool can_modify_directory_view = can_modify_selected_paths && m_directory_view->has_focus_within();
    m_rename_action->set_enabled(can_modify_directory_view);

    m_copy_path_action->set_text(m_selected_paths.size() > 1 ? "Copy Paths" : "Copy Path");

    m_trash_action->set_enabled(!m_selected_paths.is_empty() && all_of(m_selected_paths, [](auto const& path) {
        return !is_in_trash(path) && FileSystem::can_delete_or_move(path);
    }));
    m_restore_action->set_enabled(!m_selected_paths.is_empty() && all_of(m_selected_paths, [](auto const& path) {
        return can_restore_path(path) && FileSystem::can_delete_or_move(path);
    }));
}

GUI::Action& FileActions::trash_or_restore_action()
{
    if (is_in_trash(m_directory_view->path()))
        return *m_restore_action;
    return *m_trash_action;
}

void FileActions::do_delete(Vector<ByteString> const& paths, bool should_confirm)
{
    delete_paths(paths, should_confirm, m_window);
    m_directory_view->current_view().selection().clear();
}

void FileActions::do_trash(Vector<ByteString> const& paths)
{
    if (auto result = run_file_operation(FileOperation::Trash, paths, {}, m_window); result.is_error())
        dbgln("Failed to trash paths: {}", result.error());
    m_directory_view->current_view().selection().clear();
}

void FileActions::do_restore(Vector<ByteString> const& paths)
{
    if (auto result = run_file_operation(FileOperation::Restore, paths, {}, m_window); result.is_error())
        dbgln("Failed to restore paths: {}", result.error());
    m_directory_view->current_view().selection().clear();
}

void FileActions::do_copy(Vector<ByteString> const& paths, FileOperation file_operation)
{
    StringBuilder copy_text;
    if (file_operation == FileOperation::Move) {
        copy_text.append("#cut\n"sv); // This exploits the comment lines in the text/uri-list specification, which might be a bit hackish
    }
    for (auto const& path : paths) {
        auto url = URL::create_with_file_scheme(path);
        copy_text.appendff("{}\n", url);
    }
    GUI::Clipboard::the().set_data(copy_text.string_view().bytes(), "text/uri-list");
}

void FileActions::do_paste(ByteString const& target_directory)
{
    auto data_and_type = GUI::Clipboard::the().fetch_data_and_type();
    if (data_and_type.mime_type != "text/uri-list") {
        dbgln("Cannot paste clipboard type {}", data_and_type.mime_type);
        return;
    }
    auto copied_lines = ByteString::copy(data_and_type.data).split('\n');
    if (copied_lines.is_empty()) {
        dbgln("No files to paste");
        return;
    }

    FileOperation file_operation = FileOperation::Copy;
    if (copied_lines[0] == "#cut") { // cut operation encoded as a text/uri-list comment
        file_operation = FileOperation::Move;
        copied_lines.remove(0);
    }

    Vector<ByteString> source_paths;
    for (auto& uri_as_string : copied_lines) {
        if (uri_as_string.is_empty())
            continue;
        URL::URL url = uri_as_string;
        if (!url.is_valid() || url.scheme() != "file") {
            dbgln("Cannot paste URI {}", uri_as_string);
            continue;
        }
        source_paths.append(URL::percent_decode(url.serialize_path()));
    }

    if (!source_paths.is_empty()) {
        if (auto result = run_file_operation(file_operation, source_paths, target_directory, m_window); result.is_error())
            dbgln("Failed to paste files: {}", result.error());
    }
}

void FileActions::do_create_link(ByteString const& path)
{
    auto destination = ByteString::formatted("{}/{}", Core::StandardPaths::desktop_directory(), LexicalPath::basename(path));
    if (auto result = FileSystem::link_file(destination, path); result.is_error()) {
        GUI::MessageBox::show(m_window, ByteString::formatted("Could not create desktop shortcut:\n{}", result.error()), "File Manager"sv,
            GUI::MessageBox::Type::Error);
    }
}

void FileActions::do_create_archive(Vector<ByteString> const& paths)
{
    String archive_name;
    if (GUI::InputBox::show(m_window, archive_name, "Enter name:"sv, "Create Archive"sv) != GUI::InputBox::ExecResult::OK)
        return;

    auto output_directory_path = LexicalPath(paths.first());

    StringBuilder path_builder;
    path_builder.append(output_directory_path.dirname());
    path_builder.append('/');
    if (archive_name.is_empty()) {
        path_builder.append(output_directory_path.parent().basename());
        path_builder.append(".zip"sv);
    } else {
        path_builder.append(archive_name);
        if (!AK::StringUtils::ends_with(archive_name, ".zip"sv, CaseSensitivity::CaseSensitive))
            path_builder.append(".zip"sv);
    }
    auto output_path = path_builder.to_byte_string();

    pid_t zip_pid = fork();
    if (zip_pid < 0) {
        perror("fork");
        VERIFY_NOT_REACHED();
    }

    if (!zip_pid) {
        Vector<ByteString> relative_paths;
        Vector<char const*> arg_list;
        arg_list.append("/bin/zip");
        arg_list.append("-r");
        arg_list.append("-f");
        arg_list.append(output_path.characters());
        for (auto const& path : paths) {
            relative_paths.append(LexicalPath::relative_path(path, output_directory_path.dirname()));
            arg_list.append(relative_paths.last().characters());
        }
        arg_list.append(nullptr);
        int rc = execvp("/bin/zip", const_cast<char* const*>(arg_list.data()));
        if (rc < 0) {
            perror("execvp");
            _exit(1);
        }
    } else {
        int status;
        int rc = waitpid(zip_pid, &status, 0);
        if (rc < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
            GUI::MessageBox::show(m_window, "Could not create archive"sv, "Archive Error"sv, GUI::MessageBox::Type::Error);
    }
}

void FileActions::do_unzip_archive(ByteString const& archive_file_path)
{
    ByteString output_directory_path = archive_file_path.substring(0, archive_file_path.length() - 4);

    pid_t unzip_pid = fork();
    if (unzip_pid < 0) {
        perror("fork");
        VERIFY_NOT_REACHED();
    }

    if (!unzip_pid) {
        int rc = execlp("/bin/unzip", "/bin/unzip", "-d", output_directory_path.characters(), archive_file_path.characters(), nullptr);
        if (rc < 0) {
            perror("execlp");
            _exit(1);
        }
    } else {
        // FIXME: this could probably be tied in with the new file operation progress tracking
        int status;
        int rc = waitpid(unzip_pid, &status, 0);
        if (rc < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
            GUI::MessageBox::show(m_window, "Could not extract archive"sv, "Extract Archive Error"sv, GUI::MessageBox::Type::Error);
    }
}

void FileActions::do_set_wallpaper(ByteString const& file_path)
{
    auto show_error = [&] {
        GUI::MessageBox::show(m_window, ByteString::formatted("Failed to set {} as wallpaper.", file_path), "Failed to set wallpaper"sv, GUI::MessageBox::Type::Error);
    };

    constexpr auto scale_factor = 1;
    auto bitmap_or_error = Gfx::Bitmap::load_from_file(file_path, scale_factor, GUI::Desktop::the().rect().size());
    if (bitmap_or_error.is_error()) {
        show_error();
        return;
    }

    if (!GUI::Desktop::the().set_wallpaper(bitmap_or_error.release_value(), file_path))
        show_error();
}

void FileActions::do_show_properties(ByteString const& path, bool containing_directory)
{
    bool disable_rename = containing_directory || !FileSystem::can_delete_or_move(path);
    auto properties_or_error = m_window->try_add<PropertiesWindow>(path, disable_rename);

    if (properties_or_error.is_error()) {
        GUI::MessageBox::show(m_window, "Could not show properties"sv, "Properties Error"sv, GUI::MessageBox::Type::Error);
        return;
    }

    auto properties = properties_or_error.release_value();
    properties->on_close = [properties = properties.ptr()] {
        properties->remove_from_parent();
    };
    properties->center_on_screen();
    properties->show();
}

void FileActions::do_mkdir()
{
    String value;
    auto icon = MUST(Gfx::Bitmap::load_from_uri("resource://icons/32x32/filetype-folder.png"sv));
    if (GUI::InputBox::show(m_window, value, "Enter a name:"sv, "New Directory"sv, GUI::InputType::NonemptyText, {}, move(icon)) == GUI::InputBox::ExecResult::OK) {
        auto new_dir_path = LexicalPath::canonicalized_path(ByteString::formatted("{}/{}", m_directory_view->path(), value));
        int rc = mkdir(new_dir_path.characters(), 0777);
        if (rc < 0) {
            auto saved_errno = errno;
            GUI::MessageBox::show(m_window, ByteString::formatted("mkdir(\"{}\") failed: {}", new_dir_path, strerror(saved_errno)), "Error"sv, GUI::MessageBox::Type::Error);
        }
    }
}

void FileActions::do_touch()
{
    String value;
    auto icon = MUST(Gfx::Bitmap::load_from_uri("resource://icons/32x32/filetype-unknown.png"sv));
    if (GUI::InputBox::show(m_window, value, "Enter a name:"sv, "New File"sv, GUI::InputType::NonemptyText, {}, move(icon)) == GUI::InputBox::ExecResult::OK) {
        auto new_file_path = LexicalPath::canonicalized_path(ByteString::formatted("{}/{}", m_directory_view->path(), value));
        struct stat st;
        int rc = stat(new_file_path.characters(), &st);
        if ((rc < 0 && errno != ENOENT)) {
            auto saved_errno = errno;
            GUI::MessageBox::show(m_window, ByteString::formatted("stat(\"{}\") failed: {}", new_file_path, strerror(saved_errno)), "Error"sv, GUI::MessageBox::Type::Error);
            return;
        }
        if (rc == 0) {
            GUI::MessageBox::show(m_window, ByteString::formatted("{}: Already exists", new_file_path), "Error"sv, GUI::MessageBox::Type::Error);
            return;
        }
        int fd = creat(new_file_path.characters(), 0666);
        if (fd < 0) {
            auto saved_errno = errno;
            GUI::MessageBox::show(m_window, ByteString::formatted("creat(\"{}\") failed: {}", new_file_path, strerror(saved_errno)), "Error"sv, GUI::MessageBox::Type::Error);
            return;
        }
        rc = close(fd);
        VERIFY(rc >= 0);
    }
}

FileActions::FileActions(RefPtr<DirectoryView> directory_view, RefPtr<GUI::Window> window)
    : m_directory_view(directory_view)
    , m_window(window)
{
    m_select_all_action = GUI::CommonActions::make_select_all_action(
        [this](auto&) {
            m_directory_view->current_view().select_all();
        },
        m_window);

    m_cut_action = GUI::CommonActions::make_cut_action(
        [this](auto&) {
            do_copy(m_selected_paths, FileOperation::Move);
        },
        m_window);

    m_copy_action = GUI::CommonActions::make_copy_action(
        [this](auto&) {
            do_copy(m_selected_paths, FileOperation::Copy);
        },
        m_window);

    m_copy_path_action = GUI::Action::create(
        "Copy Path",
        [this](auto&) {
            if (m_selected_paths.is_empty())
                return;

            StringBuilder joined_paths_builder;
            joined_paths_builder.join('\n', m_selected_paths.span());
            GUI::Clipboard::the().set_plain_text(joined_paths_builder.string_view());
        },
        m_window);

    m_open_terminal_action = GUI::Action::create(
        "Open in &Terminal", MUST(Gfx::Bitmap::load_from_uri("resource://icons/16x16/app-terminal.png"sv)),
        [this](auto&) {
            if (m_selected_paths.is_empty()) {
                spawn_terminal(m_window, m_directory_view->path());
                return;
            }

            for (auto const& path : m_selected_paths) {
                if (FileSystem::is_directory(path))
                    spawn_terminal(m_window, path);
            }
        },
        m_window);

    m_shortcut_action = GUI::Action::create(
        "Create Desktop &Shortcut", MUST(Gfx::Bitmap::load_from_uri("resource://icons/16x16/filetype-symlink.png"sv)),
        [this](auto&) {
            if (!m_selected_paths.is_empty())
                do_create_link(m_selected_paths.first());
        },
        m_window);

    m_create_archive_action = GUI::Action::create(
        "Create &Archive", MUST(Gfx::Bitmap::load_from_uri("resource://icons/16x16/filetype-archive.png"sv)),
        [this](auto&) {
            if (!m_selected_paths.is_empty())
                do_create_archive(m_selected_paths);
        },
        m_window);

    m_unzip_archive_action = GUI::Action::create(
        "E&xtract Here",
        [this](auto&) {
            if (!m_selected_paths.is_empty())
                do_unzip_archive(m_selected_paths.first());
        },
        m_window);

    m_set_wallpaper_action = GUI::Action::create(
        "Set as Desktop &Wallpaper", MUST(Gfx::Bitmap::load_from_uri("resource://icons/16x16/app-display-settings.png"sv)),
        [this](auto&) {
            if (!m_selected_paths.is_empty())
                do_set_wallpaper(m_selected_paths.first());
        },
        m_window);

    m_properties_action = GUI::CommonActions::make_properties_action(
        [this](auto&) {
            if (m_selected_paths.is_empty())
                do_show_properties(m_directory_view->path(), true);
            else
                do_show_properties(m_selected_paths.first(), false);
        },
        m_window);

    m_paste_action = GUI::CommonActions::make_paste_action(
        [this](auto&) {
            if (!m_selected_paths.is_empty() && FileSystem::is_directory(m_selected_paths.first()))
                do_paste(m_selected_paths.first());
            else
                do_paste(m_directory_view->path());
        },
        m_window);

    m_mkdir_action = GUI::Action::create(
        "&New Directory...", { Mod_Ctrl | Mod_Shift, Key_N }, MUST(Gfx::Bitmap::load_from_uri("resource://icons/16x16/mkdir.png"sv)),
        [this](auto&) {
            do_mkdir();
        },
        m_window);

    m_touch_action = GUI::Action::create(
        "New &File...", { Mod_Ctrl | Mod_Shift, Key_F }, MUST(Gfx::Bitmap::load_from_uri("resource://icons/16x16/new.png"sv)),
        [this](auto&) {
            do_touch();
        },
        m_window);

    m_delete_action = GUI::CommonActions::make_delete_action(
        [this](auto&) {
            do_delete(m_selected_paths, true);
        },
        m_window);

    m_rename_action = GUI::CommonActions::make_rename_action(
        [this](auto&) {
            auto& view = m_directory_view->current_view();
            auto index = view.cursor_index();
            if (index.is_valid() && view.selection().contains(index) && m_directory_view->node(index).can_delete_or_move())
                view.begin_editing(index);
        },
        m_window);

    m_force_delete_action = GUI::Action::create(
        "Delete Without Confirmation", { Mod_Shift, Key_Delete },
        [this](auto&) {
            do_delete(m_selected_paths, false);
        },
        m_window);

    m_trash_action = GUI::Action::create(
        "Move to Trash", { Mod_Ctrl, Key_Delete }, MUST(Gfx::Bitmap::load_from_uri("resource://icons/16x16/trash-can.png"sv)),
        [this](auto&) {
            do_trash(m_selected_paths);
        },
        m_window);

    m_restore_action = GUI::Action::create(
        "Restore",
        [this](auto&) {
            do_restore(m_selected_paths);
        },
        m_window);

    GUI::Clipboard::the().on_change = [this](ByteString const& data_type) {
        m_paste_action->set_enabled(data_type == "text/uri-list" && FileSystem::can_delete_or_move(m_directory_view->path()));
    };

    update_selected_paths({});
}
}
