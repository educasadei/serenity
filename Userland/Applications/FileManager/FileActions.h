/*
 * Copyright (c) 2026, the SerenityOS developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include "DirectoryView.h"
#include <AK/ByteString.h>
#include <AK/RefPtr.h>
#include <AK/Vector.h>

namespace FileManager {

class FileActions {
public:
    FileActions(RefPtr<DirectoryView>, RefPtr<GUI::Window>);

    void update_selected_paths(Vector<ByteString> const&);

private:
    Vector<ByteString> m_selected_paths;
    RefPtr<DirectoryView> m_directory_view;
    RefPtr<GUI::Window> m_window;
};
}
