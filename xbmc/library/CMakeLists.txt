set(SOURCES DatabaseBackend.cpp
            LibraryManager.cpp)

set(HEADERS DatabaseBackend.h
            ILibraryBackend.h
            LibraryManager.h)

core_add_library(library)
