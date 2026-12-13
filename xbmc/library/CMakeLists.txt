set(SOURCES AddonBackend.cpp
            AddonBackends.cpp
            DatabaseBackend.cpp
            LibraryChanges.cpp
            LibraryManager.cpp
            LibrarySortOptions.cpp
            ListingCache.cpp
            MediaPath.cpp)

set(HEADERS AddonBackend.h
            AddonBackends.h
            DatabaseBackend.h
            ILibraryBackend.h
            LibraryChanges.h
            LibraryManager.h
            LibraryNode.h
            LibrarySortOptions.h
            ListingCache.h
            MediaPath.h
            PlaybackOption.h)

core_add_library(library)
