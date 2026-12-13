/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FileItem.h"
#include "media/LibraryItemSource.h"

#include <gtest/gtest.h>

using namespace KODI::MEDIA;

TEST(TestLibraryItemSource, StaysWithCopies)
{
  CFileItem item{"media://backends/library.backend.test/srv1/items/movie/m1", false};
  EXPECT_FALSE(SourceOf(item));

  const ItemSource source{"ms-m1-a", SourceKind::DISC_IMAGE, "application/x-iso9660-image"};
  SetSource(item, source);
  EXPECT_EQ(source, SourceOf(item));
  EXPECT_EQ(source, SourceOf(CFileItem{item}));
}

TEST(TestLibraryItemSource, KindNames)
{
  for (const SourceKind kind :
       {SourceKind::FILE, SourceKind::DISC_IMAGE, SourceKind::DISC_FOLDER, SourceKind::STREAM})
    EXPECT_EQ(kind, SourceKindFromName(NameOf(kind)));
  EXPECT_EQ("discfolder", NameOf(SourceKind::DISC_FOLDER));
  EXPECT_FALSE(SourceKindFromName("tape"));
}
