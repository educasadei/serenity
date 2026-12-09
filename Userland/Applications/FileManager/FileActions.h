/*
 * Copyright (c) 2026, the SerenityOS developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include "DirectoryView.h"
#include "FileUtils.h"
#include <AK/ByteString.h>
#include <AK/RefPtr.h>
#include <AK/Vector.h>
#include <LibGUI/Action.h>

namespace FileManager {

class FileActions {
public:
    FileActions(RefPtr<DirectoryView>, RefPtr<GUI::Window>);

    void update_selected_paths(Vector<ByteString> const&);

    GUI::Action& select_all_action() { return *m_select_all_action; }
    GUI::Action& cut_action() { return *m_cut_action; }
    GUI::Action& copy_action() { return *m_copy_action; }
    GUI::Action& copy_path_action() { return *m_copy_path_action; }
    GUI::Action& open_terminal_action() { return *m_open_terminal_action; }
    GUI::Action& shortcut_action() { return *m_shortcut_action; }
    GUI::Action& create_archive_action() { return *m_create_archive_action; }
    GUI::Action& unzip_archive_action() { return *m_unzip_archive_action; }
    GUI::Action& set_wallpaper_action() { return *m_set_wallpaper_action; }
    GUI::Action& properties_action() { return *m_properties_action; }
    GUI::Action& paste_action() { return *m_paste_action; }
    GUI::Action& mkdir_action() { return *m_mkdir_action; }
    GUI::Action& touch_action() { return *m_touch_action; }
    GUI::Action& delete_action() { return *m_delete_action; }
    GUI::Action& rename_action() { return *m_rename_action; }
    GUI::Action& trash_or_restore_action();

private:
    void do_delete(Vector<ByteString> const&, bool should_confirm);
    void do_trash(Vector<ByteString> const&);
    void do_restore(Vector<ByteString> const&);
    void do_copy(Vector<ByteString> const&, FileOperation);
    void do_paste(ByteString const&);
    void do_create_link(ByteString const&);
    void do_create_archive(Vector<ByteString> const&);
    void do_unzip_archive(ByteString const&);
    void do_set_wallpaper(ByteString const&);
    void do_show_properties(ByteString const&, bool);
    void do_mkdir();
    void do_touch();

    Vector<ByteString> m_selected_paths;
    RefPtr<DirectoryView> m_directory_view;
    RefPtr<GUI::Window> m_window;

    RefPtr<GUI::Action> m_select_all_action;
    RefPtr<GUI::Action> m_cut_action;
    RefPtr<GUI::Action> m_copy_action;
    RefPtr<GUI::Action> m_copy_path_action;
    RefPtr<GUI::Action> m_open_terminal_action;
    RefPtr<GUI::Action> m_shortcut_action;
    RefPtr<GUI::Action> m_create_archive_action;
    RefPtr<GUI::Action> m_unzip_archive_action;
    RefPtr<GUI::Action> m_set_wallpaper_action;
    RefPtr<GUI::Action> m_properties_action;
    RefPtr<GUI::Action> m_paste_action;
    RefPtr<GUI::Action> m_mkdir_action;
    RefPtr<GUI::Action> m_touch_action;
    RefPtr<GUI::Action> m_delete_action;
    RefPtr<GUI::Action> m_force_delete_action;
    RefPtr<GUI::Action> m_rename_action;
    RefPtr<GUI::Action> m_trash_action;
    RefPtr<GUI::Action> m_restore_action;
};
}
