set(SOURCES AddonBackend.cpp
            AddonBackends.cpp
            AllItems.cpp
            DatabaseBackend.cpp
            LibraryChanges.cpp
            LibraryManager.cpp
            LibraryPresentation.cpp
            LibrarySortOptions.cpp
            LibraryTotals.cpp
            LibraryVariants.cpp
            ListingCache.cpp
            MediaPath.cpp)

set(HEADERS AddonBackend.h
            AddonBackends.h
            AllItems.h
            DatabaseBackend.h
            ILibraryBackend.h
            LibraryChanges.h
            LibraryManager.h
            LibraryNode.h
            LibraryPresentation.h
            LibrarySortOptions.h
            LibraryTotals.h
            LibraryVariants.h
            ListingCache.h
            MediaPath.h
            PlaybackOption.h)

core_add_library(library)
