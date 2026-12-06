set(SOURCES AddonBackend.cpp
            AddonBackends.cpp
            DatabaseBackend.cpp
            LibraryManager.cpp
            LibrarySortOptions.cpp
            MediaPath.cpp)

set(HEADERS AddonBackend.h
            AddonBackends.h
            DatabaseBackend.h
            ILibraryBackend.h
            LibraryManager.h
            LibraryNode.h
            LibrarySortOptions.h
            MediaPath.h)

core_add_library(library)
