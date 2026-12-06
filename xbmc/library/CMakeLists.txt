set(SOURCES DatabaseBackend.cpp
            LibraryManager.cpp
            LibrarySortOptions.cpp)

set(HEADERS DatabaseBackend.h
            ILibraryBackend.h
            LibraryManager.h
            LibrarySortOptions.h)

core_add_library(library)
