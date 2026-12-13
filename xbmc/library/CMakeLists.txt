set(SOURCES DatabaseBackend.cpp
            LibraryManager.cpp
            LibrarySortOptions.cpp
            MediaPath.cpp)

set(HEADERS DatabaseBackend.h
            ILibraryBackend.h
            LibraryManager.h
            LibraryNode.h
            LibrarySortOptions.h
            MediaPath.h)

core_add_library(library)
