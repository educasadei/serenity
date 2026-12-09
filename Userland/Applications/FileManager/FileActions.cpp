/*
 * Copyright (c) 2026, the SerenityOS developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include "FileActions.h"
#include <LibGUI/Window.h>

namespace FileManager {

void FileActions::update_selected_paths(Vector<ByteString> const& paths)
{
    m_selected_paths = paths;
}

FileActions::FileActions(RefPtr<DirectoryView> directory_view, RefPtr<GUI::Window> window)
    : m_directory_view(directory_view)
    , m_window(window)
{
}
}
